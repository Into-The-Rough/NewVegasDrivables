#include "drivables/FormName.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "PluginFiles.h"
#include "VehicleProfiles.h"
#include "VehicleProfilesAccess.h"
#include "VehicleAddonRegistry.h"
#include "VehicleAddonPolicy.h"
#include "VehicleAddonDefaults.h"
#include "VehicleAddonParts.h"
#include "CarAnimAddonAssets.h"
#include "ConfigDocument.h"
#include "ConfigMenu.h"
#include "VehicleSettingsIdentity.h"
#include "ProfileConfig.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "OneBody.h"
#include "Racing.h"
#include "ArenaVehicleAccess.h"
#include "HorseAppearance.h"
#include "MountAbility.h"
#include "BodyDeformation.h"
#include "camera/CameraLookDiagnostics.h"
#include "PlaneDamage.h"
#include "WorldDistribution.h"
#include "IndustrialDiscovery.h"
#include "WildHorses.h"
#include "CowboyLasso.h"
#include "VehicleAwards.h"
#include "RoadsideSigns.h"
#include "RoadsideMailbox.h"
#include "RoadsideDestruction.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "Log.h"
#include <fstream>
#include <cstring>
#include <new>
#include <algorithm>

namespace Drivables
{
	namespace
	{
		std::vector<VehicleProfiles::Entry> s_vehicles;
		std::vector<std::pair<UInt32, size_t>> s_profileIndex;
		std::vector<std::pair<UInt32, UInt32>> s_hullIndex;
		std::vector<UInt32> s_vehicleForms;
		std::vector<UInt32> s_vehicleFormsBackup;
		bool s_workerBasesPublished = false;
		UInt32 s_builtinModBits = 0;
		bool s_builtinModLoaded = false;
		bool s_legacyCaptured = false;
		std::vector<RawVehicleConfig> s_legacyVehicles;
		ConfigSource s_configSource;
		std::uint64_t s_profileLifetimeGeneration = 0;
	}

	bool IsWorkerVehicleBase(TESForm* base)
	{
		if (!base) return false;
		return std::binary_search(s_vehicleFormsBackup.begin(), s_vehicleFormsBackup.end(), base->refID);
	}

	UInt32 BuiltinVehicleLow(UInt32 formID)
	{
		return s_builtinModLoaded && (formID & 0xFF000000) == s_builtinModBits
			? formID & 0x00FFFFFF : 0;
	}

	UInt32 SharedVehicleForm(UInt32 lowID)
	{
		return s_builtinModLoaded && lowID ? s_builtinModBits | lowID : 0;
	}

	bool IsRegisteredVehicleBase(TESForm* base)
	{
		if (!base) return false;
		return std::binary_search(s_vehicleForms.begin(), s_vehicleForms.end(), base->refID);
	}

	bool IsRegisteredVehicleActor(TESObjectREFR* refr)
	{
		//legacy creature identity only; one-body callers must check the hull registry
		return refr && refr->IsActor() && IsRegisteredVehicleBase(refr->baseForm);
	}

	bool IsLivingMountActor(TESObjectREFR* refr)
	{
		if (!refr || !refr->IsActor() || !refr->baseForm) return false;
		Config* profile = ProfileForForm(refr->baseForm->refID);
		return profile && profile->livingMount;
	}

	static VehicleProfiles::Entry* EntryForForm(UInt32 formID)
	{
		auto found = std::lower_bound(s_profileIndex.begin(), s_profileIndex.end(), formID,
			[](const auto& entry, UInt32 value) { return entry.first < value; });
		return found != s_profileIndex.end() && found->first == formID ? &s_vehicles[found->second] : nullptr;
	}

	Config* ProfileForForm(UInt32 baseFormID)
	{
		auto entry = EntryForForm(baseFormID);
		return entry ? &entry->cfg : nullptr;
	}

	//main thread, zero ends the walk. copy the id before returning to the console
	extern "C" UInt32 __cdecl NVD_NextVehicleEditorID(UInt32 cursor, UInt32 race, char* out, UInt32 capacity)
	{
		if (!out || !capacity) return 0;
		while (cursor < s_profileIndex.size()) {
			UInt32 id = s_profileIndex[cursor++].first;
			if (race ? Racing::VehicleForBase(id) == Racing::InvalidVehicle : ArenaVehicleAccess::Refusal(id) != nullptr) continue;
			TESForm* base = LookupForm(id);
			if (!base || !base->IsBoundObject()) continue;
			const char* name = base->GetEditorID();
			if (!name || !*name) continue;
			size_t len = strlen(name);
			if (len >= capacity) continue;
			memcpy(out, name, len + 1);
			return cursor;
		}
		return 0;
	}

	Config* ProfileForVehicle(TESObjectREFR* veh)
	{
		if (!veh) return nullptr;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		if (!profileID && veh->baseForm) profileID = veh->baseForm->refID;
		return ProfileForForm(profileID);
	}

	const char* MountNounOf(TESObjectREFR* mount)
	{
		return MountAbility::Noun(ProfileForVehicle(mount));
	}

	const char* MountNounOf(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return MountNounOf(form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr);
	}

	const char* PromptForSection(const char* section)
	{
		for (auto& v : s_vehicles)
			if (!strcmp(v.section, section)) return v.cfg.promptText;
		return "";
	}

	const char* SectionForVehicle(TESObjectREFR* veh)
	{
		if (!veh) return "";
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		if (!profileID && veh->baseForm) profileID = veh->baseForm->refID;
		auto entry = EntryForForm(profileID);
		return entry ? entry->section : "";
	}

	static void AudioLogSink(const char* message)
	{
		Log("%s", message);
	}

	void VehicleProfiles::Load(Config& selected, Config& global, UInt32& aiSessionCap,
		void (*bindHoofSound)(UInt8))
	{
		++s_profileLifetimeGeneration;
		s_configSource.Reset();
		ClearDestructibles();
		char iniPath[MAX_PATH];
		GetModuleFileNameA(nullptr, iniPath, MAX_PATH);
		char* slash = strrchr(iniPath, '\\');
		if (slash) *slash = '\0';
		strcat_s(iniPath, "\\Data\\config\\NewVegasDrivables.ini");
		std::ifstream file(iniPath);
		if (!file.is_open()) {
			Log("no ini at %s, using global defaults", iniPath);
		}

		ConfigDocument document = s_configSource.Read(file);
		if (!s_legacyCaptured) {
			s_legacyVehicles = document.rawVehicles;
			s_legacyCaptured = true;
		} else {
			bool changed = document.rawVehicles.size() != s_legacyVehicles.size();
			for (size_t i = 0; !changed && i < s_legacyVehicles.size(); ++i) {
				const auto& a = document.rawVehicles[i]; const auto& b = s_legacyVehicles[i];
				changed = a.section != b.section || a.spec != b.spec || a.keys.size() != b.keys.size();
				for (size_t j = 0; !changed && j < a.keys.size(); ++j)
					changed = a.keys[j].key != b.keys[j].key || a.keys[j].value != b.keys[j].value;
			}
			if (changed) Log("config: authored vehicle definitions changed; restart required, workshop tuning still applies");
			document.rawVehicles = s_legacyVehicles;
		}

		for (const auto& vehicle : document.rawVehicles) {
			std::string plugin; UInt32 local = 0;
			if (document.VehicleSpec(vehicle, plugin, local)) {
				const auto id = VehicleSettingsIdentity::StableID(plugin, local);
				if (id.size() < sizeof(Entry::section)) VehicleSettingsIdentity::Bind(vehicle.section, id);
			}
		}
		ConfigMenu::ReloadOverrides();
		LoadDestructibles(document.rawDestructibles, document.invalid);
		document.ApplyGlobals(selected);
		{
			char kitsPath[MAX_PATH];
			strcpy_s(kitsPath, iniPath);
			if (char* kitsName = strrchr(kitsPath, '\\')) {
				strcpy_s(kitsName + 1, sizeof(kitsPath) - (kitsName + 1 - kitsPath), "NewVegasDrivablesKits.ini");
				char text[32];
				GetPrivateProfileStringA("DEFAULT", "fPriceMultiplier", "", text, sizeof(text), kitsPath);
				float scale = 0;
				if (text[0] && ParseConfigFloat(text, scale) && scale >= 0.1f && scale <= 10.0f) selected.kitPriceMultiplier = scale;
				UInt32 freeVal = GetPrivateProfileIntA("DEFAULT", "bFreeCustomisation", 2, kitsPath);
				if (freeVal <= 1) selected.freeCustomisation = freeVal != 0;
			}
		}
		ConfigMenu::ApplyGlobalOverride(selected);
		char debugPath[MAX_PATH];
		strcpy_s(debugPath, iniPath);
		char* debugName = strrchr(debugPath, '\\');
		if (debugName) {
			strcpy_s(debugName + 1, sizeof(debugPath) - (debugName + 1 - debugPath), "NewVegasDrivables_debug.ini");
			UInt32 value = GetPrivateProfileIntA("Debug", "bSpawnDebug", selected.spawnDebug ? 1 : 0, debugPath);
			if (value <= 1) selected.spawnDebug = value != 0;
			CameraLookDiagnostics::SetEnabled(GetPrivateProfileIntA("Debug", "bCameraLookTrace", 0, debugPath) == 1);
		}
		ValidateGlobalConfig(selected);
		global = selected;
		ApplyDeformationGate(global);
		BodyDeformation::SetEnabled(global.vehicleDeformation);
		PlaneDamage::SetEnabled(global.vehicleDeformation);
		aiSessionCap = global.maxAiDrivers < 1 ? 1
			: global.maxAiDrivers > kMaxAiSessions ? kMaxAiSessions
			: global.maxAiDrivers;
		Log("config hash %08X schema %u, dynamics trace %u at %.1fHz",
			s_configSource.Hash(), document.schemaPresent ? document.schemaVersion : 0, selected.dynamicsTrace,
			selected.dynamicsTraceHz);

		auto resolveMod = [](const std::string& name) {
			return PluginFiles::FullIndex(name.c_str());
		};
		const UInt8 builtin = resolveMod("New Vegas Drivables.esm");
		s_builtinModLoaded = builtin != 0xFF;
		s_builtinModBits = static_cast<UInt32>(builtin) << 24;
		WorldDistribution::Bind(builtin);
		IndustrialDiscovery::Bind(builtin, resolveMod("Long15Reloaded.esm"), resolveMod("New Vegas Drivables - Long15.esp"));
		WildHorses::Bind(builtin);
		CowboyLasso::Bind(builtin);
		VehicleAwards::Bind(builtin);
		bindHoofSound(builtin);
		RoadsideSigns::Bind(builtin);
		RoadsideMailbox::Bind(builtin);
		for (auto& rawVehicle : document.rawVehicles) {
			std::string mod;
			UInt32 lowID = 0;
			if (!document.VehicleSpec(rawVehicle, mod, lowID)) continue;
			UInt8 modIndex = resolveMod(mod);
			if (modIndex == 0xFF) {
				Log("config: [%s] mod not loaded: %s", rawVehicle.section.c_str(), mod.c_str());
				continue;
			}
			UInt32 formID = ((UInt32)modIndex << 24) | lowID;
			TESForm* baseForm = LookupForm(formID);
			if (!baseForm) {
				Log("config: [%s] form %08X not found", rawVehicle.section.c_str(), formID);
				continue;
			}
			VehicleProfiles::Entry entry;
			entry.formID = formID;
			if (rawVehicle.section.size() >= sizeof(entry.section)) {
				Log("config: section name too long: %s", rawVehicle.section.c_str()); continue;
			}
			const auto stableID = VehicleSettingsIdentity::Resolve(rawVehicle.section);
			strcpy_s(entry.section, stableID.c_str());
			entry.authored = entry.shipped = document.AuthoredProfile(rawVehicle, global);
			ConfigMenu::ApplyOverride(entry.section, entry.authored);
			entry.cfg = FinishLoadedProfile(rawVehicle.section.c_str(), entry.authored);
			s_vehicles.push_back(entry);
			if (!entry.cfg.livingMount) s_vehicleForms.push_back(formID);
			if (entry.cfg.livingMount && entry.cfg.horseAppearance)
				HorseAppearance::RegisterBase(formID, !entry.cfg.horseTacklessDefault);
			Log("registered %s form %08X preset %s gears %u wheels %u weapon %06X audio %u%u%u/%u%u%u",
				entry.cfg.livingMount ? "living mount" : "vehicle",
				formID, HandlingPresetName(entry.cfg.handlingPreset), entry.cfg.gears,
				entry.cfg.nodeWheels, entry.cfg.weaponLow, entry.cfg.sndRoll,
				entry.cfg.sndPitch, entry.cfg.sndIdle, entry.cfg.sndRollCap,
				entry.cfg.sndPitchCap, entry.cfg.sndIdleCap);
		}
		std::vector<UInt32> reserved;
		for (const auto& entry : s_vehicles) {
			reserved.push_back(entry.formID);
			for (UInt32 i = 0; i < entry.cfg.liveryCount; ++i)
				reserved.push_back(ProfileFormID(entry.cfg, entry.formID, entry.cfg.liveryLows[i]));
		}
		auto resolveForm = [&](const std::string& spec, const char* expected) -> UInt32 {
			const auto bar = spec.find('|');
			UInt32 low = 0;
			if (bar == std::string::npos || !ParseConfigUInt(spec.substr(bar + 1), 16, low) || !low || low > 0xFFFFFF) return 0;
			const UInt8 mod = resolveMod(spec.substr(0, bar));
			if (mod == 0xFF) return 0;
			const UInt32 id = (static_cast<UInt32>(mod) << 24) | low;
			TESForm* form = LookupForm(id);
			if (!form) return 0;
			const UInt8 type = !strcmp(expected, "CONT") ? kFormType_TESObjectCONT
				: !strcmp(expected, "IDLE") ? kFormType_TESIdleForm
				: !strcmp(expected, "WEAP") ? kFormType_TESObjectWEAP
				: !strcmp(expected, "KEYM") ? kFormType_TESKey
				: !strcmp(expected, "MSTT") ? kFormType_BGSMovableStatic
				: !strcmp(expected, "STAT") ? kFormType_TESObjectSTAT : 0xFF;
			return form->typeID == type ? id : 0;
		};
		std::string addonRoot = iniPath;
		addonRoot.erase(addonRoot.find_last_of("\\/") + 1);
		addonRoot += "NewVegasDrivables\\addons";
		std::string sharedAudioPath = iniPath;
		sharedAudioPath.erase(sharedAudioPath.find_last_of("\\/") + 1);
		sharedAudioPath += "NewVegasDrivablesAudio.ini";
		VehicleAudio::ParseResult sharedAudio;
		VehicleAudio::ParseProfileFile(sharedAudioPath.c_str(), sharedAudio);
		for (const auto& addon : VehicleAddons::Load(addonRoot, global, resolveForm,
			[&](const std::string& plugin) { return resolveMod(plugin) != 0xFF; }, reserved, sharedAudio.profiles)) {
			Entry entry;
			entry.formID = addon.formID; entry.authored = addon.authored;
			VehicleAddons::Policy::Apply(entry.authored, global);
			VehicleAddons::Defaults::Apply(entry.authored, global, addon.ownDefaults);
			entry.shipped = entry.authored;
			strcpy_s(entry.section, addon.id.c_str());
			ConfigMenu::ApplyOverride(entry.section, entry.authored);
			entry.cfg = FinishLoadedProfile(entry.section, entry.authored);
			s_vehicles.push_back(entry);
			s_vehicleForms.push_back(entry.formID);
			Log("registered addon %s form %08X", entry.section, entry.formID);
		}
		for (const auto& entry : s_vehicles)
			for (UInt32 i = 0; i < entry.cfg.liveryCount; ++i)
				s_vehicleForms.push_back(ProfileFormID(entry.cfg, entry.formID, entry.cfg.liveryLows[i]));
		std::sort(s_vehicleForms.begin(), s_vehicleForms.end());
		s_vehicleForms.erase(std::unique(s_vehicleForms.begin(), s_vehicleForms.end()), s_vehicleForms.end());
		for (size_t i = 0; i < s_vehicles.size(); ++i) {
			const auto& entry = s_vehicles[i];
			if (entry.cfg.oneBody) {
				s_hullIndex.emplace_back(entry.formID, entry.formID);
				if (entry.cfg.proxyLow) s_hullIndex.emplace_back(ProfileFormID(entry.cfg, entry.formID, entry.cfg.proxyLow), entry.formID);
				for (UInt32 j = 0; j < entry.cfg.liveryCount; ++j)
					s_hullIndex.emplace_back(ProfileFormID(entry.cfg, entry.formID, entry.cfg.liveryLows[j]), entry.formID);
			}
			s_profileIndex.emplace_back(entry.formID, i);
			for (UInt32 j = 0; j < entry.cfg.liveryCount; ++j)
				s_profileIndex.emplace_back(ProfileFormID(entry.cfg, entry.formID, entry.cfg.liveryLows[j]), i);
		}
		std::stable_sort(s_profileIndex.begin(), s_profileIndex.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		std::stable_sort(s_hullIndex.begin(), s_hullIndex.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		VehicleAddonParts::Init();
		CarAnimAssets::Initialize();
		HorseAppearance::FinishBaseRegistration();
		for (auto& spec : document.debugSpecs) {
			size_t bar = spec.find('|');
			UInt32 lowID = 0;
			if (bar == std::string::npos || !ParseConfigUInt(spec.substr(bar + 1), 16, lowID)
				|| lowID > 0x00FFFFFF) {
				Log("config: invalid sDebugSpawnRef=%s", spec.c_str());
				document.invalid++;
				continue;
			}
			UInt8 modIndex = resolveMod(spec.substr(0, bar));
			if (modIndex == 0xFF) continue;
			selected.debugSpawnRefID = ((UInt32)modIndex << 24) | lowID;
			global.debugSpawnRefID = selected.debugSpawnRefID;
			Log("debug spawn ref %08X", selected.debugSpawnRefID);
		}
		Log("config validation: %u unknown, %u invalid, %u missing required",
			document.unknown, document.invalid, document.missing);

		char audioIni[MAX_PATH];
		GetModuleFileNameA(nullptr, audioIni, MAX_PATH);
		if (char* audioSlash = strrchr(audioIni, '\\')) *audioSlash = '\0';
		strcat_s(audioIni, "\\Data\\config\\NewVegasDrivablesAudio.ini");
		VehicleAudio::SetLogger(AudioLogSink);
		VehicleAudio::LoadRegistry(audioIni);

		char impactIni[MAX_PATH];
		GetModuleFileNameA(nullptr, impactIni, MAX_PATH);
		if (char* impactSlash = strrchr(impactIni, '\\')) *impactSlash = '\0';
		strcat_s(impactIni, "\\Data\\config\\NewVegasDrivablesImpacts.ini");
		VehicleImpact::SetLogger(AudioLogSink);
		VehicleImpact::LoadImpactConfig(impactIni);
	}

	UInt32 ConfigMenu::GetProfileCount()
	{
		return (UInt32)s_vehicles.size();
	}

	bool ConfigMenu::GetProfile(UInt32 index, VehicleProfile& profile)
	{
		if (index >= s_vehicles.size()) return false;
		const VehicleProfiles::Entry& entry = s_vehicles[index];
		profile = VehicleProfile();
		profile.formID = entry.formID;
		profile.shipped = entry.shipped;
		profile.authored = entry.authored;
		strncpy_s(profile.section, entry.section, _TRUNCATE);
		TESForm* form = LookupForm(entry.formID);
		const char* name = FormFullName(form);
		if (!name || !*name) {
			//the prompt reads "<verb> <name>", the menu lists the name
			const char* space = strchr(entry.authored.promptText, ' ');
			name = space && space[1] ? space + 1 : entry.authored.promptText;
		}
		strncpy_s(profile.name, name && *name ? name : "Unnamed vehicle", _TRUNCATE);
		return true;
	}

	bool ConfigMenu::CommitProfileOverride(UInt32 formID, const Config& authored)
	{
		if (Racing::Active()) return false;
		UInt32 ridden = GetRiddenProfile();
		for (auto& entry : s_vehicles) {
			if (entry.formID != formID) continue;
			entry.authored = authored;
			entry.cfg = authored;
			ApplyHandlingPreset(entry.cfg);
			ApplyDeformationGate(entry.cfg);
			ValidateLoadedProfile(entry.section, entry.authored);
			ApplyRiddenProfileOverride(ridden, formID, authored);
			Log("config ui: [%s] runtime profile updated; handling applies next mount",
				entry.section);
			return true;
		}
		Log("config ui: profile %08X disappeared before apply", formID);
		return false;
	}

	UInt32 VehicleProfiles::HullProfileForBase(UInt32 baseForm)
	{
		auto found = std::lower_bound(s_hullIndex.begin(), s_hullIndex.end(), baseForm,
			[](const auto& entry, UInt32 value) { return entry.first < value; });
		return found != s_hullIndex.end() && found->first == baseForm ? found->second : 0;
	}

	const std::vector<VehicleProfiles::Entry>& VehicleProfiles::Entries() { return s_vehicles; }
	const std::vector<UInt32>& VehicleProfiles::BaseForms() { return s_vehicleForms; }
	UInt32 VehicleProfiles::Hash() { return s_configSource.Hash(); }
	std::uint64_t VehicleProfiles::LifetimeGeneration() { return s_profileLifetimeGeneration; }
	UInt32 VehicleProfiles::WorkerBaseCount() { return static_cast<UInt32>(s_vehicleFormsBackup.size()); }

	void VehicleProfiles::Clear()
	{
		++s_profileLifetimeGeneration;
		s_vehicleForms.clear();
		s_profileIndex.clear();
		s_hullIndex.clear();
		s_vehicles.clear();
	}

	void VehicleProfiles::CaptureWorkerBases()
	{
		if (s_workerBasesPublished) return;
		s_vehicleFormsBackup = s_vehicleForms;
		std::sort(s_vehicleFormsBackup.begin(), s_vehicleFormsBackup.end());
		s_workerBasesPublished = true;
	}

	void VehicleProfiles::RecoverBaseForms()
	{
		//the corruption path replaces the vector without trusting its old pointers
		new (&s_vehicleForms) std::vector<UInt32>(s_vehicleFormsBackup);
	}
}

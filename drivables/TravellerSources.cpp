#include "nvse/GameAPI.h"
#include "SceneApi.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "Log.h"
#include "RideShares.h"
#include "TravellerEligibility.h"
#include "TravellerPage.h"
#include "TravellerSettings.h"
#include "TravellerSources.h"
#include "VehicleProfiles.h"
#include <cstring>
#include <string>
#include <vector>

namespace Drivables::TravellerSources
{
	constexpr UInt32 kCreatedModIndex = 0xFF;
	constexpr UInt32 kMaxFactions = 64;
	static bool s_plugins[kCreatedModIndex] = {};
	static bool s_anyPlugin = false;
	static bool s_factionFilter = false;
	static bool s_sourcesReady = false;
	static UInt32 s_factions[kMaxFactions] = {};
	static UInt32 s_factionCount = 0;
	static std::vector<UInt32> s_horses;

	static UInt32 ModIndex(DataHandler* data, const std::string& name)
	{
		if (data) {
			//the sdk name lookup uses jip hashes; the loaded-name accessor also works without them
			for (UInt32 i = 0; i < data->GetActiveModCount() && i < kCreatedModIndex; i++)
				if (!_stricmp(data->GetNthModName(i), name.c_str())) return i;
		}
		return kCreatedModIndex;
	}

	static bool HexID(const std::string& text, UInt32& out)
	{
		std::string number = RideShares::Trim(text);
		size_t begin = number.size() > 1 && number[0] == '0'
			&& (number[1] == 'x' || number[1] == 'X') ? 2 : 0;
		if (begin == number.size() || number.size() - begin > 8) return false;
		UInt32 value = 0;
		for (size_t i = begin; i < number.size(); i++) {
			char c = number[i];
			UInt32 digit;
			if (c >= '0' && c <= '9') digit = c - '0';
			else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
			else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
			else return false;
			value = (value << 4) | digit;
		}
		out = value;
		return value != 0;
	}

	static UInt32 FactionID(DataHandler* data, const std::string& spec)
	{
		size_t separator = spec.find('|');
		UInt32 id = 0;
		if (separator == std::string::npos) {
			if (!HexID(spec, id)) return 0;
		} else {
			UInt32 index = ModIndex(data, RideShares::Trim(spec.substr(0, separator)));
			if (index == kCreatedModIndex || !HexID(spec.substr(separator + 1), id)
				|| id > 0x00FFFFFF)
				return 0;
			id |= index << 24;
		}
		TESForm* form = LookupForm(id);
		return form && form->typeID == kFormType_TESFaction ? id : 0;
	}

	void InitOrReload()
	{
		std::memset(s_plugins, 0, sizeof s_plugins);
		s_factionCount = 0;
		s_horses.clear();
		s_sourcesReady = false;
		DataHandler* data = DataHandler::GetSingleton();
		const auto& plugins = TravellerSettings::Plugins();
		const auto& factions = TravellerSettings::Factions();
		s_anyPlugin = plugins.empty();
		s_factionFilter = !factions.empty();
		UInt32 pluginCount = 0;
		for (const std::string& name : plugins) {
			UInt32 index = ModIndex(data, name);
			if (index == kCreatedModIndex) {
				Log("travellers: source plugin not loaded: %s", name.c_str());
				continue;
			}
			if (!s_plugins[index]) pluginCount++;
			s_plugins[index] = true;
		}
		for (const std::string& spec : factions) {
			UInt32 id = FactionID(data, spec);
			if (!id || s_factionCount == kMaxFactions) {
				Log("travellers: faction filter skipped: %s", spec.c_str());
				continue;
			}
			bool duplicate = false;
			for (UInt32 i = 0; i < s_factionCount; i++)
				if (s_factions[i] == id) duplicate = true;
			if (!duplicate) s_factions[s_factionCount++] = id;
		}
		s_sourcesReady = data && (!plugins.empty() || !factions.empty())
			&& (s_anyPlugin || pluginCount != 0) && (!s_factionFilter || s_factionCount != 0);
		for (const VehicleProfiles::Entry& entry : VehicleProfiles::Entries()) {
			if (!entry.formID || !entry.cfg.livingMount || _stricmp(entry.cfg.trafficGroup, "Horse"))
				continue;
			bool duplicate = false;
			for (UInt32 id : s_horses)
				if (id == entry.formID) duplicate = true;
			if (!duplicate) s_horses.push_back(entry.formID);
		}
		TravellerPage::SetStatus(ModIndex(data, "TLD_Travelers.esm") != kCreatedModIndex, s_sourcesReady);
		Log("travellers: sources %s, %u plugins%s, %u factions, %u horse coats, horse share %s",
			s_sourcesReady ? "ready" : "unavailable", pluginCount, s_anyPlugin ? " (any)" : "",
			s_factionCount, static_cast<UInt32>(s_horses.size()),
			RideShares::GroupEnabled("Horse") ? "enabled" : "disabled");
	}

	bool Ready()
	{
		return s_sourcesReady && !s_horses.empty() && RideShares::GroupEnabled("Horse");
	}

	bool Allows(Actor* actor)
	{
		if (!s_sourcesReady || !actor || !actor->IsActor()) return false;
		UInt32 index = actor->refID >> 24;
		if (index >= kCreatedModIndex || (!s_anyPlugin && !s_plugins[index])) return false;
		if (!s_factionFilter) return true;
		for (UInt32 i = 0; i < s_factionCount; i++) {
			TESForm* form = LookupForm(s_factions[i]);
			if (form && form->typeID == kFormType_TESFaction
				&& TravellerEligibility::InFaction(actor, static_cast<TESFaction*>(form)))
				return true;
		}
		return false;
	}

	const char* Origin(UInt32 refID)
	{
		DataHandler* data = DataHandler::GetSingleton();
		return refID >> 24 >= kCreatedModIndex ? "the game at run time" : data ? data->GetNthModName(refID >> 24)
																			   : "";
	}

	bool HorseAllowed(UInt32 base)
	{
		if (!Ready()) return false;
		for (UInt32 id : s_horses)
			if (id == base) return true;
		return false;
	}

	UInt32 PickHorse()
	{
		return Ready() ? RideShares::PickRide(s_horses, "travellers") : 0;
	}
}

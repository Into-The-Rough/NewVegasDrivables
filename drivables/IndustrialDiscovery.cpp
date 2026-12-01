#ifndef INDUSTRIAL_DISCOVERY_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "IndustrialDiscovery.h"
#include "VehicleProfiles.h"
#include "VehiclePersistence.h"
#include "VehicleServiceTransactions.h"
#include "VehicleServicePolicy.h"
#include "VehicleRecovery.h"
#include "ReferenceMoveApi.h"
#include "RestingVehicle.h"
#include "SpawnRetirement.h"
#include "RideApi.h"
#include "HudApi.h"
#include "SceneApi.h"
#include "Log.h"
#endif
#include "HorseOwnershipPolicy.h"
#include <cstdio>
#include <cmath>

namespace Drivables::IndustrialDiscovery
{
#ifndef INDUSTRIAL_DISCOVERY_TEST
	//gameapi/gameobjects translation units are not linked; use their native entry points
	static const _ShowMessageBox kShowMessage = (_ShowMessageBox)0x703E80;
	static const _ShowMessageBox_Callback kMessageCallback = (_ShowMessageBox_Callback)0x5B4A70;
	static UInt32* const kMessageRef = (UInt32*)0x11CAC64;
	static UInt8* const kMessageButton = (UInt8*)0x118C684;
	constexpr UInt32 kGetWorld = 0x575D70;
#endif
	struct Site { UInt32 source, base, vehicle, parent; };
	constexpr unsigned kSiteCount = 9;
	constexpr UInt32 kRestoredMask = (1u << kSiteCount) - 1;
	static Site s_sites[kSiteCount];
	static UInt32 s_tools, s_generation, s_promptGeneration;
	static UInt32 s_restored, s_before;
	static int s_prompt = -1;
	static UInt8 s_button = 0xFF;
	static bool s_repairing, s_loading, s_invalid, s_beforeInvalid;
	static bool s_cleanerEnabled, s_loaderEnabled;
	static bool s_groundPending = true, s_groundMoving;
	static unsigned s_groundPoll;
	constexpr unsigned kGroundPollFrames = 120;
	constexpr float kCleanerGroundX = 32640, kCleanerGroundY = 17000;
	constexpr float kCleanerFloorMin = 4300, kCleanerFloorMax = 4700;
	static HorseOwnershipPolicy::LoadState s_load;
	static char s_message[384];

	static void ResetPrompt()
	{
		++s_generation;
		s_prompt = -1;
		s_button = 0xFF;
		s_groundPending = true;
		s_groundPoll = 0;
	}

	static UInt32 Form(UInt8 mod, UInt32 local)
	{
		return mod == 0xFF ? 0 : (UInt32(mod) << 24) | local;
	}

	void Bind(UInt8 builtin, UInt8 long15, UInt8 patch)
	{
		ResetPrompt();
		s_tools = Form(builtin, VehicleServicePolicy::kCarRepairToolsLocal);
		constexpr UInt32 sources[] = { 0x157C91, 0xE73A7, 0xE791A, 0xE791C, 0xE7442, 0xE7463, 0x12B677 };
		constexpr UInt32 bases[] = { 0, 0xE73A6, 0xE791B, 0xE791D, 0xE7443, 0xE7464, 0x12B676 };
		for (unsigned i = 0; i < 7; ++i)
			s_sites[i] = { sources[i], bases[i], Form(builtin, 0xD50 + i * 2), Form(builtin, 0xD51 + i * 2) };
		s_sites[7] = { Form(long15, 0x2A50), Form(long15, 0x2A51), Form(patch, 0x800), Form(patch, 0x801) };
		s_sites[8] = { Form(long15, 0x78EB), Form(long15, 0x78EA), Form(patch, 0x802), Form(patch, 0x803) };
	}

	static TESObjectREFR* Reference(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = static_cast<TESObjectREFR*>(form);
		return ref->IsDeleted() ? nullptr : ref;
	}

	static bool Available(unsigned index, PlayerCharacter* player)
	{
		if (index >= kSiteCount || s_loading || s_invalid || (s_restored & (1u << index))
			|| !(index ? s_loaderEnabled : s_cleanerEnabled) || !player) return false;
		const Site site = s_sites[index];
		TESObjectREFR* source = Reference(site.source), *vehicle = Reference(site.vehicle);
		TESObjectREFR* parent = Reference(site.parent), *base = Reference(site.base);
		if (!source || !vehicle || !parent || (site.base && (!base || base->GetDisabled()))
			|| source->GetDisabled() || !source->GetRefNiNode() || !vehicle->GetDisabled()
			|| vehicle->GetRefNiNode() || !parent->GetDisabled() || VehicleBusy(site.vehicle)
			|| !ProfileForVehicle(vehicle) || !vehicle->baseForm || !source->baseForm
			|| vehicle->baseForm->refID != SharedVehicleForm(index ? 0xD42 : 0xD40)
			|| source->baseForm->refID != SharedVehicleForm(index ? 0xD49 : 0xD48)
			|| !parent->baseForm || parent->baseForm->refID != 0x34) return false;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetWorld, source);
		if (!world || world != ThisCall<TESWorldSpace*>(kGetWorld, player)) return false;
		float dx = source->position.x - player->position.x;
		float dy = source->position.y - player->position.y;
		float dz = source->position.z - player->position.z;
		return dx * dx + dy * dy + dz * dz <= 1200.0f * 1200.0f;
	}

	static bool Repair(unsigned index)
	{
		if (s_repairing || index >= kSiteCount) return false;
		s_repairing = true;
		struct Guard { ~Guard() { s_repairing = false; } } guard;
		const Site site = s_sites[index];
		const UInt32 world = SpawnedActorWorld(), generation = s_generation, toolsID = s_tools;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* tools = LookupForm(toolsID);
		TESObjectREFR* source = Reference(site.source), *vehicle = Reference(site.vehicle);
		TESObjectREFR* parent = Reference(site.parent), *base = Reference(site.base);
		const UInt32 skill = index ? 35 : 25;
		if (!Available(index, player) || !tools || tools->typeID != kFormType_TESObjectMISC
			|| !(player->avOwner.GetActorValue(kAVCode_Repair) >= skill)) return false;
		const SInt32 before = RefItemCount(player, tools);
		if (before < 1) return false;
		const UInt32 playerFormID = player->refID;
		auto current = [&]() {
			return world == SpawnedActorWorld() && player == PlayerCharacter::GetSingleton()
				&& LookupForm(playerFormID) == player && LookupForm(toolsID) == tools;
		};
		RefRemoveItem(player, tools, 1);
		//removeitem dispatches callbacks: re-resolve every ref and profile before committing
		if (!current()) return false;
		const SInt32 removed = before - RefItemCount(player, tools);
		auto ready = [&]() {
			return current() && generation == s_generation && s_tools == toolsID
				&& Reference(site.source) == source && Reference(site.vehicle) == vehicle
				&& Reference(site.parent) == parent && Reference(site.base) == base
				&& Available(index, player) && player->avOwner.GetActorValue(kAVCode_Repair) >= skill;
		};
		bool restored = removed == 1 && ready();
		if (restored && index == 0) {
			NiVector3 at(kCleanerGroundX, kCleanerGroundY, 0);
			float floor = 0;
			restored = RecoveryFloorAt(source, at.x, at.y, source->position.z, &floor)
				&& std::isfinite(floor) && floor > kCleanerFloorMin && floor < kCleanerFloorMax && ready();
			if (restored) {
				at.z = floor + 1;
				//disabled and unloaded: enable builds the scene at the saved ground pose
				ThisCall<UInt32>(kAddr_SetLocationOnReference, vehicle, &at);
				restored = ready();
				if (restored) {
					SetAngleZ(vehicle, 0, 0, 0);
					restored = ready();
				}
			}
		}
		Config* profile = restored ? ProfileForVehicle(vehicle) : nullptr;
		if (profile) {
			auto& state = Persist(site.vehicle, *profile);
			state.fuel = 0;
			state.coolantInitialized = true;
			s_restored |= 1u << index;
			//native deferred enable propagates the shared parent; sdk enable omits this queue
			CdeclCall<void>(0x5AA5D0, parent);
			CdeclCall<void>(0x5AA580, parent);
			Log("industrial: restored %08X from %08X, empty coolant", site.vehicle, site.source);
		} else restored = false;
		if (!restored && removed == 1 && current()) player->AddItem(tools, nullptr, 1);
		return current() && restored;
	}

	static void Callback()
	{
		kMessageCallback();
		if (s_prompt >= 0 && s_promptGeneration == s_generation) s_button = *kMessageButton;
	}

	bool Activate(TESObjectREFR* target, TESObjectREFR* activator)
	{
		unsigned index = 0;
		while (index < kSiteCount && (!target || target->refID != s_sites[index].source)) ++index;
		if (index == kSiteCount || !s_sites[index].vehicle) return false;
		auto player = PlayerCharacter::GetSingleton();
		if (activator != player || s_repairing || s_prompt >= 0 || MessageMenu::Get()) return true;
		if (!Available(index, player)) {
			CornerMessage("This machine cannot currently be restored.");
			return true;
		}
		TESForm* tools = LookupForm(s_tools);
		const SInt32 count = tools && tools->typeID == kFormType_TESObjectMISC ? RefItemCount(player, tools) : 0;
		const unsigned skill = index ? 35 : 25;
		std::snprintf(s_message, sizeof(s_message), "%s\n\nRepair %u: %s\nCar Repair Tools: %ld/1 (consumed)\n\n"
			"%s Its nuclear reactor needs coolant before it will start.",
			index ? "Bucket Loader" : "Street Cleaner", skill,
			player->avOwner.GetActorValue(kAVCode_Repair) >= skill ? "met" : "too low", count,
			index ? "Restore this machine in place." : "Move the restored cleaner onto the ground beside the wreckage.");
		s_prompt = static_cast<int>(index);
		s_promptGeneration = s_generation;
		s_button = 0xFF;
		*kMessageRef = player->refID;
		*kMessageButton = 0xFF;
		if (!kShowMessage(s_message, 0, 0, Callback, 0, 0x17, 0, 0, "Repair", "Leave", nullptr)) ResetPrompt();
		return true;
	}

	static void GroundExistingCleaner()
	{
		if (!s_groundPending || s_groundMoving || s_loading || s_invalid || !(s_restored & 1)
			|| ++s_groundPoll < kGroundPollFrames) return;
		s_groundPoll = 0;
		const UInt32 id = s_sites[0].vehicle, generation = s_generation, world = SpawnedActorWorld();
		auto vehicle = Reference(id);
		auto player = PlayerCharacter::GetSingleton();
		if (!vehicle || !player || !vehicle->baseForm || vehicle->baseForm->refID != SharedVehicleForm(0xD40)
			|| vehicle->GetDisabled() || !vehicle->GetRefNiNode() || VehicleBusy(id)) return;
		//only migrate the original elevated spawn, never a cleaner the player has moved
		if (!(std::fabs(vehicle->position.x - 33092) < 80 && std::fabs(vehicle->position.y - 16967) < 80
			&& vehicle->position.z > 4540 && vehicle->position.z < 4660)) { s_groundPending = false; return; }
		auto space = ThisCall<TESWorldSpace*>(kGetWorld, vehicle);
		if (!space || space != ThisCall<TESWorldSpace*>(kGetWorld, player)) return;
		NiVector3 at(kCleanerGroundX, kCleanerGroundY, 0);
		float floor = 0;
		if (!RecoveryFloorAt(vehicle, at.x, at.y, vehicle->position.z, &floor)
			|| !std::isfinite(floor) || floor <= kCleanerFloorMin || floor >= kCleanerFloorMax) return;
		at.z = floor + 1;
		s_groundMoving = true;
		struct Guard { ~Guard() { s_groundMoving = false; } } guard;
		SetAngleZ(vehicle, 0, 0, 0);
		if (world != SpawnedActorWorld() || generation != s_generation || Reference(id) != vehicle
			|| player != PlayerCharacter::GetSingleton() || VehicleBusy(id)) return;
		//moveto copies its anchor's yaw before publishing the scene and resetting havok
		MoveToRef(vehicle, vehicle, at.x - vehicle->position.x, at.y - vehicle->position.y, at.z - vehicle->position.z);
		if (world != SpawnedActorWorld() || generation != s_generation || Reference(id) != vehicle) return;
		if (std::fabs(vehicle->position.x - at.x) > 1 || std::fabs(vehicle->position.y - at.y) > 1
			|| std::fabs(vehicle->position.z - at.z) > 1) return;
		RestingVehicle::Forget(id);
		s_groundPending = false;
		Log("industrial: grounded existing cleaner %08X at %.1f/%.1f/%.1f", id, at.x, at.y, at.z);
	}

	void Update(const Config& config)
	{
		GroundExistingCleaner();
		s_cleanerEnabled = config.worldPlacements && config.worldStreetCleaner;
		s_loaderEnabled = config.worldPlacements && config.worldBucketLoader;
		if (s_prompt < 0 || MessageMenu::Get()) return;
		const unsigned index = static_cast<unsigned>(s_prompt);
		const bool repair = s_button == 0 && s_promptGeneration == s_generation;
		ResetPrompt();
		if (!repair) return;
		const UInt32 world = SpawnedActorWorld();
		const bool restored = Repair(index);
		if (world == SpawnedActorWorld()) CornerMessage(restored
			? "Machine restored. Add reactor coolant before starting the engine."
			: "Repair failed. Check your Repair skill and carry one Car Repair Tools.");
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord('DIND', 1)) ser->WriteRecord32(s_invalid ? 0xFFFFFFFF : s_restored);
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (!s_load.ClaimRecord() || version != 1 || length != 4) { s_invalid = true; return; }
		const UInt32 value = ser->ReadRecord32();
		if (value & ~kRestoredMask) s_invalid = true;
		else s_restored = value;
	}

	void PrepareLoad()
	{
		ResetPrompt();
		s_load.CallbackStarted();
		s_restored = 0;
		s_invalid = false;
	}

	void OnWorldReset(bool loadingSave)
	{
		ResetPrompt();
		s_loading = loadingSave;
		if (loadingSave) {
			s_before = s_restored;
			s_beforeInvalid = s_invalid;
			s_load.BeginAttempt();
		} else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		ResetPrompt();
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) {
			s_restored = s_before;
			s_invalid = s_beforeInvalid;
		} else if (action == HorseOwnershipPolicy::kLoadFinishClear) {
			s_restored = 0;
			s_invalid = false;
		}
		s_loading = false;
	}

	void ClearPersistent(bool loadingSave)
	{
		ResetPrompt();
		s_restored = 0;
		s_invalid = false;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before = 0;
		s_beforeInvalid = false;
		s_load.Reset();
	}
}

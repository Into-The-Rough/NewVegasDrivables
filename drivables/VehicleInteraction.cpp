#include "RideControls.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameUI.h"
#include "nvse/GameOSDepend.h"
#include "VehicleInteraction.h"
#include "VehicleInteractionAccess.h"
#include "SeatBoarding.h"
#include "BoardPickup.h"
#include "VehicleServiceAccess.h"
#include "VehicleProfiles.h"
#include "SceneApi.h"
#include "VehiclePersistence.h"
#include "VehicleAccess.h"
#include "EngineDemandAccess.h"
#include "DoorDamageRuntime.h"
#include "Boots.h"
#include "GlassDamageRuntime.h"
#include "HoodDamageRuntime.h"
#include "OneBody.h"
#include "HorseOwnership.h"
#include "Racing.h"
#include "HudApi.h"
#include "EngineUI.h"
#include "SessionLimits.h"
#include "PlayerSeat.h"
#include "Log.h"
#include <cmath>
#include <cstring>
#include <cstdio>

namespace Drivables
{
	constexpr UInt32 kPromptKeyPollFrames = 15;
	static UInt32 s_promptKeyRefID = 0;
	static UInt32 s_promptKeyFormID = 0;
	static UInt32 s_promptKeyFrame = 0;
	static bool s_promptKeyPresent = true;
	static UInt32 s_robPromptRefID = 0;
	constexpr float kRobReach = 260.0f;
	static UInt32 s_robNearRiderID = 0;
	static bool s_robNearPrompt = false;
	constexpr UInt32 kAddr_XListGetByType = 0x410220;
	constexpr UInt32 kAddr_StringSet = 0x4037F0;

	bool InteractionKeyPresent(TESObjectREFR* vehicle, const Config& config,
		TESObjectREFR* activator, bool immediate)
	{
		if (!config.requireKey) return true;
		UInt32 keyFormID = SiblingFormID(vehicle, config.keyLow);
		UInt32 frame = DrivablesFrame();
		if (!immediate && vehicle && s_promptKeyRefID == vehicle->refID
			&& s_promptKeyFormID == keyFormID
			&& frame - s_promptKeyFrame < kPromptKeyPollFrames)
			return s_promptKeyPresent;
		TESForm* key = LookupForm(keyFormID);
		bool present = !key || (activator && activator->GetItemCount(key) > 0);
		if (vehicle && activator == PlayerCharacter::GetSingleton()) {
			s_promptKeyRefID = vehicle->refID;
			s_promptKeyFormID = keyFormID;
			s_promptKeyFrame = frame;
			s_promptKeyPresent = present;
		}
		return present;
	}

	bool RobbableProfile(const Config& config)
	{
		return !config.livingMount;
	}

	static bool NpcDrivesRobbableVehicle(TESObjectREFR* vehicle, const Config& config)
	{
		if (!vehicle || !RobbableProfile(config)) return false;
		return VehicleInteractionAccess::NpcDrivesVehicle(vehicle->refID) && !VehicleInteractionAccess::Lent(vehicle->refID);
	}

	static unsigned AiSlotForRider(UInt32 riderID)
	{
		if (!riderID) return kMaxAiSessions;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (VehicleInteractionAccess::ActiveRiderAt(i) == riderID)
				return i;
		return kMaxAiSessions;
	}

	bool RobbableRider(TESObjectREFR* ref, unsigned* outSlot)
	{
		if (!ref || !ref->IsActor() || ((Actor*)ref)->GetDead()) return false;
		unsigned slot = AiSlotForRider(ref->refID);
		if (slot == kMaxAiSessions || VehicleInteractionAccess::LentAt(slot)) return false;
		TESForm* form = LookupForm(VehicleInteractionAccess::VehicleAt(slot));
		TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
			? (TESObjectREFR*)form : nullptr;
		Config* profile = ProfileForVehicle(veh);
		if (!profile || !RobbableProfile(*profile)) return false;
		if (outSlot) *outSlot = slot;
		return true;
	}

	static bool VehicleHasRepairableDamage(TESObjectREFR* vehicle)
	{
		if (!vehicle) return false;
		float missingHealth = VehicleBaseHealth(vehicle) - VehicleCurrentHealth(vehicle);
		return missingHealth >= 1.0f || VehicleTyreMask(vehicle->refID)
			|| MissingDoorMask(vehicle->refID) || VehicleGlassState(vehicle->refID)
			|| VehicleHoodState(vehicle->refID) || Boots::DamageState(vehicle->refID);
	}

	VehicleServicePolicy::InteractionAction ClassifyVehicleInteraction(
		TESObjectREFR* vehicle, const Config& config, TESObjectREFR* activator,
		VehicleServicePolicy::VehicleFrame vehicleFrame, bool immediateKey)
	{
		VehicleServicePolicy::InteractionState state;
		state.available = vehicle && activator;
		if (!state.available) return VehicleServicePolicy::Classify(state);
		if (VehicleAccess::Fault(vehicle->refID)) return VehicleServicePolicy::kService;
		if (IsVehicleLocked(vehicle->refID)) return VehicleServicePolicy::kLocked;
		state.riddenByNpc = NpcDrivesRobbableVehicle(vehicle, config);
		state.seatOffered = SeatBoarding::Offered(vehicle) != 0;
		state.keyRequired = config.requireKey;
		state.keyPresent = InteractionKeyPresent(vehicle, config, activator, immediateKey);
		state.coasting = IsUnoccupiedCoasting(vehicle->refID);
		state.mass = config.mass;
		state.holdableMass = config.takeControlMassMax;
		state.speed = UnoccupiedCoastSpeed(vehicle->refID);
		state.holdableSpeed = config.takeControlSpeedMax;
		bool storageService = HasVehicleStorage(config);
		bool fuelService = config.fuelOn != 0;
		state.serviceAvailable = VehicleServicePolicy::HasUsefulService(
			storageService, fuelService,
			!storageService && !fuelService && VehicleHasRepairableDamage(vehicle));
		state.forward = VehicleServicePolicy::RelativeForward(vehicle->rotation.z,
			vehicleFrame, activator->position.x - vehicle->position.x,
			activator->position.y - vehicle->position.y);
		return VehicleServicePolicy::Classify(state);
	}

	static void ClearPromptKeyPrefix(Tile* tile)
	{
		if (!tile) return;
		static const UInt32 pcButton = Tile::TraitNameToIDAdd("_PCButtonText");
		static const UInt32 xboxButton = Tile::TraitNameToIDAdd("_xbox_button");
		//0x775a00 supplies these separately; our action string already owns the binding
		const char* prefix = ((const char*(__thiscall*)(Tile*, UInt32))kAddr_TileGetString)(
			tile, pcButton);
		if (prefix && prefix[0]) TileString((UInt8*)tile, "_PCButtonText", "");
		if (((float(__thiscall*)(Tile*, UInt32))kAddr_TileGetFloat)(tile, xboxButton) != 0)
			TileFloat((UInt8*)tile, "_xbox_button", 0);
	}

	void BuildActivatePromptText(char* out, UInt32 outSize,
		VehicleServicePolicy::InteractionAction action, const char* prompt,
		const char* vehicleName)
	{
		char binding[256] = {};
		ControlPushText(eCtrlID_Activate,binding);
		VehicleServicePolicy::BuildInteractionPrompt(out, outSize, binding,
			action, prompt, vehicleName);
	}

	static void SetHudAction(Tile* tile, const char* text)
	{
		if (!tile) return;
		const char* current = ((const char*(__thiscall*)(Tile*, UInt32))kAddr_TileGetString)(tile, kTileValue_string);
		if (!current || strcmp(current, text)) TileString((UInt8*)tile, "string", text);
	}

	void UpdateOneBodyPrompt(TESObjectREFR* ref)
	{
		static UInt32 lastRefID = 0;
		UInt32 refID = ref ? ref->refID : 0;
		UInt32 profileID = OneBody::ProfileFormForRef(ref);
		Config* profile = profileID ? ProfileForForm(profileID) : nullptr;
		if (!profile || !profile->oneBody || profile->trailer) {
			lastRefID = 0;
			return;
		}
		OneBody::EnsureHull(ref);
		HUDMainMenu* hud = HUDMainMenu::Get();
		if (!hud) return;
		VehicleServicePolicy::InteractionAction interaction = ClassifyVehicleInteraction(
			ref, *profile, PlayerCharacter::GetSingleton(),
			VehicleServicePolicy::kDirectHullFrame, false);
		char action[64];
		BuildActivatePromptText(action, sizeof(action), interaction,
			profile->promptText, ref->GetName());
		const char* accessPrompt = VehicleAccess::Prompt(ref, nullptr);
		if (accessPrompt && interaction != VehicleServicePolicy::kLocked && interaction != VehicleServicePolicy::kBoard
			&& (VehicleAccess::Fault(refID) || interaction != VehicleServicePolicy::kService))
			BuildActivatePromptText(action, sizeof(action), VehicleServicePolicy::kMount,
				accessPrompt, ref->GetName());
		if (interaction == VehicleServicePolicy::kMount && !accessPrompt && BoardPickup::Available(ref))
			strncat_s(action, " (hold to pick up)", _TRUNCATE);
		SetHudAction(hud->tile09C, action);
		ClearPromptKeyPrefix(hud->tile09C);
		float emptyVisible = hud->tile0B0
			? ((float(__thiscall*)(Tile*, UInt32))kAddr_TileGetFloat)(
				hud->tile0B0, kTileValue_visible) : 0;
		if (emptyVisible != 0)
			TileFloat((UInt8*)hud->tile0B0, "visible", 0);
		if (RideControls::ControlState(eCtrlID_Activate, kKeyState_Pressed)) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			ExtraAction* acted = (ExtraAction*)ref->extraDataList.GetByType(kXData_ExtraAction);
			ExtraScript* scripted = (ExtraScript*)ref->extraDataList.GetByType(kXData_ExtraScript);
			ExtraActivateRef* linked = (ExtraActivateRef*)ref->extraDataList.GetByType(kXData_ExtraActivateRef);
			Log("onebody: activate pressed on %08X flags %08X action %d by %08X script %08X locals %u linked %d pov %u/%u mode %u seat %u",
				refID, ref->flags, acted ? acted->byte0C : -1, acted && acted->actionRef ? acted->actionRef->refID : 0,
				scripted && scripted->script ? scripted->script->refID : 0, scripted && scripted->eventList ? 1 : 0,
				linked ? (int)linked->flags : -1, pc ? pc->is3rdPerson : 0, pc ? pc->byte64C : 0, ui ? ui->currentMode : 0,
				PlayerSeat::Rides() ? 1 : 0);
		}
		if (lastRefID != refID)
			Log("onebody: native prompt %08X action %s", refID, action);
		lastRefID = refID;
	}

	static void SetActivatePromptText(TESObjectREFR* refr, const char* text)
	{
		HUDMainMenu* hud = HUDMainMenu::Get();
		if (hud && hud->crosshairRef == refr) ClearPromptKeyPrefix(hud->tile09C);
		BaseExtraList* xList = &refr->extraDataList;
		//retain the native cache/locking path; the sdk getter is a different implementation
		ExtraActivateRef* extra = ((ExtraActivateRef*(__thiscall*)(BaseExtraList*, UInt8))
			kAddr_XListGetByType)(xList, kXData_ExtraActivateRef);
		if (!extra) {
			//sdk game_heapalloc bypasses the original 0x401000 entry
			extra = ((ExtraActivateRef*(__cdecl*)(UInt32))0x401000)(sizeof(ExtraActivateRef));
			if (!extra) return;
			((void(__thiscall*)(ExtraActivateRef*))0x4338B0)(extra);
			xList->AddExtra(extra);
		}
		else {
			const char* cur = extra->activationPromptOverride.m_data;
			if (cur && !strcmp(cur, text)) return;
		}
		//native prompt setter 0x41ece0 lacks this reserve and the identical-content skip
		((void(__thiscall*)(String*, const char*, UInt32))kAddr_StringSet)(
			&extra->activationPromptOverride, text, 0x100);
	}

	void EnsureActivatePromptFor(TESObjectREFR* refr, const Config& config)
	{
		char text[64];
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		VehicleServicePolicy::InteractionAction interaction = config.livingMount
			? VehicleServicePolicy::kMount
			: ClassifyVehicleInteraction(refr, config, pc,
				VehicleServicePolicy::kLegacyActorFrame, false);
		BuildActivatePromptText(text, sizeof(text), interaction,
			config.livingMount
				? HorseOwnership::MountPrompt(refr, config.promptText)
				: config.promptText,
			config.livingMount ? HorseOwnership::DisplayName(refr) : refr->GetName());
		const char* customName = config.livingMount
			? HorseOwnership::CustomName(refr) : nullptr;
		if (customName) {
			size_t length = strlen(text);
			if (length + 1 < sizeof(text))
				snprintf(text + length, sizeof(text) - length, " %s", customName);
		}
		SetActivatePromptText(refr, text);
	}

	void ClearActivatePrompt(TESObjectREFR* refr)
	{
		ExtraActivateRef* extra = ((ExtraActivateRef*(__thiscall*)(BaseExtraList*, UInt8))
			kAddr_XListGetByType)(&refr->extraDataList, kXData_ExtraActivateRef);
		if (extra) ((void(__thiscall*)(String*, const char*, UInt32))kAddr_StringSet)(
			&extra->activationPromptOverride, nullptr, 0);
	}

	void ClearRobPrompt(UInt32 refID)
	{
		if (!refID || s_robPromptRefID != refID) return;
		s_robPromptRefID = 0;
		TESForm* form = LookupForm(refID);
		if (!form || !form->IsActor()) return;
		BaseExtraList* xList = &((TESObjectREFR*)form)->extraDataList;
		if (((ExtraActivateRef*(__thiscall*)(BaseExtraList*, UInt8))
			kAddr_XListGetByType)(xList, kXData_ExtraActivateRef))
			xList->RemoveByType(kXData_ExtraActivateRef);
		auto hud = HUDMainMenu::Get();
		auto ui = InterfaceManager::GetSingleton();
		if (hud && hud->crosshairRef == form && ui && ui->crosshairRef == form)
			((char(__cdecl*)(TESObjectREFR*, bool, bool))0x775A00)((TESObjectREFR*)form, false, true);
	}

	void UpdateRobPrompt(TESObjectREFR* xref)
	{
		bool onFoot = !Racing::Active() && !VehicleInteractionAccess::PlayerRideBlocksPrompt();
		UInt32 refID = onFoot && xref && RobbableRider(xref, nullptr) ? xref->refID : 0;
		if (s_robPromptRefID && s_robPromptRefID != refID) ClearRobPrompt(s_robPromptRefID);
		if (!refID) return;
		char text[64];
		BuildActivatePromptText(text, sizeof(text), VehicleServicePolicy::kRob, "", "");
		SetActivatePromptText(xref, text);
		auto hud = HUDMainMenu::Get();
		if (hud && hud->crosshairRef == xref) SetHudAction(hud->tile09C, text);
		if (s_robPromptRefID != refID) Log("rob: prompt on rider %08X", refID);
		s_robPromptRefID = refID;
	}

	static unsigned NearestRobbableRide(PlayerCharacter* pc, UInt32* outRiderID)
	{
		unsigned best = kMaxAiSessions;
		float bestD2 = kRobReach * kRobReach;
		NiVector3 aimOrigin, aimDirection;
		bool haveAim = CameraAimRay(aimOrigin, aimDirection);
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			if (!VehicleInteractionAccess::ActiveRiderAt(i) || VehicleInteractionAccess::LentAt(i)) continue;
			TESForm* form = LookupForm(VehicleInteractionAccess::VehicleAt(i));
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (!veh || !veh->parentCell) continue;
			Config* profile = ProfileForVehicle(veh);
			if (!profile || !RobbableProfile(*profile)) continue;
			TESForm* riderForm = LookupForm(VehicleInteractionAccess::RiderAt(i));
			if (!riderForm || !riderForm->IsActor() || ((Actor*)riderForm)->GetDead()) continue;
			float dx = veh->position.x - pc->position.x, dy = veh->position.y - pc->position.y,
				dz = veh->position.z - pc->position.z;
			float d2 = dx * dx + dy * dy + dz * dz;
			if (d2 >= bestD2) continue;
			if (haveAim) {
				float flat = sqrtf(dx * dx + dy * dy);
				if (flat > 1.0f && (dx * aimDirection.x + dy * aimDirection.y) / flat < -0.2f)
					continue;
			}
			bestD2 = d2;
			best = i;
			if (outRiderID) *outRiderID = VehicleInteractionAccess::RiderAt(i);
		}
		return best;
	}

	static void ClearRobNearPrompt()
	{
		s_robNearRiderID = 0;
		if (!s_robNearPrompt) return;
		s_robNearPrompt = false;
		HUDMainMenu* hud = HUDMainMenu::Get();
		if (!hud || !hud->tile09C) return;
		const char* current = ((const char*(__thiscall*)(Tile*, UInt32))kAddr_TileGetString)(
			hud->tile09C, kTileValue_string);
		char text[64];
		BuildActivatePromptText(text, sizeof(text), VehicleServicePolicy::kRob, "", "");
		if (current && !strcmp(current, text)) {
			TileString((UInt8*)hud->tile09C, "string", "");
			TileFloat((UInt8*)hud->tile09C, "visible", 0);
		}
	}

	void UpdateRobProximity(TESObjectREFR* xref)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || Racing::Active() || VehicleInteractionAccess::PlayerRideBlocksPrompt()) {
			ClearRobNearPrompt();
			return;
		}
		UInt32 riderID = 0;
		unsigned slot = NearestRobbableRide(pc, &riderID);
		//a crosshair on anything else keeps its own activation, only an empty crosshair
		//or the rider and bike themselves let the proximity press through
		bool competing = xref && xref->refID != riderID && (slot == kMaxAiSessions || xref->refID != VehicleInteractionAccess::VehicleAt(slot));
		if (slot == kMaxAiSessions || competing || SeatBoarding::Offered(xref)) {
			ClearRobNearPrompt();
			return;
		}
		if (!xref) {
			char text[64];
			BuildActivatePromptText(text, sizeof(text), VehicleServicePolicy::kRob, "", "");
			HUDMainMenu* hud = HUDMainMenu::Get();
			if (hud && hud->tile09C) {
				SetHudAction(hud->tile09C, text);
				ClearPromptKeyPrefix(hud->tile09C);
				float visible = ((float(__thiscall*)(Tile*, UInt32))kAddr_TileGetFloat)(
					hud->tile09C, kTileValue_visible);
				if (visible == 0) TileFloat((UInt8*)hud->tile09C, "visible", 1);
				if (hud->tile0B0 && ((float(__thiscall*)(Tile*, UInt32))kAddr_TileGetFloat)(
					hud->tile0B0, kTileValue_visible) != 0)
					TileFloat((UInt8*)hud->tile0B0, "visible", 0);
				s_robNearPrompt = true;
			}
		}
		if (s_robNearRiderID != riderID) Log("rob: in reach of rider %08X on %08X", riderID, VehicleInteractionAccess::VehicleAt(slot));
		s_robNearRiderID = riderID;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		bool pressed = input && !ConsoleIsOpen()
			&& RideControls::ControlState(eCtrlID_Activate, kKeyState_Pressed);
		if (pressed) VehicleInteractionAccess::QueueProximityRob(slot, riderID);
	}

	void ResetRobPrompts()
	{
		s_robPromptRefID = 0;
		s_robNearRiderID = 0;
		s_robNearPrompt = false;
	}
}

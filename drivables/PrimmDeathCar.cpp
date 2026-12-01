#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameUI.h"
#include "PrimmDeathCar.h"
#include "WorldDistribution.h"
#include "VehicleAccess.h"
#include "VehicleServiceTransactions.h"
#include "VehicleServicePolicy.h"
#include "SpawnRetirement.h"
#include "RideApi.h"
#include "ReferenceMoveApi.h"
#include "HudApi.h"
#include "SceneApi.h"
#include "Racing.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::PrimmDeathCar
{
	constexpr UInt32 kGetWorld = 0x575D70;
	constexpr UInt8 kPending = 0xFF;
	constexpr float kFadeSeconds = .35f;
	enum Phase { Idle, Prompt, FadeOut, Black, WaitScene, FadeIn };
	static Phase s_phase;
	static UInt32 s_vehicle, s_parent, s_arrival, s_tools, s_world, s_generation;
	static TESQuest* s_quest;
	constexpr UInt32 kDisplay = 0xD7892, kCasino = 0xD7845, kCasinoEnabler = 0x161FD0;
	static UInt8 s_button = kPending;
	static float s_elapsed;
	static bool s_updating, s_repairing, s_restored;
	static char s_message[384];
	//the sdk declares these primitives in its unlinked gameapi/gameobjects translation units
	static const _ShowMessageBox Show = (_ShowMessageBox)0x703E80;
	static const _ShowMessageBox_Callback ReadButton = (_ShowMessageBox_Callback)0x5B4A70;
	static UInt8* const Button = (UInt8*)0x118C684;
	static UInt32* const ScriptRef = (UInt32*)0x11CAC64;

	static bool Fade(float alpha)
	{
		UInt8* tile = HudTileChild(HudRootTile(), "vehPrimmRecoverySCR");
		if (!tile) return false;
		TileFloat(tile, "alpha", alpha);
		return true;
	}

	void Reset()
	{
		++s_generation;
		s_phase = Idle;
		s_button = kPending;
		s_elapsed = 0;
		s_restored = false;
		Fade(0);
	}

	void Bind(UInt8 modIndex)
	{
		Reset();
		UInt32 prefix = UInt32(modIndex) << 24;
		s_vehicle = modIndex == 0xFF ? 0 : prefix | 0xCBC;
		s_parent = modIndex == 0xFF ? 0 : prefix | 0xCBD;
		s_arrival = modIndex == 0xFF ? 0 : prefix | 0xCBF;
		TESForm* quest = modIndex == 0xFF ? nullptr : LookupForm(0xDA115);
		//esm quest forms survive save loads; the engine replaces their flags in place
		s_quest = quest && quest->typeID == kFormType_TESQuest ? (TESQuest*)quest : nullptr;
		s_tools = modIndex == 0xFF ? 0 : prefix | VehicleServicePolicy::kCarRepairToolsLocal;
	}

	static TESObjectREFR* Reference(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static bool Unlocked()
	{
		TESObjectREFR* enabler = Reference(kCasinoEnabler);
		//all three successful sheriff endings complete the quest; the casino uses this inverse parent
		return s_quest && (s_quest->questFlags & (TESQuest::kFlag_Completed | TESQuest::kFlag_Failed))
			== TESQuest::kFlag_Completed && enabler && enabler->GetDisabled();
	}

	static bool Available(PlayerCharacter* player, TESObjectREFR* display, TESObjectREFR* car)
	{
		TESObjectREFR* parent = Reference(s_parent), *arrival = Reference(s_arrival);
		if (!player || !display || !car || !parent || !arrival || !Unlocked()
			|| !WorldDistribution::DeathCarRepairAvailable(s_vehicle)
			|| display->GetDisabled() || !display->GetRefNiNode() || !parent->GetDisabled()
			|| car->GetRefNiNode() || arrival->GetDisabled() || VehicleBusy(s_vehicle)
			|| ActorIsRiding(player->refID) || Racing::ServiceBlocked(s_vehicle)) return false;
		if (!player->parentCell || player->parentCell->refID != kCasino
			|| display->parentCell != player->parentCell) return false;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetWorld, arrival);
		if (!world || world->refID != 0xDA726) return false;
		float dx = player->position.x - display->position.x, dy = player->position.y - display->position.y;
		float dz = player->position.z - display->position.z;
		return dx * dx + dy * dy + dz * dz <= 600 * 600;
	}

	static bool Requirements(PlayerCharacter* player, TESForm* tools)
	{
		UInt32 skill = 0;
		return tools && tools->typeID == kFormType_TESObjectMISC
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= 75
			&& VehicleAccess::RestorationPart(s_vehicle, skill) == s_tools && skill == 75
			&& WorldDistribution::RestorationCount(s_vehicle, s_tools) == 1 && RefItemCount(player, tools) >= 1;
	}

	static bool Repair()
	{
		if (s_repairing) return false;
		s_repairing = true;
		struct Guard { ~Guard() { s_repairing = false; } } guard;
		UInt32 vehicleID = s_vehicle, displayID = kDisplay, toolsID = s_tools;
		UInt32 world = SpawnedActorWorld(), generation = s_generation;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* display = Reference(displayID), *car = Reference(vehicleID);
		TESForm* tools = LookupForm(toolsID);
		if (!Available(player, display, car) || !Requirements(player, tools)) return false;
		SInt32 before = RefItemCount(player, tools);
		UInt32 playerFormID = player->refID;
		char fault[128];
		strncpy_s(fault, VehicleAccess::Fault(vehicleID), _TRUNCATE);
		auto recipientCurrent = [&]() {
			return world == SpawnedActorWorld() && PlayerCharacter::GetSingleton() == player
				&& LookupForm(playerFormID) == player && LookupForm(toolsID) == tools;
		};
		RefRemoveItem(player, tools, 1);
		//removeitem dispatches; resolve identities and compare recipe/fault content before committing
		if (!recipientCurrent()) return false;
		SInt32 removed = before - RefItemCount(player, tools);
		UInt32 skill = 0;
		const char* currentFault = VehicleAccess::Fault(vehicleID);
		bool restored = removed == 1 && generation == s_generation && s_vehicle == vehicleID
			&& s_tools == toolsID && Reference(displayID) == display
			&& Reference(vehicleID) == car && Available(player, display, car)
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= 75
			&& VehicleAccess::RestorationPart(vehicleID, skill) == toolsID && skill == 75
			&& WorldDistribution::RestorationCount(vehicleID, toolsID) == 1
			&& currentFault && !strcmp(currentFault, fault) && WorldDistribution::FinishDeathCarRepair(vehicleID);
		if (!restored && removed == 1) player->AddItem(tools, nullptr, 1);
		if (!recipientCurrent()) return false;
		Log("death car: display repair %08X consumed %ld restored %u", vehicleID, removed, restored ? 1u : 0u);
		return restored;
	}

	static void __cdecl Callback()
	{
		ReadButton();
		if (s_phase == Prompt && s_world == SpawnedActorWorld()) s_button = *Button;
	}

	bool Activate(TESObjectREFR* target, TESObjectREFR* activator)
	{
		if (!target || !s_vehicle || target->refID != kDisplay) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (activator != player || s_repairing || s_updating || s_phase != Idle || MessageMenu::Get()) return true;
		if (!Unlocked()) {
			CornerMessage("The Death Car can be restored once Primm has a sheriff and the casino has reopened.");
			return true;
		}
		if (!Available(player, Reference(kDisplay), Reference(s_vehicle))) return true;
		TESForm* tools = LookupForm(s_tools);
		SInt32 count = tools && tools->typeID == kFormType_TESObjectMISC ? RefItemCount(player, tools) : 0;
		std::snprintf(s_message, sizeof(s_message),
			"Vikki and Vance Death Car\n\nRepair 75: %s\nCar Repair Tools: %ld/1 (consumed)\n\n"
			"Restore the car and recover it outside the casino. You will move outside with it. Bring Jerry Cans.",
			player->avOwner.GetActorValue(kAVCode_Repair) >= 75 ? "met" : "too low", count);
		s_phase = Prompt;
		s_world = SpawnedActorWorld();
		s_button = kPending;
		*ScriptRef = player->refID;
		*Button = kPending;
		if (!Show(s_message, 0, 0, Callback, 0, 0x17, 0.0f, 0.0f, "Repair", "Leave", nullptr)) Reset();
		return true;
	}

	void Update(float dt)
	{
		if (s_phase == Idle || s_updating) return;
		s_updating = true;
		struct Guard { ~Guard() { s_updating = false; } } guard;
		if (s_world != SpawnedActorWorld()) { Reset(); return; }
		if (s_phase == Prompt) {
			if (MessageMenu::Get()) return;
			if (s_button != 0) { Reset(); return; }
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			if (!Available(player, Reference(kDisplay), Reference(s_vehicle))
				|| !Requirements(player, LookupForm(s_tools))) {
				Reset();
				CornerMessage("Repair 75 and one carried Car Repair Tools are required.");
				return;
			}
			if (!Fade(0)) {
				Reset();
				CornerMessage("Death Car repair could not start: the recovery menu is unavailable.");
				Log("death car: reveal tile missing; no payment taken");
				return;
			}
			s_phase = FadeOut;
			s_elapsed = 0;
			Log("death car: reveal started %08X", s_vehicle);
			return;
		}
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		//native player travel is asynchronous and may put the interface into a loading menu
		if (!ui || ui->currentMode != 1) {
			if (s_phase != WaitScene) Reset();
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		s_elapsed += dt > .1f ? .1f : dt;
		float progress = s_elapsed >= kFadeSeconds ? 1.0f : s_elapsed / kFadeSeconds;
		float smooth = progress * progress * (3 - 2 * progress);
		if (!Fade(s_phase == FadeOut ? smooth * 255 : s_phase == FadeIn ? (1 - smooth) * 255 : 255)) {
			Reset();
			return;
		}
		if (s_phase == FadeOut && progress == 1) {
			//render one fully black frame before changing either reference
			s_phase = Black;
			s_elapsed = 0;
		}
		else if (s_phase == Black) {
			UInt32 generation = s_generation;
			bool restored = Repair();
			if (generation != s_generation || s_world != SpawnedActorWorld()) return;
			s_restored = restored;
			s_phase = restored ? WaitScene : FadeIn;
			s_elapsed = 0;
			if (restored) {
				PlayerCharacter* player = PlayerCharacter::GetSingleton();
				TESObjectREFR* arrival = Reference(s_arrival);
				//0x5ccb20 queues player travel; publish the phase first and retain no pointers afterward
				if (player && arrival) MoveToRef(player, arrival, 0, 0, 0);
			}
		}
		else if (s_phase == WaitScene) {
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			TESObjectREFR* car = Reference(s_vehicle), *arrival = Reference(s_arrival);
			TESWorldSpace* world = player ? ThisCall<TESWorldSpace*>(kGetWorld, player) : nullptr;
			bool ready = world && world->refID == 0xDA726 && car && arrival
				&& !car->GetDisabled() && car->GetRefNiNode();
			if (ready) {
				float dx = player->position.x - arrival->position.x, dy = player->position.y - arrival->position.y;
				float dz = player->position.z - arrival->position.z;
				ready = dx * dx + dy * dy + dz * dz <= 600 * 600;
			}
			if ((ready && s_elapsed >= .15f) || s_elapsed >= 10) {
				Log("death car: recovery scene %s", ready ? "ready" : "travel/streaming timeout");
				s_phase = FadeIn;
				s_elapsed = 0;
			}
		}
		else if (s_phase == FadeIn && progress == 1) {
			bool restored = s_restored;
			Reset();
			CornerMessage(restored ? "Death Car restored outside the casino. Add Jerry Cans to drive it."
				: "Death Car repair could not be completed.");
		}
	}
}

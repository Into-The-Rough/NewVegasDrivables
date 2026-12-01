#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameUI.h"
#include "AlienRecovery.h"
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

namespace Drivables::AlienRecovery
{
	constexpr UInt32 kGetWorld = 0x575D70;
	constexpr UInt8 kPending = 0xFF;
	constexpr float kFadeSeconds = .35f;
	enum Phase { Idle, Prompt, FadeOut, Black, WaitScene, FadeIn };
	static Phase s_phase;
	static UInt32 s_vehicle, s_parent, s_arrival, s_tools, s_world, s_generation;
	constexpr UInt32 kCrew[] = { 0x174384, 0x174385, 0x174386 };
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
		UInt8* tile = HudTileChild(HudRootTile(), "vehAlienRecoverySCR");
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
		s_vehicle = modIndex == 0xFF ? 0 : prefix | 0xCC9;
		s_parent = modIndex == 0xFF ? 0 : prefix | 0xCCA;
		s_arrival = modIndex == 0xFF ? 0 : prefix | 0xCCB;
		s_tools = modIndex == 0xFF ? 0 : prefix | VehicleServicePolicy::kCarRepairToolsLocal;
	}

	static TESObjectREFR* Reference(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	bool IsCraft(UInt32 baseID)
	{
		return s_vehicle && baseID == ((s_vehicle & 0xFF000000) | 0xC6A);
	}

	static bool CrewDefeated()
	{
		//the enabled native ship identifies the encounter branch, even if the trait later changes
		TESObjectREFR* ship = Reference(kShip);
		if (!ship || ship->GetDisabled()) return false;
		for (UInt32 id : kCrew) {
			TESObjectREFR* crew = Reference(id);
			//getdead matches native 0x8844f0 with its strict flag; cleanup-disabled corpses still count
			if (!crew || !crew->IsActor() || !((Actor*)crew)->GetDead()) return false;
		}
		return true;
	}

	static bool AtCamp(PlayerCharacter* player)
	{
		if (!player || !player->parentCell) return false;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetWorld, player);
		if (!world || world->refID != 0xDA726) return false;
		float dx = player->position.x + 43700.48f, dy = player->position.y - 141406.3f;
		float dz = player->position.z - 5058.61f;
		return dx * dx + dy * dy + dz * dz <= 2000 * 2000;
	}

	static bool Available(PlayerCharacter* player, TESObjectREFR* ship, TESObjectREFR* car)
	{
		TESObjectREFR* parent = Reference(s_parent), *arrival = Reference(s_arrival);
		return AtCamp(player) && ship && car && parent && arrival && CrewDefeated()
			&& WorldDistribution::AlienRepairAvailable(s_vehicle)
			&& parent->GetDisabled() && car->GetDisabled() && !car->GetRefNiNode()
			&& !arrival->GetDisabled() && !VehicleBusy(s_vehicle)
			&& !ActorIsRiding(player->refID) && !Racing::Active();
	}

	const char* Refusal(UInt32 baseID)
	{
		if (!IsCraft(baseID)) return nullptr;
		if (WorldDistribution::AlienRecovered()) return "Alien Recon Craft already recovered.";
		if (!WorldDistribution::AlienRepairAvailable(s_vehicle)) return "Enable World placements and Alien Recon Craft recovery.";
		if (!AtCamp(PlayerCharacter::GetSingleton())) return "Recover the UFO at the alien camp north of Horowitz farmstead.";
		if (!CrewDefeated()) return "Defeat all three aliens in the Wild Wasteland encounter first.";
		if (!Available(PlayerCharacter::GetSingleton(), Reference(kShip), Reference(s_vehicle)))
			return "Recovery is unavailable. Dismount and finish any race first.";
		return nullptr;
	}

	static bool Requirements(PlayerCharacter* player, TESForm* tools)
	{
		UInt32 skill = 0;
		return tools && tools->typeID == kFormType_TESObjectMISC
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= 100
			&& VehicleAccess::RestorationPart(s_vehicle, skill) == s_tools && skill == 100
			&& WorldDistribution::RestorationCount(s_vehicle, s_tools) == 2 && RefItemCount(player, tools) >= 2;
	}

	static bool Repair()
	{
		if (s_repairing) return false;
		s_repairing = true;
		struct Guard { ~Guard() { s_repairing = false; } } guard;
		UInt32 vehicleID = s_vehicle, shipID = kShip, toolsID = s_tools;
		UInt32 world = SpawnedActorWorld(), generation = s_generation;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* ship = Reference(shipID), *car = Reference(vehicleID);
		TESForm* tools = LookupForm(toolsID);
		if (!Available(player, ship, car) || !Requirements(player, tools)) return false;
		SInt32 before = RefItemCount(player, tools);
		UInt32 playerFormID = player->refID;
		char fault[128];
		strncpy_s(fault, VehicleAccess::Fault(vehicleID), _TRUNCATE);
		auto recipientCurrent = [&]() {
			return world == SpawnedActorWorld() && PlayerCharacter::GetSingleton() == player
				&& LookupForm(playerFormID) == player && LookupForm(toolsID) == tools;
		};
		RefRemoveItem(player, tools, 2);
		//removeitem dispatches; resolve identities and compare recipe/fault content before committing
		if (!recipientCurrent()) return false;
		SInt32 removed = before - RefItemCount(player, tools);
		UInt32 skill = 0;
		const char* currentFault = VehicleAccess::Fault(vehicleID);
		bool restored = removed == 2 && generation == s_generation && s_vehicle == vehicleID
			&& s_tools == toolsID && Reference(shipID) == ship
			&& Reference(vehicleID) == car && Available(player, ship, car)
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= 100
			&& VehicleAccess::RestorationPart(vehicleID, skill) == toolsID && skill == 100
			&& WorldDistribution::RestorationCount(vehicleID, toolsID) == 2
			&& currentFault && !strcmp(currentFault, fault) && WorldDistribution::FinishAlienRepair(vehicleID);
		if (!restored && removed > 0 && removed <= 2) player->AddItem(tools, nullptr, removed);
		if (!recipientCurrent()) return false;
		Log("alien recovery: repair %08X consumed %ld restored %u", vehicleID, removed, restored ? 1u : 0u);
		return restored;
	}

	static void __cdecl Callback()
	{
		ReadButton();
		if (s_phase == Prompt && s_world == SpawnedActorWorld()) s_button = *Button;
	}

	void Request()
	{
		if (!s_vehicle || s_repairing || s_updating || s_phase != Idle || MessageMenu::Get()) return;
		if (const char* refusal = Refusal((s_vehicle & 0xFF000000) | 0xC6A)) {
			CornerMessage(refusal);
			return;
		}
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* tools = LookupForm(s_tools);
		SInt32 count = tools && tools->typeID == kFormType_TESObjectMISC ? RefItemCount(player, tools) : 0;
		std::snprintf(s_message, sizeof(s_message),
			"Alien Recon Craft\n\nRepair 100: %s\nCar Repair Tools: %ld/2 (consumed)\n\n"
			"Restore the UFO and recover it onto clear ground southwest of the camp. No fuel is required.",
			player->avOwner.GetActorValue(kAVCode_Repair) >= 100 ? "met" : "too low", count);
		s_phase = Prompt;
		s_world = SpawnedActorWorld();
		s_button = kPending;
		*ScriptRef = player->refID;
		*Button = kPending;
		if (!Show(s_message, 0, 0, Callback, 0, 0x17, 0.0f, 0.0f, "Recover", "Leave", nullptr)) Reset();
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
			if (!Available(player, Reference(kShip), Reference(s_vehicle))
				|| !Requirements(player, LookupForm(s_tools))) {
				Reset();
				CornerMessage("Stay at the cleared alien camp with Repair 100 and two carried Car Repair Tools.");
				return;
			}
			if (!Fade(0)) {
				Reset();
				CornerMessage("UFO recovery could not start: the recovery menu is unavailable.");
				Log("alien recovery: reveal tile missing; no payment taken");
				return;
			}
			s_phase = FadeOut;
			s_elapsed = 0;
			Log("alien recovery: reveal started %08X", s_vehicle);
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
			TESObjectREFR* car = Reference(s_vehicle), *arrival = Reference(s_arrival), *ship = Reference(kShip);
			TESWorldSpace* world = player ? ThisCall<TESWorldSpace*>(kGetWorld, player) : nullptr;
			bool ready = world && world->refID == 0xDA726 && car && arrival
				&& !car->GetDisabled() && car->GetRefNiNode()
				&& ship && ship->GetDisabled();
			if (ready) {
				float dx = player->position.x - arrival->position.x, dy = player->position.y - arrival->position.y;
				float dz = player->position.z - arrival->position.z;
				ready = dx * dx + dy * dy + dz * dz <= 600 * 600;
			}
			if ((ready && s_elapsed >= .15f) || s_elapsed >= 10) {
				Log("alien recovery: recovery scene %s", ready ? "ready" : "travel/streaming timeout");
				s_phase = FadeIn;
				s_elapsed = 0;
			}
		}
		else if (s_phase == FadeIn && progress == 1) {
			bool restored = s_restored;
			Reset();
			CornerMessage(restored ? "Alien Recon Craft recovered. No fuel or coolant is required."
				: "UFO recovery could not be completed.");
		}
	}
}

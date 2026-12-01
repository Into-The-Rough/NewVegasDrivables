#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "CoveredVehicle.h"
#include "WorldDistribution.h"
#include "VehicleAccess.h"
#include "VehicleServiceTransactions.h"
#include "VehicleServicePolicy.h"
#include "SpawnRetirement.h"
#include "RideApi.h"
#include "HudApi.h"
#include "SceneApi.h"
#include "Racing.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::CoveredVehicle
{
	constexpr UInt32 kGetWorld = 0x575D70;
	constexpr UInt8 kPending = 0xFF;
	constexpr float kFadeSeconds = .35f;
	enum Phase { Idle, Prompt, FadeOut, Black, WaitScene, FadeIn };
	static Phase s_phase;
	static UInt32 s_vehicle, s_cover, s_tools, s_world, s_generation, s_prefix;
	static UInt32 s_repair = 75, s_requiredTools = 1;
	static const struct Discovery { UInt32 vehicle, cover; const char* name; const char* title; UInt32 repair = 75, tools = 1; } kDiscoveries[] = {
		{ 0xCB3, 0xCB6, "Hotrod", "Covered Hotrod" },
		{ 0xCC0, 0xCC3, "Interceptor", "Covered Vehicle" },
		{ 0xCD0, 0xCD3, "Commonwealth Tank", "Covered Commonwealth Tank", 100, 2 },
		{ 0xCC7, 0xCD6, "M26 Pershing", "Covered M26 Pershing", 100, 2 },
		{ 0xCE0, 0xCE3, "LVTP-8A Marine APC", "Covered Marine APC", 100, 2 }
	};
	static const char* s_name = kDiscoveries[0].name;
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
		UInt8* tile = HudTileChild(HudRootTile(), "vehHotrodRevealSCR");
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
		s_prefix = prefix;
		s_name = kDiscoveries[0].name;
		s_repair = kDiscoveries[0].repair;
		s_requiredTools = kDiscoveries[0].tools;
		s_vehicle = modIndex == 0xFF ? 0 : prefix | kDiscoveries[0].vehicle;
		s_cover = modIndex == 0xFF ? 0 : prefix | kDiscoveries[0].cover;
		s_tools = modIndex == 0xFF ? 0 : prefix | VehicleServicePolicy::kCarRepairToolsLocal;
	}

	static TESObjectREFR* Reference(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static bool Available(PlayerCharacter* player, TESObjectREFR* cover, TESObjectREFR* car)
	{
		if (!player || !cover || !car || !WorldDistribution::CoveredRepairAvailable(s_vehicle)
			|| cover->GetDisabled() || !cover->GetRefNiNode() || !car->GetDisabled()
			|| car->GetRefNiNode() || VehicleBusy(s_vehicle) || ActorIsRiding(player->refID)
			|| Racing::ServiceBlocked(s_vehicle)) return false;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetWorld, cover);
		if (!world || world != ThisCall<TESWorldSpace*>(kGetWorld, player)) return false;
		float dx = player->position.x - cover->position.x, dy = player->position.y - cover->position.y;
		float dz = player->position.z - cover->position.z;
		return dx * dx + dy * dy + dz * dz <= 600 * 600;
	}

	static bool Requirements(PlayerCharacter* player, TESForm* tools)
	{
		UInt32 skill = 0;
		return tools && tools->typeID == kFormType_TESObjectMISC
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= s_repair
			&& VehicleAccess::RestorationPart(s_vehicle, skill) == s_tools && skill == s_repair
			&& WorldDistribution::RestorationCount(s_vehicle, s_tools) == s_requiredTools && RefItemCount(player, tools) >= SInt32(s_requiredTools);
	}

	static bool Repair()
	{
		if (s_repairing) return false;
		s_repairing = true;
		struct Guard { ~Guard() { s_repairing = false; } } guard;
		UInt32 vehicleID = s_vehicle, coverID = s_cover, toolsID = s_tools;
		UInt32 required = s_repair, count = s_requiredTools;
		UInt32 world = SpawnedActorWorld(), generation = s_generation;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* cover = Reference(coverID), *car = Reference(vehicleID);
		TESForm* tools = LookupForm(toolsID);
		if (!Available(player, cover, car) || !Requirements(player, tools)) return false;
		SInt32 before = RefItemCount(player, tools);
		UInt32 playerFormID = player->refID;
		char fault[128];
		strncpy_s(fault, VehicleAccess::Fault(vehicleID), _TRUNCATE);
		auto recipientCurrent = [&]() {
			return world == SpawnedActorWorld() && PlayerCharacter::GetSingleton() == player
				&& LookupForm(playerFormID) == player && LookupForm(toolsID) == tools;
		};
		RefRemoveItem(player, tools, count);
		//removeitem dispatches; resolve identities and compare recipe/fault content before committing
		if (!recipientCurrent()) return false;
		SInt32 removed = before - RefItemCount(player, tools);
		UInt32 skill = 0;
		const char* currentFault = VehicleAccess::Fault(vehicleID);
		bool restored = removed == SInt32(count) && required == s_repair && count == s_requiredTools && generation == s_generation && s_vehicle == vehicleID
			&& s_cover == coverID && s_tools == toolsID && Reference(coverID) == cover
			&& Reference(vehicleID) == car && Available(player, cover, car)
			&& player->avOwner.GetActorValue(kAVCode_Repair) >= s_repair
			&& VehicleAccess::RestorationPart(vehicleID, skill) == toolsID && skill == s_repair
			&& WorldDistribution::RestorationCount(vehicleID, toolsID) == count
			&& currentFault && !strcmp(currentFault, fault) && WorldDistribution::FinishCoveredRepair(vehicleID);
		if (!restored && removed > 0 && removed <= SInt32(count)) player->AddItem(tools, nullptr, removed);
		if (!recipientCurrent()) return false;
		Log("covered vehicle: covered repair %08X consumed %ld restored %u", vehicleID, removed, restored ? 1u : 0u);
		return restored;
	}

	static void __cdecl Callback()
	{
		ReadButton();
		if (s_phase == Prompt && s_world == SpawnedActorWorld()) s_button = *Button;
	}

	bool Activate(TESObjectREFR* target, TESObjectREFR* activator)
	{
		if (!target || !s_tools) return false;
		const Discovery* discovery = nullptr;
		for (const auto& entry : kDiscoveries)
			if (target->refID == (s_prefix | entry.cover)) { discovery = &entry; break; }
		if (!discovery) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (activator != player || s_repairing || s_updating || s_phase != Idle || MessageMenu::Get()) return true;
		s_vehicle = s_prefix | discovery->vehicle;
		s_cover = s_prefix | discovery->cover;
		s_name = discovery->name;
		s_repair = discovery->repair;
		s_requiredTools = discovery->tools;
		if (!Available(player, Reference(s_cover), Reference(s_vehicle))) return true;
		TESForm* tools = LookupForm(s_tools);
		SInt32 count = tools && tools->typeID == kFormType_TESObjectMISC ? RefItemCount(player, tools) : 0;
		std::snprintf(s_message, sizeof(s_message),
			"%s\n\nRepair %u: %s\nCar Repair Tools: %ld/%u (consumed)\n\n"
			"Repair the engine and remove the cover. Jerry Cans will be needed to drive it.",
			discovery->title, s_repair, player->avOwner.GetActorValue(kAVCode_Repair) >= s_repair ? "met" : "too low", count, s_requiredTools);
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
			if (!Available(player, Reference(s_cover), Reference(s_vehicle))
				|| !Requirements(player, LookupForm(s_tools))) {
				Reset();
				std::snprintf(s_message, sizeof(s_message), "Repair %u and %u carried Car Repair Tools are required.", s_repair, s_requiredTools);
				CornerMessage(s_message);
				return;
			}
			if (!Fade(0)) {
				Reset();
				CornerMessage("Vehicle repair could not start: the reveal menu is unavailable.");
				Log("covered vehicle: reveal tile missing; no payment taken");
				return;
			}
			s_phase = FadeOut;
			s_elapsed = 0;
			Log("covered vehicle: reveal started %08X", s_vehicle);
			return;
		}
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1) { Reset(); return; }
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
		}
		else if (s_phase == WaitScene) {
			TESObjectREFR* cover = Reference(s_cover), *car = Reference(s_vehicle);
			bool ready = cover && car && cover->GetDisabled() && !cover->GetRefNiNode()
				&& !car->GetDisabled() && car->GetRefNiNode();
			if ((ready && s_elapsed >= .15f) || s_elapsed >= 2) {
				Log("covered vehicle: reveal scene %s", ready ? "ready" : "streaming timeout");
				s_phase = FadeIn;
				s_elapsed = 0;
			}
		}
		else if (s_phase == FadeIn && progress == 1) {
			bool restored = s_restored;
			Reset();
			std::snprintf(s_message, sizeof(s_message), restored ? "%s restored. Add Jerry Cans to drive it."
				: "%s repair could not be completed.", s_name);
			CornerMessage(s_message);
		}
	}
}

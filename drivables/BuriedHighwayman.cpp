#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "BuriedHighwayman.h"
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
#include <cstdio>
#include <cstring>

namespace Drivables::BuriedHighwayman
{
	constexpr UInt32 kMessageButton = 0x118C684;
	constexpr UInt32 kGetWorld = 0x575D70;
	constexpr UInt8 kPending = 0xFF;
	static UInt32 s_vehicle, s_tools, s_promptWorld;
	static UInt8 s_button = kPending;
	static bool s_prompt, s_repairing;
	static char s_message[384];

	void Reset()
	{
		s_prompt = false;
		s_button = kPending;
	}

	void Bind(UInt8 modIndex)
	{
		Reset();
		s_vehicle = modIndex == 0xFF ? 0 : (UInt32(modIndex) << 24) | 0xCAA;
		s_tools = modIndex == 0xFF ? 0 : (UInt32(modIndex) << 24) | VehicleServicePolicy::kCarRepairToolsLocal;
	}

	static TESObjectREFR* Reference(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static bool Available(PlayerCharacter* player, TESObjectREFR* wreck, TESObjectREFR* car)
	{
		if (!player || !wreck || !car || !WorldDistribution::HighwaymanRepairAvailable(s_vehicle)
			|| wreck->GetDisabled() || !wreck->GetRefNiNode() || !car->GetDisabled()
			|| car->GetRefNiNode() || VehicleBusy(s_vehicle) || Racing::ServiceBlocked(s_vehicle)) return false;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetWorld, wreck);
		if (!world || world != ThisCall<TESWorldSpace*>(kGetWorld, player)) return false;
		float dx = player->position.x - wreck->position.x, dy = player->position.y - wreck->position.y;
		float dz = player->position.z - wreck->position.z;
		return dx * dx + dy * dy + dz * dz <= 600 * 600;
	}

	static bool Repair()
	{
		if (s_repairing) return false;
		s_repairing = true;
		struct Guard { ~Guard() { s_repairing = false; } } guard;
		UInt32 vehicleID = s_vehicle, toolsID = s_tools, world = SpawnedActorWorld();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* wreck = Reference(kWreck), *car = Reference(vehicleID);
		TESForm* tools = LookupForm(toolsID);
		if (!Available(player, wreck, car) || !tools || tools->typeID != kFormType_TESObjectMISC
			|| !(player->avOwner.GetActorValue(kAVCode_Repair) >= 100)) return false;
		UInt32 repair = 0;
		if (VehicleAccess::RestorationPart(vehicleID, repair) != toolsID || repair != 100) return false;
		SInt32 before = RefItemCount(player, tools);
		if (before < 2) return false;
		UInt32 playerFormID = player->refID;
		char fault[128];
		strncpy_s(fault, VehicleAccess::Fault(vehicleID), _TRUNCATE);
		auto recipientCurrent = [&]() {
			return world == SpawnedActorWorld() && PlayerCharacter::GetSingleton() == player
				&& LookupForm(playerFormID) == player && LookupForm(toolsID) == tools;
		};
		RefRemoveItem(player, tools, 2);
		//removeitem can load a save, delete either ref, or recursively activate the wreck
		if (!recipientCurrent()) return false;
		SInt32 removed = before - RefItemCount(player, tools);
		const char* currentFault = VehicleAccess::Fault(vehicleID);
		bool restored = removed == 2 && s_vehicle == vehicleID && s_tools == toolsID
			&& Reference(kWreck) == wreck && Reference(vehicleID) == car
			&& Available(player, wreck, car) && player->avOwner.GetActorValue(kAVCode_Repair) >= 100
			&& VehicleAccess::RestorationPart(vehicleID, repair) == toolsID && repair == 100
			&& currentFault && !strcmp(currentFault, fault)
			&& WorldDistribution::FinishHighwaymanRepair(vehicleID);
		if (!restored && removed > 0 && removed <= 2) player->AddItem(tools, nullptr, removed);
		if (!recipientCurrent()) return false;
		Log("highwayman: wreck repair %08X consumed %ld restored %u", vehicleID, removed, restored ? 1u : 0u);
		return restored;
	}

	static int __cdecl Callback()
	{
		//native message callback copies the chosen button to the script message global
		int result = ((int(__cdecl*)())0x5B4A70)();
		if (s_prompt && s_promptWorld == SpawnedActorWorld()) s_button = *(UInt8*)kMessageButton;
		return result;
	}

	bool Activate(TESObjectREFR* target, TESObjectREFR* activator)
	{
		if (!target || target->refID != kWreck) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (activator != player || s_repairing || s_prompt || MessageMenu::Get()) return true;
		if (!Available(player, Reference(kWreck), Reference(s_vehicle))) return true;
		TESForm* tools = LookupForm(s_tools);
		SInt32 count = tools && tools->typeID == kFormType_TESObjectMISC ? RefItemCount(player, tools) : 0;
		std::snprintf(s_message, sizeof(s_message),
			"Wrecked Highwayman\n\nRepair 100: %s\nCar Repair Tools: %ld/2 (consumed)\n\n"
			"Restore the car and recover it onto dry ground north of the wreck. Energy Cells or Microfusion Cells will be needed to drive it.",
			player->avOwner.GetActorValue(kAVCode_Repair) >= 100 ? "met" : "too low", count);
		s_prompt = true;
		s_promptWorld = SpawnedActorWorld();
		s_button = kPending;
		*(UInt32*)0x11CAC64 = player->refID;
		*(UInt8*)kMessageButton = kPending;
		using ShowMessage = bool(__cdecl*)(const char*, UInt32, UInt32, void*, UInt32, UInt32, float, float, ...);
		if (!((ShowMessage)0x703E80)(s_message, 0, 0, (void*)Callback, 0, 0x17,
			0.0f, 0.0f, "Repair", "Leave", nullptr)) Reset();
		return true;
	}

	void Update()
	{
		if (!s_prompt) return;
		if (s_promptWorld != SpawnedActorWorld()) { Reset(); return; }
		if (MessageMenu::Get()) return;
		UInt8 button = s_button;
		Reset();
		if (button != 0) return;
		UInt32 world = SpawnedActorWorld();
		bool repaired = Repair();
		if (world == SpawnedActorWorld()) CornerMessage(repaired
			? "Highwayman restored on dry ground north of the wreck. Add Energy Cells or Microfusion Cells."
			: "Repair could not be completed. Repair 100 and two Car Repair Tools are required.");
	}
}

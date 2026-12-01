#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameUI.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/jip_core.h"
#include "Config.h"
#include "VehicleCargo.h"
#include "SceneApi.h"
#include "Log.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables
{
	Config* ProfileForVehicle(TESObjectREFR* vehicle);
	void CornerMessage(const char* message);
}

namespace Drivables::VehicleCargo
{
	using TransferFn = void(__thiscall*)(ContainerMenu*, void*, ContChangesEntry*, SInt32);
	static TransferFn s_transfer = nullptr;
	static bool s_transferring = false;
	constexpr UInt32 kTransferEntry = 0x75D6B0;

	__declspec(naked) static void TransferOriginal()
	{
		__asm {
			push ebp
			mov ebp, esp
			sub esp, 0x54
			JMP_EAX(0x75D6B6)
		}
	}

	static double ItemWeight(ContChangesEntry* entry, PlayerCharacter* player)
	{
		TESForm* form = entry->type;
		if (form->IsPersistentOrQuestItem()) return 0;
		//the base-form weight primitive omits weapon mods; match the native inventory/stat panel path
		if (form->typeID == kFormType_TESObjectWEAP) {
			double weight = ThisCall<double>(0x4BE380, entry->weapon,
				entry->HasWeaponMod(TESObjectWEAP::kWeaponModEffect_DecreaseWeight));
			if (weight >= 10) {
				float multiplier = 1;
				ApplyPerkModifiers(kPerkEntry_AdjustHeavyWeaponWeight, player, &multiplier);
				weight *= multiplier;
			}
			return weight;
		}
		double weight = CdeclCall<double>(0x48EBC0, form, player->isHardcore == 1);
		return weight == -1 ? 0 : weight;
	}

	static void __fastcall TransferHook(ContainerMenu* menu, void*, void* row,
		ContChangesEntry* entry, SInt32 count)
	{
		if (!menu || menu->currentItems != &menu->leftItems) {
			s_transfer(menu, row, entry, count);
			return;
		}
		TESObjectREFR* vehicle = menu->containerRef;
		Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!config || !HasVehicleStorage(*config) || config->cargoLimit <= 0) {
			s_transfer(menu, row, entry, count);
			return;
		}
		if (s_transferring || count <= 0 || !row || !entry
			|| menu != ContainerMenu::Get() || menu->leftItems.GetTileFromItem(&entry) != row
			|| !entry->type) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		s_transferring = true;
		struct Reset { ~Reset() { s_transferring = false; } } reset;
		UInt32 vehicleID = vehicle->refID;
		UInt32 itemID = entry->type->refID;
		float limit = config->cargoLimit;
		double incoming = ItemWeight(entry, player) * count;
		//perk/native weight hooks can re-enter; discard borrowed menu data when its identity changes
		auto current = [&]() {
			return ContainerMenu::Get() == menu && PlayerCharacter::GetSingleton() == player
				&& menu->containerRef == vehicle
				&& LookupForm(vehicleID) == vehicle && !vehicle->IsDeleted()
				&& menu->currentItems == &menu->leftItems && menu->leftItems.GetTileFromItem(&entry) == row
				&& entry->type && entry->type->refID == itemID;
		};
		if (!current()) return;
		float stored = 0;
		bool weighed = VehicleCargoWeight(vehicle, stored);
		if (!current()) return;
		if (!weighed || !std::isfinite(stored) || stored < 0
			|| !std::isfinite(incoming) || incoming < 0 || !std::isfinite(limit)) {
			Log("cargo: refused unknown weight vehicle %08X item %08X count %d", vehicleID, itemID, count);
			CornerMessage("Unable to check cargo weight. Nothing was stored.");
			return;
		}
		if (double(stored) + incoming > double(limit) + 0.001) {
			char message[160];
			sprintf_s(message, "Cargo: %.0f / %.0f lb. That stack weighs %.1f lb.", stored, limit, incoming);
			Log("cargo: refused vehicle %08X item %08X count %d stored %.3f added %.3f limit %.0f",
				vehicleID, itemID, count, stored, incoming, limit);
			CornerMessage(message);
			return;
		}
		s_transfer(menu, row, entry, count);
		//the original dispatches inventory events; no borrowed pointer is used after it
	}

	bool Ready() { return s_transfer != nullptr; }

	void InitHooks()
	{
		if (s_transfer) return;
		//stewie's store-all calls this function directly, bypassing the vanilla callback call site
		constexpr UInt8 expected[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x54 };
		if (memcmp((void*)kTransferEntry, expected, sizeof(expected))) {
			Log("cargo: transfer entry already patched, limited storage disabled");
			return;
		}
		s_transfer = (TransferFn)TransferOriginal;
		WriteRelJump(kTransferEntry, (UInt32)TransferHook);
		SafeWrite8(kTransferEntry + 5, 0x90);
		Log("cargo: deposit limits installed, native transfer and store-all covered");
	}
}

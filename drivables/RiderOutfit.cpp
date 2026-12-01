#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "RiderOutfit.h"
#include "VehicleServiceAccess.h"
#include "Log.h"

namespace Drivables::RiderOutfit {
	struct Armour {
		UInt32 carried = 0, worn = 0;
	};

	static bool Worn(const ExtraContainerChanges::EntryData* entry)
	{
		if (!entry->extendData) return false;
		for (auto* node = &entry->extendData->m_listHead; node; node = node->next)
			if (node->data && node->data->HasType(kXData_ExtraWorn)) return true;
		return false;
	}

	static Armour Count(Actor* rider)
	{
		Armour armour;
		auto* changes = ((ExtraContainerChanges::Data * (__cdecl*)(TESObjectREFR*)) kAddr_GetInvChanges)(rider);
		if (!changes || !changes->objList) return armour;
		for (auto* node = &changes->objList->m_listHead; node; node = node->next) {
			const ExtraContainerChanges::EntryData* entry = node->data;
			if (!entry || !entry->type || entry->type->typeID != kFormType_TESObjectARMO) continue;
			armour.carried++;
			if (Worn(entry)) armour.worn++;
		}
		return armour;
	}

	//actor::resetinventory, the resetinventory console command calls it with false
	constexpr UInt32 kVtblResetInventory = 0x208;

	void Dress(TESObjectREFR* spawned)
	{
		if (!spawned || !spawned->IsActor() || !spawned->baseForm || spawned->baseForm->typeID != kFormType_TESNPC) return;
		auto* rider = (Actor*)spawned;
		if (Count(rider).carried) return;
		(*(void(__thiscall**)(Actor*, bool))(*(UInt8**)rider + kVtblResetInventory))(rider, false);
		const Armour armour = Count(rider);
		Log("rider outfit: %08X base %08X carried no armour at spawn, inventory rolled again, armour carried %u worn %u",
			rider->refID, rider->baseForm->refID, armour.carried, armour.worn);
	}

	void Report(Actor* rider)
	{
		if (!rider) return;
		BipedAnim* biped = rider->GetBipedAnim();
		const BipedAnim::Data* body = biped ? &biped->slotData[BipedAnim::kSlot_UpperBody] : nullptr;
		TESForm* item = body ? body->item : nullptr;
		const char* kind = !biped ? "no biped" : !item ? "empty"
			: item->typeID == kFormType_TESObjectARMO  ? "armour"
													   : "bare";
		const Armour armour = Count(rider);
		Log("rider outfit: %08X base %08X upper body %08X %s, model %u, armour carried %u worn %u", rider->refID,
			rider->baseForm ? rider->baseForm->refID : 0, item ? item->refID : 0, kind, body && body->object ? 1u : 0u,
			armour.carried, armour.worn);
	}
}

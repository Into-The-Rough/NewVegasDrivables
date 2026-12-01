#pragma once
#include "Config.h"

class TESObjectREFR;
class TESForm;

namespace Drivables
{
	SInt32 RefItemCount(TESObjectREFR* ref, TESForm* item);
	void RefRemoveItem(TESObjectREFR* ref, TESForm* item, SInt32 count);
	bool RepairVehicle(UInt32 refID);
	bool RepairVehicleDamage(UInt32 refID, float healthToRestore);
	bool RestoreVehiclePart(UInt32 refID);
	bool RefuelVehicle(UInt32 refID);
}

#pragma once
#include "internal/base_defs.h"

class Actor;
class TESObjectREFR;

namespace Drivables
{
	void ApplyParkedFlats(TESObjectREFR* vehicle, UInt8 mask, UInt8 previous);
	bool ParkedConform(Actor* vehicle);
	void ParkVehicle(Actor* vehicle);
	bool ParkedHold(Actor* vehicle);
	bool ParkedFrozenContains(UInt32 refID);
}

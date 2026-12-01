#pragma once
#include "Config.h"

class TESObjectREFR;

namespace Drivables
{
	TESObjectREFR* ApiResolveVehicle(UInt32 refID);
	TESObjectREFR* ResolveDrivable(UInt32 refID);
}

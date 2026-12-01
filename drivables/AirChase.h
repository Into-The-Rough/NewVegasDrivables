#pragma once
#include "nvse/GameObjects.h"
#include "drivables/RideNavigation.h"

namespace Drivables::AirChase
{
	//an air chase never ends on distance: a rotorcraft that falls past its leash is
	//brought back inside it, along its own bearing from the target, and keeps hunting
	//returns true when the ride was hauled back and the end reason has been cleared
	bool HaulBack(TESObjectREFR* vehicle, RideNavigation::State& nav, float leash, const char*& endReason);
}

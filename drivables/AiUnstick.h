#pragma once
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/DriveActions.h"
#include "drivables/RideNavigation.h"

//a traffic ride that asks to move and makes no headway is stuck whatever its steering mode, out of the
//player's view it is put on clear ground on the road it last drove, else freed where it stands, and the
//ride carries on. in view it keeps trying until the player looks away

namespace Drivables::AiUnstick {
	//a ground hull or a living mount with its rider the repair puts back, never an aircraft, a boat or a journey's ride
	bool Repairs(TESObjectREFR* vehicle, const Config& config);
	//what follows for the ride once its lanes give up on it
	const char* GiveUpAnswer(TESObjectREFR* vehicle, const Config& config, bool reseated);
	//per ai frame after navigation, a wedge end reason is cleared while the ride can still be repaired. a ride with no
	//wheel on the ground is stuck whatever it asks for. a mount put back stands braked until its rider settles
	void Frame(TESObjectREFR* vehicle, const Config& config, UInt32 bank, RideNavigation::State& nav,
		DriveActions& actions, float dt, const char*& endReason, bool unsupported = false);
}

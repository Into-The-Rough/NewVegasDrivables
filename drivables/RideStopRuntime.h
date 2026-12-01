#pragma once
#include <cstdint>
#include "RideStop.h"

//the current ai bank's pull up: begun for a reason, stepped each frame of the ai ride until its rider is out

namespace Drivables::RideStopRuntime {
	//false when the ride cannot pull up and ends where it is
	bool Begin(RideStop::Reason reason);
	//the stop just begun ends a journey where it was going, its mount may rear before the rider steps down
	void Arrived();
	//index is the ai bank's slot, the pull up's controls replace the frame's drive actions
	void Frame(uint32_t index, float dt);
}

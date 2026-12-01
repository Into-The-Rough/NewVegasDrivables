#pragma once
#include "nvse/GameObjects.h"

namespace Drivables {
	struct Config;
}

namespace Drivables::HotPipe {
	//per ride frame, soaks the header of this vehicle from engine load
	void Ride(TESObjectREFR* vehicle, const Config& config, bool engineOn, float rpm, float throttle,
		float speed, float dt);
	//per game frame, cools every header, lights the pipe shells, ticks parked bikes as they cool
	void Update(float dt);
	void Reset();
}

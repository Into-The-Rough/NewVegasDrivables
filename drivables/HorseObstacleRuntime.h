#pragma once
#include "HorseObstacle.h"

namespace Drivables::HorseObstacleRuntime {
	HorseObstacle::Decision Update(HorseObstacle::Input input,
		void (*observe)(const HorseTravel::Observation&) = nullptr);
	void Reset();
}

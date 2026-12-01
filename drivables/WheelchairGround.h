#pragma once
#include "WheelClearance.h"

namespace Drivables::WheelchairGround {
	bool Correct(WheelClearance::State& history, const Config& config,
		const WheelClearance::Scene& scene, const WheelClearance::Motion& motion,
		const SuspensionWheelVisualFrame& wheels, const float* radius);
}

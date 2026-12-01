#pragma once
#include "WheelClearance.h"
#include "BicycleGroundDiagnostics.h"

namespace Drivables::BicyclePresentation {
	bool Correct(WheelClearance::State& history, const Config& config,
		const WheelClearance::Scene& scene, const WheelClearance::Motion& motion,
		const SuspensionWheelVisualFrame& wheels, const float* radius,
		BicycleGroundDiagnostics::Result* trace = nullptr);
}

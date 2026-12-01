#pragma once

#include <cmath>

namespace Drivables::BonnetFlight
{
	constexpr float kAirflowSpeed = 420.0f;
	constexpr float kWindLift = 650.0f;
	constexpr float kStandingLift = 560.0f;
	constexpr float kStandingForward = 260.0f;
	constexpr float kRearwardBase = 360.0f;
	constexpr float kRearwardLimit = 620.0f;
	constexpr float kRearwardFraction = 0.2f;
	constexpr float kTumble = 4.5f;
	constexpr float kRoll = 0.8f;

	struct Launch
	{
		float forward = kStandingForward;
		float up = kStandingLift;
		float tumble = -kTumble;
	};

	inline Launch ForSpeed(float forwardGameSpeed)
	{
		Launch launch;
		if (std::isfinite(forwardGameSpeed) && forwardGameSpeed >= kAirflowSpeed) {
			float rearward = kRearwardBase + forwardGameSpeed * kRearwardFraction;
			if (rearward > kRearwardLimit) rearward = kRearwardLimit;
			launch.forward = -rearward;
			launch.up = kWindLift;
		}
		return launch;
	}
}

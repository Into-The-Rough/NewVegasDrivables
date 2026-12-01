#pragma once

#include <cmath>

namespace Drivables::HopperRideHeight
{
	constexpr float kFrequencyHz = 1.2f;
	//game units, a larger jump between hull and average is a teleport and snaps the average
	constexpr float kSnapDistance = 400.0f;
	constexpr float kMaximumOffset = 150.0f;
	constexpr float kStep = 1.0f / 120.0f;

	struct State
	{
		float z = 0, velocity = 0;
		bool valid = false;
	};

	//returns hull height minus the average, the amount the shoulder drops to hold the boom on the average
	inline float Advance(State& state, float hullZ, float dt)
	{
		if (!std::isfinite(hullZ)) {
			state = State();
			return 0;
		}
		if (!state.valid || !std::isfinite(state.z) || !std::isfinite(state.velocity)
			|| std::fabs(hullZ - state.z) > kSnapDistance) {
			state.z = hullZ;
			state.velocity = 0;
			state.valid = true;
			return 0;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (dt > 0.1f) dt = 0.1f;
		constexpr float omega = 6.2831853f * kFrequencyHz;
		while (dt > 0) {
			float step = dt < kStep ? dt : kStep;
			state.velocity += (omega * omega * (hullZ - state.z) - 2.0f * omega * state.velocity) * step;
			state.z += state.velocity * step;
			dt -= step;
		}
		float offset = hullZ - state.z;
		if (offset > kMaximumOffset) offset = kMaximumOffset;
		else if (offset < -kMaximumOffset) offset = -kMaximumOffset;
		return offset;
	}
}

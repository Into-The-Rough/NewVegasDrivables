#pragma once

#include <cmath>

namespace MotorcycleAirControl
{
	constexpr float kPitchAcceleration = 2.5f;
	constexpr float kPitchRateLimit = 1.2f;

	inline float Command(float forward, float back)
	{
		if (!std::isfinite(forward) || !std::isfinite(back)) return 0;
		forward = forward < 0 ? 0 : forward > 1 ? 1 : forward;
		back = back < 0 ? 0 : back > 1 ? 1 : back;
		return forward - back;
	}

	inline bool Shift(const float* left, const float* angular,
		float command, float dt, float* result)
	{
		if (!std::isfinite(command) || !std::isfinite(dt) || dt <= 0
			|| std::fabs(command) < 0.01f) return false;
		float lengthSq = 0;
		for (int i = 0; i < 3; ++i) {
			if (!std::isfinite(left[i]) || !std::isfinite(angular[i])) return false;
			lengthSq += left[i] * left[i];
		}
		if (!std::isfinite(lengthSq) || lengthSq < 0.5f || lengthSq > 1.5f) return false;
		float inverseLength = 1.0f / std::sqrt(lengthSq);
		float rate = 0;
		for (int i = 0; i < 3; ++i) rate += angular[i] * left[i] * inverseLength;
		if (dt > 0.05f) dt = 0.05f;
		command = command < -1 ? -1 : command > 1 ? 1 : command;
		float delta = command * kPitchAcceleration * dt;
		//limit only the rider's added rotation; opposing input can brake an existing tumble
		float room = command > 0 ? kPitchRateLimit - rate : -kPitchRateLimit - rate;
		if (command > 0) {
			if (room <= 0) return false;
			if (delta > room) delta = room;
		}
		else {
			if (room >= 0) return false;
			if (delta < room) delta = room;
		}
		for (int i = 0; i < 3; ++i)
			result[i] = angular[i] + left[i] * inverseLength * delta;
		return true;
	}
}

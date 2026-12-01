#pragma once

#include <cmath>

namespace SirenPolicy
{
	enum Lamp { kDark = -1, kLeft = 0, kRight = 1 };
	constexpr float kStepRate = 12.0f;
	constexpr unsigned kSteps = 12;
	constexpr float kCycle = kSteps / kStepRate;
	constexpr float kLightLift = 14.0f;
	constexpr float kLightRadius = 360.0f;
	constexpr float kLightFade = 2.0f;
	constexpr float kMembershipInterval = 0.1f;
	constexpr unsigned kReleaseMs = 250;

	//each beacon double-flashes, then hands over to the other, one second a cycle
	inline Lamp LampAt(float clock)
	{
		static constexpr Lamp kPattern[kSteps] = { kLeft, kDark, kLeft, kDark, kDark, kDark,
			kRight, kDark, kRight, kDark, kDark, kDark };
		if (!std::isfinite(clock) || clock < 0) return kDark;
		return kPattern[(unsigned)(clock * kStepRate) % kSteps];
	}

	inline float Advance(float clock, float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		float next = std::fmod(clock + dt, kCycle);
		return std::isfinite(next) && next >= 0 ? next : 0;
	}
}

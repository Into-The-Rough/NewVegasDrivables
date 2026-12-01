#pragma once

#include <cmath>

namespace JumpAssistCore
{
	enum Level : unsigned
	{
		kRealistic,
		kBalanced,
		kFun
	};

	struct Tuning
	{
		float stiffness = 0;
		float damping = 0;
		float maxAccel = 0;
	};

	constexpr float kRampIn = 0.15f;
	constexpr float kFlipRateStart = 1.4f, kFlipRateEnd = 2.4f;
	constexpr float kSteepStart = 1.05f, kSteepEnd = 1.4f;
	constexpr float kRollStart = 0.5f, kRollEnd = 0.8f;

	inline Tuning Resolve(unsigned level)
	{
		if (level == kFun) return { 4.84f, 4.4f, 2.5f };
		if (level == kBalanced) return { 1.96f, 2.8f, 1.2f };
		return {};
	}

	//body up within about 35 degrees of vertical, the suspension takes the landing
	constexpr float kWheelsDownUp = 0.82f;

	//vertical m/s where a wheels-down landing starts to hurt and where it wrecks the car
	inline bool WheelsDownLanding(unsigned level, float& safe, float& wreck)
	{
		if (level == kFun) { safe = 18.0f; wreck = 40.0f; return true; }
		if (level == kBalanced) { safe = 14.0f; wreck = 34.0f; return true; }
		return false;
	}

	inline float Fade(float value, float start, float end)
	{
		if (value <= start) return 1;
		if (value >= end) return 0;
		return (end - value) / (end - start);
	}

	//a deliberate flip, a near-vertical nose or a rolling body is left to physics
	inline float Authority(float pitch, float rate, float rollSine, float flight)
	{
		float ramp = flight >= kRampIn ? 1 : flight / kRampIn;
		return ramp * Fade(std::fabs(rate), kFlipRateStart, kFlipRateEnd)
			* Fade(std::fabs(pitch), kSteepStart, kSteepEnd)
			* Fade(std::fabs(rollSine), kRollStart, kRollEnd);
	}

	//nose-up rate change in rad/s for this step, pitch in radians nose up, rate nose up
	inline float Step(const Tuning& tuning, float pitch, float rate, float rollSine,
		float flight, float dt)
	{
		if (tuning.maxAccel <= 0 || !std::isfinite(pitch) || !std::isfinite(rate)
			|| !std::isfinite(rollSine) || !std::isfinite(dt) || dt <= 0) return 0;
		if (dt > 0.05f) dt = 0.05f;
		float authority = Authority(pitch, rate, rollSine, flight);
		if (authority <= 0) return 0;
		float accel = -tuning.stiffness * pitch - tuning.damping * rate;
		float limit = tuning.maxAccel * authority;
		if (accel > limit) accel = limit;
		else if (accel < -limit) accel = -limit;
		return accel * dt;
	}
}

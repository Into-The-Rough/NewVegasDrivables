#pragma once

#include <cmath>

namespace RockBackCore
{
	constexpr float kMinSteer = 0.2f;
	constexpr float kRollRateLimit = 2.5f;
	constexpr float kMaxSpeed = 2.5f;

	//fraction of the roof-edge gravity torque one steady push supplies, below 1 a roof needs rocking
	constexpr float kArcadeStrength = 0.8f;
	constexpr float kBalancedStrength = 0.6f;

	//gravity torque about a roof edge over roll inertia, in rad/s^2
	inline float TipAcceleration(float mass, float gravity, float halfTrack, float invRollInertia)
	{
		float value = mass * gravity * halfTrack * invRollInertia;
		return std::isfinite(value) && value > 0 ? value : 0;
	}

	//roll rate change about the nose axis, positive turns the roof toward the car's right
	inline float Step(float steer, float rollRate, float acceleration, float dt)
	{
		if (!std::isfinite(steer) || !std::isfinite(rollRate) || !std::isfinite(dt)
			|| dt <= 0 || std::fabs(steer) < kMinSteer || acceleration <= 0) return 0;
		if (dt > 0.05f) dt = 0.05f;
		if (steer > 1) steer = 1; else if (steer < -1) steer = -1;
		float delta = steer * acceleration * dt;
		float room = steer > 0 ? kRollRateLimit - rollRate : -kRollRateLimit - rollRate;
		if (steer > 0) {
			if (room <= 0) return 0;
			if (delta > room) delta = room;
		}
		else {
			if (room >= 0) return 0;
			if (delta < room) delta = room;
		}
		return delta;
	}
}

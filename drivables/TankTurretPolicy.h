#pragma once
#include <algorithm>
#include <cmath>

namespace Drivables::TankTurretPolicy
{
	constexpr float kDeg = 0.0174532925f;

	inline float Wrap(float a)
	{
		while (a > 3.14159265f) a -= 6.2831853f;
		while (a < -3.14159265f) a += 6.2831853f;
		return a;
	}

	inline float Slew(float current, float target, float rate, float dt)
	{
		float d = target - current;
		float step = rate * dt;
		if (d > step) d = step; else if (d < -step) d = -step;
		return current + d;
	}

	inline float Traverse(float current, float target, float maxDegrees, float rate, float dt)
	{
		float limit = std::isfinite(maxDegrees) ? std::clamp(maxDegrees, 0.0f, 180.0f) : 180.0f;
		if (limit >= 180.0f) return Wrap(Slew(0, Wrap(target - current), rate, dt) + current);
		limit *= kDeg;
		//a restricted turret must cross the front, never wrap through the rear fittings
		return Slew(std::clamp(current, -limit, limit), std::clamp(target, -limit, limit), rate, dt);
	}
}

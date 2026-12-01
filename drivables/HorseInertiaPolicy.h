#pragma once
#include <cmath>

namespace HorseInertiaPolicy
{
	inline float Clamp(float value, float limit)
	{
		return value < -limit ? -limit : value > limit ? limit : value;
	}
	struct Spring
	{
		float angle = 0, velocity = 0;
		void Step(float target, float dt)
		{
			//closed-form underdamped spring, 1.7 hz and damping ratio .8
			constexpr float omega = 10.681415f, decayRate = omega * .8f, damped = omega * .6f;
			float displacement = angle - target;
			float c = std::cos(damped * dt), s = std::sin(damped * dt);
			float decay = std::exp(-decayRate * dt);
			angle = target + decay * (displacement * c + (velocity + decayRate * displacement) * s / damped);
			velocity = decay * (velocity * c - (decayRate * velocity + omega * omega * displacement) * s / damped);
			if (std::fabs(angle) > .075f) { angle = Clamp(angle, .075f); velocity = 0; }
		}
	};
	struct State
	{
		Spring pitch, roll;
		float x = 0, y = 0, vx = 0, vy = 0, ax = 0, ay = 0;
		unsigned samples = 0;
		void Step(float px, float py, float heading, float dt)
		{
			if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(heading)
				|| !std::isfinite(dt) || dt <= 0 || dt > .1f) { *this = {}; return; }
			if (!samples) { x = px; y = py; samples = 1; return; }
			float nextX = (px - x) / dt, nextY = (py - y) / dt;
			x = px; y = py;
			//teleports and discontinuous attachment changes must not create a kick
			if (nextX * nextX + nextY * nextY > 1500.0f * 1500.0f) { *this = {}; return; }
			if (samples == 1) { vx = nextX; vy = nextY; samples = 2; return; }
			float gain = 1 - std::exp(-dt / .12f);
			ax += (Clamp((nextX - vx) / dt, 1400) - ax) * gain;
			ay += (Clamp((nextY - vy) / dt, 1400) - ay) * gain;
			vx = nextX; vy = nextY;
			float s = std::sin(heading), c = std::cos(heading);
			//engine heading zero faces +y; pivot +x is right, +y is forward
			float forward = ax * s + ay * c, right = ax * c - ay * s;
			pitch.Step(Clamp(forward / 300, 1) * .065f, dt);
			roll.Step(-Clamp(right / 300, 1) * .055f, dt);
		}
	};
}

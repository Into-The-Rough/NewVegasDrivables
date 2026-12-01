#pragma once
#include <cmath>

namespace HorseHoofEffort
{
	enum Variant : unsigned { kRegular, kFast, kScuff, kVariantCount };
	inline float Unit(float value) { return std::fmax(0.f, std::fmin(1.f, value)); }
	struct Output
	{
		float speed = 0, effort = 0, brake = 0, x = 0, y = 0;
	};
	struct State
	{
		bool valid = false;
		float previous = 0, x = 0, y = 0, speed = 0, slowing = 0, seconds = 0;
		Output Step(float units, float worldX, float worldY, float dt)
		{
			if (!std::isfinite(units) || !std::isfinite(worldX) || !std::isfinite(worldY)
				|| !std::isfinite(dt) || dt <= 0 || dt > .1f) { *this = {}; return {}; }
			float now = std::fabs(units) / 70.f;
			float dx = worldX - x, dy = worldY - y, distance = std::hypot(dx, dy);
			float acceleration = valid ? (previous - now) / dt : 0;
			bool continuous = valid && distance / dt <= 1400 && std::fabs(acceleration) <= 25;
			previous = now; x = worldX; y = worldY; valid = true;
			if (!continuous) { speed = now; slowing = seconds = 0; return { now }; }
			speed += (now - speed) * (1 - std::exp(-dt / .12f));
			slowing += (acceleration - slowing) * (1 - std::exp(-dt / .08f));
			bool moving = now > 1 && distance / dt > 70;
			if (moving && slowing > 1.5f && acceleration > .5f) seconds += dt;
			else seconds = 0;
			float brake = seconds >= .06f && seconds <= .41f ? Unit((slowing - 1.5f) / 3.f) : 0;
			return { now, Unit((speed - 1.3f) / 8.825f), brake,
				moving ? dx / distance : 0, moving ? dy / distance : 0 };
		}
	};
}

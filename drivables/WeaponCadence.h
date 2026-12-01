#pragma once
#include <cmath>

namespace WeaponCadence
{
	inline unsigned Advance(float& remaining, float dt, float interval, bool held)
	{
		if (!held || !std::isfinite(dt) || dt <= 0 || !std::isfinite(interval) || interval < .01f) {
			remaining = 0;
			return 0;
		}
		if (!std::isfinite(remaining)) remaining = 0;
		remaining -= dt < .1f ? dt : .1f;
		unsigned shots = 0;
		while (remaining <= 0 && shots < 5) { remaining += interval; ++shots; }
		if (remaining < 0) remaining = 0;
		return shots;
	}
}

#pragma once

#include <cmath>

namespace SearchlightPolicy
{
	enum Mode { kOff, kAim, kHold };
	constexpr float kRange = 8000;
	constexpr float kMembershipInterval = 0.1f;
	constexpr float kSpread = 0.12f;

	inline Mode Next(Mode mode) { return mode == kOff ? kAim : mode == kAim ? kHold : kOff; }
	inline float Radius(float distance)
	{
		float radius = distance * kSpread;
		return radius < 120 ? 120 : radius > 720 ? 720 : radius;
	}
	inline float Distance(bool hit, float fraction)
	{
		return hit && std::isfinite(fraction) && fraction >= 0 && fraction < 1
			? fraction * kRange : kRange;
	}
}

#pragma once

#include "HighwaymanBonnetProfile.h"
#include <cmath>

namespace Drivables::BonnetDamage
{
	constexpr float kShellReach = 96.0f;

	struct ShotRay
	{
		float origin[3] = {};
		float direction[3] = {};
		float limit = 0;
	};

	inline bool MakeShotRay(const float* origin, const float* contact,
		const float* fallback, ShotRay& ray)
	{
		float length2 = 0;
		for (unsigned a = 0; a < 3; a++) {
			if (!std::isfinite(origin[a]) || !std::isfinite(contact[a])) return false;
			ray.direction[a] = contact[a] - origin[a];
			length2 += ray.direction[a] * ray.direction[a];
		}
		if (!std::isfinite(length2)) return false;
		float backtrack = kShellReach;
		if (length2 > 0.0001f) {
			float length = std::sqrt(length2);
			if (length < backtrack) backtrack = length;
		}
		else {
			length2 = 0;
			for (unsigned a = 0; a < 3; a++) {
				if (!std::isfinite(fallback[a])) return false;
				ray.direction[a] = fallback[a];
				length2 += fallback[a] * fallback[a];
			}
			if (!std::isfinite(length2) || length2 <= 0.0001f) return false;
		}
		float inverse = 1.0f / std::sqrt(length2);
		for (unsigned a = 0; a < 3; a++) {
			ray.direction[a] *= inverse;
			ray.origin[a] = contact[a] - ray.direction[a] * backtrack;
		}
		ray.limit = backtrack + kShellReach;
		return true;
	}

	inline bool PanelInReach(float distance, const ShotRay& ray)
	{
		return std::isfinite(distance) && distance >= 0 && distance <= ray.limit;
	}

	inline bool HighwaymanHit(float x, float y, float z)
	{
		const float value[] = { x, y, z };
		for (unsigned a = 0; a < 3; a++)
			if (!(value[a] >= HighwaymanBonnet::kHitMinimum[a]
				&& value[a] <= HighwaymanBonnet::kHitMaximum[a])) return false;
		return true;
	}
}

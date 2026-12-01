#pragma once

#include "drivables/GeneratedPedestrianBonnets.h"
#include <algorithm>
#include <cmath>

namespace Drivables::PedestrianBonnet
{
	struct Point { float x = 0, y = 0, z = 0; };
	inline const Profile* Find(unsigned profileID)
	{
		for (const auto& p : kProfiles)
			if (p.profileLow == (profileID & 0x00FFFFFF)) return &p;
		return nullptr;
	}
	inline bool FrontContact(const Profile& p, const Point& point)
	{
		return point.x >= p.contactMinX && point.x <= p.contactMaxX
			&& point.y >= p.contactMinY && point.y <= p.contactMaxY
			&& point.z >= 0 && point.z <= p.surfaceZ + 30;
	}
	inline float LiftSpeed(float clearance, float closingSpeed, float risingSpeed, float variation)
	{
		if (!std::isfinite(clearance) || !std::isfinite(closingSpeed)
			|| !std::isfinite(risingSpeed) || !std::isfinite(variation)
			|| clearance <= 0 || closingSpeed <= 70) return 0;
		//only supplement the upward momentum missing at impact; never choose a landing point
		float budget = (std::min)(220.0f, closingSpeed * 0.25f);
		float wanted = (std::min)(budget, clearance * 6.0f) * (0.9f + 0.2f * std::clamp(variation, 0.0f, 1.0f));
		return std::clamp(wanted - risingSpeed, 0.0f, budget);
	}
}

#pragma once

#include "RearLightProfiles.h"
#include "../dynamics/BumperContact.h"
#include <cmath>

namespace Drivables::RearLightDamage
{
	constexpr float kCrashSpeed = 7;
	constexpr float kContactPadding = 16;
	inline unsigned CrashMask(const RearLightProfiles::Profile* p, const float* point, const float* outward,
		float speed, const BumperContact::Overlap* overlap = nullptr)
	{
		if (!p || !point || !outward || !std::isfinite(speed) || speed < kCrashSpeed) return 0;
		for (unsigned a = 0; a < 3; ++a)
			if (!std::isfinite(point[a]) || !std::isfinite(outward[a])) return 0;
		float length = outward[0]*outward[0]+outward[1]*outward[1]+outward[2]*outward[2];
		if (length < .81f || length > 1.21f || outward[0] > -.55f || std::fabs(outward[2]) > .65f) return 0;
		unsigned mask = 0;
		for (unsigned side = 0; side < p->count; ++side) {
			const auto& part = p->parts[side];
			if (point[0] < part.minimum[0]-24 || point[0] > part.maximum[0]+24) continue;
			bool hit = true;
			for (unsigned a = 0; a < 3; ++a) {
				float low = point[a], high = low, padding = kContactPadding;
				if (overlap && overlap->valid) {
					low = overlap->minimum[a]; high = overlap->maximum[a]; padding = 8;
				}
				if (!std::isfinite(low) || !std::isfinite(high) || low > high
					|| high < part.minimum[a]-padding || low > part.maximum[a]+padding) hit = false;
			}
			if (hit) mask |= 1u << side;
		}
		return mask;
	}

	inline unsigned CrashMask(unsigned profile, const float* point, const float* outward,
		float speed, const BumperContact::Overlap* overlap = nullptr)
	{
		return CrashMask(RearLightProfiles::Find(profile), point, outward, speed, overlap);
	}
}

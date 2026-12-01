#pragma once

#include <cmath>
#include "GeneratedDoorProfiles.h"
#include "../dynamics/BumperContact.h"

class TESObjectREFR;

namespace Drivables::DoorCrash
{
	constexpr unsigned kHighwayman = 0x000B03;
	constexpr unsigned kProps[] = {0x000B43, 0x000B44};
	inline const char* PropMarker(unsigned low)
	{
		return low == kProps[0] ? "highwayman_DoorFL_prop"
			: low == kProps[1] ? "highwayman_DoorFR_prop" : nullptr;
	}

	inline int Side(const GeneratedDoorProfiles::Profile* profile, const float* local, const float* outward,
		const BumperContact::Overlap* overlap = nullptr)
	{
		if (!profile || !local || !outward) return -1;
		float lengthSq = 0;
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite(local[i]) || !std::isfinite(outward[i])) return -1;
			lengthSq += outward[i]*outward[i];
		}
		if (lengthSq < .81f || lengthSq > 1.21f || std::fabs(outward[2]) > .5f
			|| std::fabs(outward[1]) < .7f) return -1;
		unsigned side = outward[1] < 0 ? 1 : 0;
		if (!(profile->presentMask & (1u << side))) return -1;
		const auto& region = profile->side[side];
		//a side-shell contact must be alongside the door, not a nose/tail corner
		if (local[0] < region.minimum[0] - 8 || local[0] > region.maximum[0] + 8
			|| local[1] < region.minimum[1] - 24 || local[1] > region.maximum[1] + 24
			|| local[2] < region.minimum[2] - 8) return -1;
		if (!overlap || !overlap->valid)
			return local[2] <= region.maximum[2] + 8 ? int(side) : -1;
		//convex contacts can land on the roofline; the other hull must span the door
		for (unsigned i = 0; i < 3; ++i)
			if (!std::isfinite(overlap->minimum[i]) || !std::isfinite(overlap->maximum[i])
				|| overlap->minimum[i] > overlap->maximum[i]
				|| overlap->maximum[i] < region.minimum[i] - 8
				|| overlap->minimum[i] > region.maximum[i] + 8) return -1;
		return std::isfinite(overlap->height[1]) && local[2] <= overlap->height[1] + 8
			? int(side) : -1;
	}

	inline int Side(unsigned profile, const float* local, const float* outward,
		const BumperContact::Overlap* overlap = nullptr)
	{
		return Side(profile == kHighwayman ? GeneratedDoorProfiles::Find(profile) : nullptr, local, outward, overlap);
	}

	void Apply(const BumperContact::Binding& vehicle, unsigned side, float damage);
}

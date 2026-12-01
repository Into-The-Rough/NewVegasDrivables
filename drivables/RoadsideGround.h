#pragma once
#include "RideNavigationAccess.h"
#include <cmath>

//ground beside a road that no road vouches for: rolling ground near the road's level, rising or falling between readings no
//faster than a wheel rolls, and dry. a journey's course past the edge and a patrol road's shut stretch read it alike
namespace Drivables::RoadsideGround {
	constexpr float kStep = 70; //between readings
	constexpr float kRise = 120; //of the road's level the ground keeps within
	constexpr float kGrade = .62f; //rise or fall per unit run between readings
	constexpr float kRollingNormal = .85f; //steepest a wheel rolls up rather than meets as a face, about 32 degrees

	//the floor under a point, its height and the up part of its normal
	inline bool Floor(const NiVector3& point, UInt32 filter, TESObjectREFR* vehicle, const GroundProbePolicy* policy, float& height, float& up)
	{
		NiVector3 normal;
		const bool found = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(), {point, filter, vehicle, nullptr, policy},
			{&height, nullptr, nullptr, nullptr, nullptr, &normal});
		up = found ? normal.z : 0.0f;
		return found;
	}

	//a floor read there is ground to ride: found, near the level, rolling, and within the grade of the last reading run back
	inline bool Rideable(bool found, float height, float up, float level, float last, float run)
	{
		return found && std::isfinite(height) && std::fabs(height - level) < kRise && up >= kRollingNormal && std::fabs(height - last) <= run * kGrade;
	}

	//water stands over the floor there
	inline bool Wet(const NiVector3& point, TESObjectCELL* cell, float height)
	{
		float water = 0;
		return SceneQueries::ProbeWaterHeight(point, cell, water) && water >= height;
	}
}

#pragma once
#include <cmath>

namespace Drivables::MountStandPolicy {
	//the boarding clips stand the pelvis 37 to the side of the seat, 5.6 behind it and 46 below, the feet another 60 down
	constexpr float kAuthoredSide = 37.0f;
	constexpr float kAuthoredBack = 5.6f;
	constexpr float kAuthoredDown = 106.0f;
	constexpr float kAuthoredLegs = 60.0f;
	constexpr float kAuthoredPelvisDrop = kAuthoredDown - kAuthoredLegs;

	//clip space under nonaccum, x forward, y left, z up
	struct Travel {
		float x = 0, y = 0, z = 0;
	};

	//how much of the authored stand a travel has covered
	inline float Share(float travel, float authored)
	{
		return std::fmin(1.f, std::fmax(0.f, travel / authored));
	}

	//added to the pelvis so the standing pose lands at the profile's stand: a wider flank and a lower seat come in as
	//the pelvis leaves the seat and are whole once it is out past the horse's own stand, a rise over the back is untouched
	inline Travel Extra(const Travel& pelvis, float side, float down)
	{
		float out = Share(std::fabs(pelvis.y), kAuthoredSide) * (side - kAuthoredSide);
		float lift = Share(-pelvis.z, kAuthoredPelvisDrop) * (kAuthoredDown - down);
		return {0.f, pelvis.y < 0 ? -out : out, lift};
	}
}

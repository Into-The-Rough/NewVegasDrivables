#pragma once

#include <cmath>

namespace SupportSuspension {
	inline float CompressionRate(const float velocity[3], const float angular[3],
		const float offset[3], const float normal[3], float alignment, float velocityScale)
	{
		if (!(alignment >= 0.5f) || !(velocityScale > 0)) return 0;
		//sphere motion's projected-velocity primitive reverses the angular term (0xd1e5a0).
		float x = velocity[0] + angular[1] * offset[2] - angular[2] * offset[1];
		float y = velocity[1] + angular[2] * offset[0] - angular[0] * offset[2];
		float z = velocity[2] + angular[0] * offset[1] - angular[1] * offset[0];
		//differentiate the ray/plane constraint; axial rate and normal force are conjugate.
		float rate = -(x * normal[0] + y * normal[1] + z * normal[2]) / (alignment * velocityScale);
		return std::isfinite(rate) ? rate : 0;
	}
}

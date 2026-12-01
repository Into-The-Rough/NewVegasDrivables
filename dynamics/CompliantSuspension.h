#pragma once

#include "CompliantTravelStop.h"

namespace CompliantSuspension {
	inline bool ValidDroop(float physical, float visual)
	{
		return std::isfinite(physical) && std::isfinite(visual) && physical >= 0
			&& std::fabs(physical - visual) < .001f;
	}

	inline bool Reaches(float compression, float droop)
	{
		return std::isfinite(compression) && std::isfinite(droop) && droop >= 0
			&& compression >= -droop;
	}

	inline bool ValidTravel(float travel, float compression, float visual, float bump)
	{
		return std::isfinite(travel) && std::isfinite(compression) && std::isfinite(visual)
			&& std::isfinite(bump) && compression > 0 && compression <= travel
			&& std::fabs(compression - visual) < .001f && bump >= 0 && bump < compression;
	}

	inline CompliantTravelStop::Row Prepare(float compression, float mass, float omega,
		float dampingRatio, float gravity, float alignment, float support, float dt)
	{
		if (!std::isfinite(compression) || !std::isfinite(mass) || mass <= 0
			|| !std::isfinite(omega) || omega <= 0 || !std::isfinite(dampingRatio) || dampingRatio <= 0
			|| !std::isfinite(gravity) || gravity <= 0 || !std::isfinite(alignment) || alignment < .5f
			|| !std::isfinite(support) || support <= 0 || support > 1) return {};
		//normal coefficients preserve axial virtual work.
		float scale = support / (alignment * alignment);
		float stiffness = mass * omega * omega * scale;
		float damping = 2 * dampingRatio * mass * omega * scale;
		float gap = -(compression + gravity / (omega * omega)) * alignment;
		return CompliantTravelStop::Spring(gap, stiffness, damping, dt);
	}

	inline CompliantTravelStop::Row Buffer(float normalGap, float normalStroke, float mass,
		float gravity, float alignment, float dt)
	{
		if (!std::isfinite(alignment) || alignment < .5f) return {};
		auto axial = CompliantTravelStop::PrepareBuffer(normalGap / alignment, normalStroke / alignment, mass, gravity, dt);
		if (!axial.valid) return {};
		return CompliantTravelStop::Spring(normalGap, axial.stiffness / (alignment * alignment),
			axial.damping / (alignment * alignment), dt);
	}
}

#pragma once

#include <cmath>

namespace CompliantTravelStop {
	//initial tyre calibration, not measured material properties.
	constexpr float kStaticDeflectionShare = 0.05f;
	constexpr float kDampingRatio = 0.7f;

	struct Row {
		float allowed = 0;
		float softness = 0;
		float stiffness = 0;
		float damping = 0;
		bool valid = false;
	};

	inline Row Spring(float gap, float stiffness, float damping, float dt)
	{
		Row row;
		if (!std::isfinite(gap) || !std::isfinite(stiffness) || stiffness <= 0
			|| !std::isfinite(damping) || damping <= 0 || !std::isfinite(dt) || dt <= 0) return row;
		row.stiffness = stiffness;
		row.damping = damping;
		float response = row.damping + dt * row.stiffness;
		row.softness = 1 / (dt * response);
		//positive clearance stays force-free unless this step would consume it.
		row.allowed = gap > 0 ? gap / dt : gap * row.stiffness / response;
		row.valid = std::isfinite(row.allowed) && std::isfinite(row.softness)
			&& row.softness > 0 && std::isfinite(row.stiffness) && std::isfinite(row.damping);
		return row;
	}

	inline Row Prepare(float gap, float radius, float cornerMass, float gravity, float dt)
	{
		if (!std::isfinite(radius) || radius <= 0 || !std::isfinite(cornerMass) || cornerMass <= 0
			|| !std::isfinite(gravity) || gravity <= 0) return {};
		float stiffness = cornerMass * gravity / (radius * kStaticDeflectionShare);
		return Spring(gap, stiffness, 2 * kDampingRatio * std::sqrt(cornerMass * stiffness), dt);
	}

	inline Row PrepareBuffer(float gap, float stroke, float cornerMass, float gravity, float dt)
	{
		if (!std::isfinite(stroke) || stroke <= 0 || !std::isfinite(cornerMass) || cornerMass <= 0
			|| !std::isfinite(gravity) || gravity <= 0) return {};
		//four axle weights at the authored compression limit, critical damping on that axle mass.
		constexpr float kBufferLoadG = 4;
		float stiffness = kBufferLoadG * cornerMass * gravity / stroke;
		return Spring(gap, stiffness, 2 * std::sqrt(cornerMass * stiffness), dt);
	}

	inline float Step(float approach, float inverseMass, const Row& row, float& accumulated)
	{
		if (!row.valid || !std::isfinite(approach) || !std::isfinite(inverseMass)
			|| inverseMass <= 0 || !std::isfinite(accumulated)) return 0;
		//backward-euler spring/damper, accumulated so extra solver passes do not harden the tyre.
		float next = accumulated + (approach - row.allowed - row.softness * accumulated) / (inverseMass + row.softness);
		if (next < 0) next = 0;
		float delta = next - accumulated;
		accumulated = next;
		return delta;
	}
}

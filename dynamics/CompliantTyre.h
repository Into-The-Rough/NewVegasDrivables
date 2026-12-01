#pragma once

#include "CompliantTravelStop.h"

namespace CompliantTyre {
	struct Row {
		float stiffness = 0;
		float damping = 0;
		float rest = 0;
		float softness = 0;
		float previousSpeed = 0;
	};

	inline Row Prepare(float radius, float weight, float mass, float dt)
	{
		if (!(radius > 0) || !(weight > 0) || !(mass > 0) || !(dt > 0)) return {};
		float rest = radius * CompliantTravelStop::kStaticDeflectionShare;
		float stiffness = weight / rest;
		float damping = 2 * CompliantTravelStop::kDampingRatio * std::sqrt(mass * stiffness);
		return {stiffness, damping, rest, 1 / (dt * (dt * stiffness + damping)), 0};
	}

	inline float Deflection(const Row& tyre, float impulse, float previous, float dt)
	{
		return (impulse + tyre.damping * previous) / (dt * tyre.stiffness + tyre.damping);
	}

	inline float Equilibrium(float compression, float bump, float weight, float spring,
		float buffer, const Row& tyre)
	{
		float total = compression + tyre.rest;
		float deflection = (weight + spring * total) / (tyre.stiffness + spring);
		if (total - deflection > bump)
			deflection = (weight + spring * total + buffer * (total - bump)) / (tyre.stiffness + spring + buffer);
		return std::fmax(0.f, deflection);
	}

	inline float Step(float approach, float inverseMass, const CompliantTravelStop::Row& row,
		const Row& tyre, float other, float& accumulated)
	{
		if (!(tyre.stiffness > 0)) return CompliantTravelStop::Step(approach, inverseMass, row, accumulated);
		if (!row.valid || !std::isfinite(approach) || !(inverseMass > 0)) return 0;
		//both suspension rows compress the same tyre; eliminate its massless hub from the constraint.
		float next = accumulated + (approach - row.allowed + tyre.previousSpeed - row.softness * accumulated - tyre.softness * (accumulated + other)) / (inverseMass + row.softness + tyre.softness);
		next = std::fmax(0.f, next);
		float delta = next - accumulated;
		accumulated = next;
		return delta;
	}
}

#pragma once
#include "FlightPlanner.h"

namespace HoverBikeObstacleFx
{
	struct Signal
	{
		bool allowed = false;
		float lift = 0;
	};

	inline Signal Read(const FlightPlanner::State& flight, bool authority, bool commandValid)
	{
		Signal out;
		if (!authority || !commandValid || !flight.admitted || !flight.snap.powered
			|| flight.safetyBlocked || flight.safetyUnproven || flight.safetyOverlap
			|| (flight.mode != FlightPlanner::kCruise && flight.mode != FlightPlanner::kClimbing)) return out;
		out.allowed = true;
		const auto& plan = flight.plan;
		if (plan.valid && (!FlightPlanner::Finite(plan.expiry) || plan.expiry <= 0
			|| !FlightPlanner::SameTokens(plan.tokens, flight.tokens))) return {};
		if (flight.mode != FlightPlanner::kClimbing || !plan.valid || plan.expiry <= 0
			|| !FlightPlanner::SameTokens(plan.tokens, flight.tokens)
			|| !FlightPlanner::Finite(plan.rise) || !FlightPlanner::Finite(plan.expiry)
			|| !FlightPlanner::Finite(plan.anchorZ) || !FlightPlanner::Finite(flight.snap.position.z)
			|| plan.rise <= 0) return out;
		float remaining = plan.anchorZ + plan.rise - flight.snap.position.z;
		if (!FlightPlanner::Finite(remaining) || remaining <= 4) return out;
		out.lift = HoverDynamics::Clamp(plan.rise / 96, .35f, 1)
			* HoverDynamics::Clamp(remaining / 64, 0, 1);
		return out;
	}
}

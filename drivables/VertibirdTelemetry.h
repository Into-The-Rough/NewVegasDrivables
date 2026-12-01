#pragma once
#include "VertibirdHUDPolicy.h"
#include "../dynamics/FlightPlanner.h"

namespace VertibirdTelemetry
{
	inline VertibirdHUD::Telemetry Read(const FlightPlanner::State& flight,std::uint32_t hullID,
		bool authority,bool commandValid)
	{
		VertibirdHUD::Telemetry t;
		const auto& snap=flight.snap;
		t.valid=authority&&commandValid&&flight.admitted&&snap.hasBody&&snap.proxyRefID==hullID;
		t.vx=snap.velocity.x;t.vy=snap.velocity.y;t.climb=snap.velocity.z;t.heading=snap.yaw;
		if(flight.supportEverSeen&&flight.supportAge<1&&std::isfinite(flight.supportGap))
			t.height=(std::max)(0.0f,FlightPlanner::GameToMetres(flight.supportGap));
		return t;
	}
}

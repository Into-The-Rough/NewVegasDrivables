#pragma once

#include "../dynamics/FlightPlanner.h"

//shadow run of the rigid flight shell. runs the planner and the havok
//query wrapper for live hoverbike sessions every frame, logs outcome, timing and
//agreement with observed motion, applies nothing. the glide stack stays
//authoritative

namespace FlightShadow
{
	void UpdateAll(float dt);
	void Reset();
}

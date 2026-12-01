#pragma once

#include "Config.h"
#include "HorseExperiencePolicy.h"
#include "RoadWetness.h"

namespace Drivables
{
	//deceleration in m/s2 an ai rider plans its stops against, a horse sheds pace at
	//its natural deceleration for the slowest horse stat
	inline float PlanningBraking(const Config& c)
	{
		if (c.livingMount) {
			float decel = c.mountAccel * HorseExperiencePolicy::Speed({}) / 70.0f;
			return decel > 0.1f ? decel : 0.1f;
		}
		return (c.bicycle && !c.motorcycle ? 3.0f : 5.0f) * RoadWetness::PlanningGrip();
	}
}

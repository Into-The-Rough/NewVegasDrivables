#pragma once
#include "RaceCore.h"

namespace RaceContactPolicy
{
	using namespace RaceCore;
	using RaceCore::Clamp;
	inline Personality Competitor(Personality rolled)
	{
		return {.9f+.1f*Clamp(rolled.aggression,0,1), .9f+.1f*Clamp(rolled.bravery,0,1),
			.9f+.1f*Clamp(rolled.skill,0,1), .85f+.15f*Clamp(rolled.composure,0,1)};
	}
	inline bool Contest(const Car& car, const Car& other)
	{
		if (!car.present || !other.present || !car.racing || !other.racing || !other.id || car.id==other.id
			|| !car.allowContact || !other.allowContact || car.cycle || other.cycle || car.mount || other.mount
			|| car.speed<-.15f || other.speed<-.15f || std::fabs(car.p.z-other.p.z)>120) return false;
		Point forward{std::sin(car.heading),std::cos(car.heading),0}, side{forward.y,-forward.x,0};
		Point delta=other.p-car.p;
		return std::cos(Angle(car.heading-other.heading))>.85f && Dot(delta,forward)>0
			&& Dot(delta,forward)<car.halfLength+other.halfLength+700
			&& std::fabs(Dot(delta,side))<car.halfWidth+other.halfWidth+60;
	}
	inline unsigned Target(const Car& car, const Car* traffic, unsigned count)
	{
		unsigned target=0; float nearest=1e30f;
		for (unsigned i=0;traffic && i<(std::min)(count,kTraffic);++i) {
			if (!Contest(car,traffic[i])) continue;
			float distance=Distance(car.p,traffic[i].p);
			if (distance<nearest) { nearest=distance; target=traffic[i].id; }
		}
		return target;
	}
	inline float ClosingSpeed(float aggression) { return 2+2*Clamp(aggression,0,1); }
}

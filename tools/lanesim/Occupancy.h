#pragma once
#include "Fleet.h"
#include "World.h"
#include <vector>

//who occupies which road's stretch as the core counts it: a body on its own road and on every road linked there, stuck or
//not, but never an uncontrolled ride parked kParkedFor or more
namespace Sim {
	constexpr float kParkedFor = 5.0f;

	struct Occupant {
		uint32_t id = 0, road = 0;
		uint8_t direction = 0;
		float lo = 0, hi = 0;
	};

	inline void Occupants(const World& world, const Car& c, std::vector<Occupant>& out)
	{
		if (!c.ride.controlled && c.parkedFor >= kParkedFor) return;
		auto add = [&](uint32_t road, uint8_t d, float along) {
			Occupant o;
			o.id = c.id;
			o.road = road;
			o.direction = d;
			o.lo = d ? along - c.cls->front : along - c.cls->rear;
			o.hi = d ? along + c.cls->rear : along + c.cls->front;
			out.push_back(o);
		};
		add(c.road, c.direction, c.ride.along);
		for (const Lanes::Link& link : world.links) {
			float along, across;
			uint32_t road;
			if (link.secondary == c.road) {
				if (!Lanes::ToPrimary(link, c.ride.along, c.ride.across, along, across)) continue;
				road = link.primary;
			} else if (link.primary == c.road) {
				if (!Lanes::ToSecondary(link, c.ride.along, c.ride.across, along, across)) continue;
				road = link.secondary;
			} else continue;
			bool twice = false;
			for (const Occupant& o : out) twice = twice || (o.id == c.id && o.road == road);
			if (!twice) add(road, link.reversed ? uint8_t(1 - c.direction) : c.direction, along);
		}
	}
}

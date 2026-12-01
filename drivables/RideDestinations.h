#pragma once
#include <cstdint>
#include "drivables/SpawnPoints.h"

//where a passive population rides: one place from its rDestinations drawn at spawn, reached at the edge of the
//town anchor around it so the rider parks outside town limits. pure over data the callers read from the engine

namespace Drivables {
	namespace RideDestinations {
		constexpr uint32_t kMaxPlaces = 32;
		//the rider parks this far outside its destination's town anchor
		constexpr float kArrivalMargin = 600.0f;
		//arrival radius round a destination no town anchor holds
		constexpr float kUnanchoredArrival = 1500.0f;

		struct Place {
			uint32_t refID;
			float x, y, z;
		};

		struct Destination {
			uint32_t refID = 0;
			float x = 0, y = 0, z = 0;
			float radius = 0; //arrival radius round x, y
		};

		//the widest town anchor holding the place, its centre and radius plus the margin, else the place itself
		//with the unanchored radius
		Destination Resolve(const Place& place, const SpawnPoints::Anchor* anchors, uint32_t anchorCount);

		//a bound destination whose arrival radius holds the point
		bool Arrived(const Destination& destination, float x, float y);

		//one place drawn with a roll in [0, 1) from those whose arrival radius does not already hold the spawn
		//point, false when none is left
		bool Pick(const Place* places, uint32_t count, const SpawnPoints::Anchor* anchors, uint32_t anchorCount, float x,
			float y, double roll, Destination* out);
	}
}

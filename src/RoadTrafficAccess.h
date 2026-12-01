#pragma once
#include <cstdint>

namespace Drivables {
	struct Config;
}

namespace Drivables::RoadTrafficAccess {
	struct Pose {
		float x = 0, y = 0, z = 0, heading = 0;
	};

	struct Snapshot {
		Pose pose;
		uint32_t leader = 0, base = 0;
		uintptr_t reference = 0, root = 0, body = 0, shape = 0;
		float speed = 0, cruise = 0, braking = 5;
		//world velocity, m/s
		float vx = 0, vy = 0;
		float halfWidth = 35, front = 50, rear = 50;
		//the tightest circle it steers round at a crawl, units, and the sideways m/s² its steering is held to
		float turnRadius = 0, lateralAccel = 0;
		bool valid = false, eligible = false, horse = false, occupied = false;
		//a trailer swings behind it, rear reaches the trailer's end
		bool towing = false;
	};

	//its body across the road, a towed trailer's included
	float HalfWidth(uint32_t vehicle, const Config& profile);
	Snapshot Read(uint32_t vehicle);
}

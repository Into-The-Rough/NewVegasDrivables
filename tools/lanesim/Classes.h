#pragma once
#include <algorithm>
#include <cstring>

namespace Sim {
	struct VehicleClass {
		const char* name;
		float halfWidth, front, rear, wheelbase;
		float accel, brake, cruise;
		float climb; //steepest grade, rise over run, the engine holds on top of accel
		bool livingMount;
		//the profiles' full lock in degrees and the lateral g the engine winds the lock in to hold
		float steerMax, lateralG;
	};

	//half widths as drivables/PatrolRoads.cpp kClassWidths, the widest body of each class the road bake judges by
	constexpr VehicleClass kClasses[] = {
		{"car", 87.4f, 160, 160, 270, 2.5f, 6.0f, 12, .6f, false, 24, .58f},
		{"truck", 122.6f, 230, 230, 380, 1.5f, 4.5f, 10, .45f, false, 18, .32f},
		{"motorcycle", 37.3f, 90, 90, 150, 3.5f, 7.0f, 13, .6f, false, 42, .75f},
		{"horse", 62.5f, 120, 120, 200, 2.0f, 5.0f, 7, .7f, true, 30, .5f},
	};

	constexpr float kDefaultTrafficHalfWidth = 122.6f;

	inline const VehicleClass* ClassNamed(const char* name)
	{
		for (const VehicleClass& c : kClasses)
			if (!std::strcmp(c.name, name)) return &c;
		return nullptr;
	}
}

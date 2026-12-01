#pragma once

#include <cmath>

//where a driver joining a ride stands before he boards, engine free. fnv heading
//convention forward=(sin h, cos h), game units
namespace RideBoardingPolicy
{
	//the race's stand beside a mount whose saddle cannot be read yet
	constexpr float kStandAside = 90.0f;
	//a scene root this far from its reference has not caught up with a move
	constexpr float kSceneLag = 50.0f;

	struct Spot
	{
		float x = 0, y = 0, z = 0, yaw = 0;
		bool valid = false;
		bool groundUnknown = false;	//z is the ride's own height, the ground under the spot decides
	};

	inline float WrapPi(float a)
	{
		while (a > 3.14159265f) a -= 6.28318531f;
		while (a < -3.14159265f) a += 6.28318531f;
		return a;
	}

	//on the left flank, facing it
	inline Spot Beside(float x, float y, float z, float heading)
	{
		Spot s;
		s.x = x - std::cos(heading) * kStandAside;
		s.y = y + std::sin(heading) * kStandAside;
		s.z = z;
		s.yaw = WrapPi(heading + 1.57079633f);
		s.groundUnknown = true;
		s.valid = std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.z) && std::isfinite(s.yaw);
		return s;
	}

	inline bool SceneCurrent(float rootX, float rootY, float rootZ, float x, float y, float z)
	{
		float dx = rootX - x, dy = rootY - y, dz = rootZ - z;
		return dx * dx + dy * dy + dz * dz < kSceneLag * kSceneLag;
	}

	//a living mount is boarded from its mount point, read off the saddle once the scene
	//has caught up and beside the flank before that. any other ride is boarded from
	//wherever the driver already is, an invalid spot
	inline Spot Choose(bool livingMount, const Spot& mountPoint, bool sceneCurrent,
		float x, float y, float z, float heading)
	{
		if (!livingMount) return Spot();
		if (mountPoint.valid && sceneCurrent) return mountPoint;
		return Beside(x, y, z, heading);
	}
}

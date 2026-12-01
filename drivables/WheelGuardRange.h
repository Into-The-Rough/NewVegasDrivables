#pragma once

//the wheel guard is drawn detail. past its range the corrections it makes are under a pixel on
//screen, so a car there keeps its suspension pose and asks no rays for it
namespace Drivables::WheelGuardRange {
	constexpr float kRange = 4096.0f;

	inline bool Within(const float* vehicle, const float* viewer)
	{
		if (!vehicle || !viewer) return true;
		float dx = vehicle[0] - viewer[0], dy = vehicle[1] - viewer[1], dz = vehicle[2] - viewer[2];
		//a position that is not a number is no reason to drop the guard
		return !(dx * dx + dy * dy + dz * dz > kRange * kRange);
	}
}

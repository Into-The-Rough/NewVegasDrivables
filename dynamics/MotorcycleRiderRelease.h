#pragma once

#include <cmath>

namespace MotorcycleRiderRelease {
	inline bool SlowSideFall(float& time, bool eligible, bool supported, bool nearGround,
		bool clearAir, float worldUp, float leftUp, float speed, float dt)
	{
		constexpr float kMaxSpeed = 1.5f;
		constexpr float kFallTime = 0.5f;
		//a steep support plane must not hide a sideways collapse against gravity
		if (!eligible || !supported || !nearGround || clearAir
			|| !std::isfinite(worldUp) || worldUp < -1 || worldUp >= 0.5f
			|| !std::isfinite(leftUp) || std::fabs(leftUp) <= 0.75f || std::fabs(leftUp) > 1
			|| !std::isfinite(speed) || speed < 0 || speed > kMaxSpeed
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.1f) {
			time = 0;
			return false;
		}
		time += dt;
		if (time < kFallTime) return false;
		time = kFallTime;
		return true;
	}

	inline bool GroundedFall(bool roadMotorcycle, bool supported, bool nearGround,
		bool clearAir, float supportUp, float dt)
	{
		//an overturned bike near the road can lose tyre contact during the tumble
		return roadMotorcycle && (supported || supportUp < 0) && nearGround && !clearAir
			&& std::isfinite(supportUp) && supportUp >= -1.0f && supportUp < 0.5f
			&& std::isfinite(dt) && dt > 0 && dt <= 0.1f;
	}
}

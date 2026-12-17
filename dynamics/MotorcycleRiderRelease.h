#pragma once

#include <cmath>

namespace MotorcycleRiderRelease {
	struct Landing {
		bool air = false;
		bool touched = false;
		float stunt = 0;
		float remaining = 0;
	};

	constexpr float kRecovery = 0.24f;

	inline void Advance(Landing& state, bool eligible, bool stunt, bool flight, bool separated, float dt)
	{
		if (!eligible || !std::isfinite(dt) || dt <= 0 || dt > 0.1f) {
			state = {};
			return;
		}
		//carry the rider's intent through takeoff and the whole jump
		if (stunt) state.stunt = 0.15f;
		else if (!flight) state.stunt = state.stunt > dt ? state.stunt - dt : 0;
		state.remaining = state.remaining > dt ? state.remaining - dt : 0;
		if (state.stunt > 0) state.remaining = 0;
		else if (state.air && !separated && !state.touched) {
			state.remaining = kRecovery;
			state.touched = true;
		}
		if (!flight) state.touched = false;
		state.air = state.stunt == 0 && flight && separated;
	}

	inline bool Recovering(const Landing& state, float supportUp, float worldUp, float angularSpeed)
	{
		return state.remaining > kRecovery - 0.10f && supportUp >= 0.35f && worldUp >= 0.35f
			&& angularSpeed <= 8;
	}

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

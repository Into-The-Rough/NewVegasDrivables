#pragma once

#include <algorithm>
#include <cmath>

namespace MissileCameraPolicy
{
	enum Phase { kOff, kFollow, kImpact, kReturn };
	constexpr float kEnterTime = 0.12f;
	constexpr float kImpactTime = 0.16f;
	constexpr float kReturnTime = 0.30f;
	constexpr float kFollowLimit = 8.0f;		//real seconds on a shot that never lands
	constexpr float kTimeMultiplier = 0.1f;

	struct State
	{
		Phase phase = kOff;
		float time = 0, flightTime = 0, weight = 0, returnWeight = 0;
	};

	inline bool Select(const State& state, float chance, float roll)
	{
		return state.phase == kOff && std::isfinite(chance) && chance > 0
			&& std::isfinite(roll) && roll >= 0 && roll < 1 && roll < chance;
	}

	inline float Smooth(float value)
	{
		value = std::clamp(value, 0.0f, 1.0f);
		return value * value * (3 - 2 * value);
	}

	inline void Return(State& state)
	{
		if (state.phase == kOff || state.weight <= 0) {
			state = {};
			return;
		}
		if (state.phase == kReturn) return;
		state.phase = kReturn;
		state.time = 0;
		state.returnWeight = state.weight;
	}

	inline void Start(State& state)
	{
		state = {};
		state.phase = kFollow;
	}

	inline void Step(State& state, float dt, bool live, bool impacted)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.2f) {
			state = {};
			return;
		}
		state.time += dt;
		if (state.phase == kFollow) {
			state.flightTime += dt;
			if (live && state.flightTime < kFollowLimit) {
				state.weight = Smooth(state.time / kEnterTime);
				return;
			}
			if (impacted && state.weight > 0) {
				state.phase = kImpact;
				state.time = 0;
			}
			else Return(state);
		}
		else if (state.phase == kImpact && state.time >= kImpactTime) Return(state);
		else if (state.phase == kReturn) {
			state.weight = state.returnWeight * (1 - Smooth(state.time / kReturnTime));
			if (state.time >= kReturnTime) state = {};
		}
	}
}

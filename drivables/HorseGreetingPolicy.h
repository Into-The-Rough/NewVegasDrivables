#pragma once

#include <cmath>

namespace HorseGreetingPolicy
{
	constexpr float kReturnDistance = 320;
	constexpr float kAwayDistance = 1200;
	constexpr float kAwaySeconds = 30;
	constexpr float kCooldown = 180;
	constexpr float kMinimumBond = 0.25f;

	struct State
	{
		float away = 0;
		float cooldown = 0;
		bool met = false;
		bool returning = false;
	};

	inline bool Step(State& state, float dt, float distance, float bond,
		bool eligible, bool riding)
	{
		if (!std::isfinite(dt) || dt <= 0) return false;
		state.cooldown = state.cooldown > dt ? state.cooldown - dt : 0;
		if (riding) {
			state.away = 0;
			state.returning = false;
			state.met = true;
			return false;
		}
		bool withinReach = std::isfinite(distance) && distance >= 0 && distance <= kReturnDistance;
		if (!state.met) {
			state.met = withinReach;
			return false;
		}
		if (distance < 0 || distance >= kAwayDistance) {
			state.away += dt;
			if (state.away >= kAwaySeconds) {
				state.away = kAwaySeconds;
				state.returning = true;
			}
		}
		else if (!state.returning) state.away = 0;
		if (!withinReach || !state.returning) return false;
		//consume the return even in combat; do not greet later in the same encounter
		state.returning = false;
		state.away = 0;
		if (!eligible || bond < kMinimumBond || state.cooldown > 0) return false;
		state.cooldown = kCooldown;
		return true;
	}
}

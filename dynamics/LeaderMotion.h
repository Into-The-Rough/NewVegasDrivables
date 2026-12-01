#pragma once
#include <cmath>
#include <cstdint>
#include "FormationFollow.h"

namespace LeaderMotion
{
	struct State
	{
		std::uint32_t id = 0;
		float x = 0, y = 0, velX = 0, velY = 0;
	};

	inline FormationFollow::Target Sample(State& state, std::uint32_t id,
		float x, float y, float heading, float side, float back, float dt)
	{
		FormationFollow::Target target;
		if (!id || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(heading)
			|| !std::isfinite(side) || !std::isfinite(back) || !(dt > 0) || dt > 0.2f) {
			state = {};
			return target;
		}
		float dx = x - state.x, dy = y - state.y;
		bool continuous = state.id == id && dx * dx + dy * dy < 400.0f * 400.0f;
		if (continuous) {
			float blend = 1.0f - std::exp(-12.0f * dt);
			state.velX += (dx / dt - state.velX) * blend;
			state.velY += (dy / dt - state.velY) * blend;
		}
		else state.velX = state.velY = 0;
		state.id = id;
		state.x = x;
		state.y = y;
		target.x = x + std::cos(heading) * side - std::sin(heading) * back;
		target.y = y - std::sin(heading) * side - std::cos(heading) * back;
		target.velX = state.velX;
		target.velY = state.velY;
		target.valid = continuous;
		return target;
	}
}

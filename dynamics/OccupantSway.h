#pragma once
#include "BoardingRock.h"

namespace OccupantMotion
{
	struct State { BoardingRock::Spring pitch, roll; };

	inline void Update(State& state, float dt, float forward, float left, bool driver)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		if (!std::isfinite(forward) || !std::isfinite(left)) forward = left = 0;
		float limit = driver ? 0.035f : 0.105f;
		float fullLeanAcceleration = driver ? 3.0f : 2.0f;
		float targets[] = { BoardingRock::Clamp(-forward / fullLeanAcceleration, -1, 1) * limit,
			BoardingRock::Clamp(left / fullLeanAcceleration, -1, 1) * limit };
		BoardingRock::Spring* springs[] = { &state.pitch, &state.roll };
		for (unsigned i = 0; i < 2; i++) {
			auto& spring = *springs[i];
			spring.position -= targets[i];
			BoardingRock::Step(spring, dt, (driver ? 2.2f : 1.5f) * 6.2831853f);
			spring.position += targets[i];
			if (std::fabs(spring.position) > limit) {
				spring.position = BoardingRock::Clamp(spring.position, -limit, limit);
				spring.velocity = 0;
			}
		}
	}
}

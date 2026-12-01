#pragma once
#include "LookRecentrePolicy.h"

namespace PlaneAimView {
	struct State {
		bool held = false, returning = false;
		float closing = 0;
	};

	inline bool Advance(State& state, bool aim, bool otherLook, float dt, float& yaw, float& pitch)
	{
		if (aim || otherLook) {
			state = {aim, false, 0};
			return false;
		}
		if (state.held) state = {false, true, 0};
		if (!state.returning || !std::isfinite(dt) || dt <= 0 || dt > .25f
			|| !std::isfinite(yaw) || !std::isfinite(pitch)) return false;
		float angle = std::hypot(yaw, pitch);
		if (angle <= LookRecentrePolicy::kSettleOffset) {
			yaw = pitch = 0;
			state = {};
			return true;
		}
		float remaining = angle;
		LookRecentrePolicy::Close(remaining, state.closing, 4, 120 * LookRecentrePolicy::kDegrees, dt);
		yaw *= remaining / angle;
		pitch *= remaining / angle;
		return true;
	}
}

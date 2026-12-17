#pragma once

#include "RoadHandling.h"

namespace MotorcycleRoadRecovery {
	struct State {
		float dwell = 0;
		float remaining = 0;
		float unsupported = 0;
		bool catching = false;
		float normal[3] = {0, 0, 1};
	};

	inline bool Advance(State& state, bool eligible, bool grounded, const float* normal,
		std::uint32_t preset, float dt, bool landing = false)
	{
		if (!eligible || preset == DrivingDynamics::kHandlingSim || !std::isfinite(dt)
			|| dt <= 0 || dt > 0.1f) { state = {}; return false; }
		state.remaining = state.remaining > dt ? state.remaining - dt : 0;
		if (state.remaining == 0) state.catching = false;
		if (grounded && normal && RoadHandling::Resolve(preset, normal[2], true).blend > 0.5f) {
			state.unsupported = 0;
			state.dwell += dt;
			if (landing || state.dwell >= 0.12f) {
				if (landing) state.catching = true;
				state.remaining = preset == DrivingDynamics::kHandlingArcade ? 0.4f : 0.3f;
				for (int i = 0; i < 3; ++i) state.normal[i] = normal[i];
			}
		} else {
			state.unsupported += dt;
			if (state.unsupported > 0.06f) state.dwell = 0;
		}
		return state.remaining > 0;
	}

	inline bool Correct(State& state, std::uint32_t preset, const float up[3],
		const float left[3], const float angular[3], float dt, float result[3])
	{
		if (state.remaining <= 0) return false;
		auto tune = RoadHandling::Resolve(preset, state.normal[2], true);
		float forward[3], tangent[3];
		SupportFrameCore::Cross(left, up, forward);
		if (!SupportFrameCore::Basis(state.normal, forward, left, forward, tangent)) return false;
		float yaw = SupportFrameCore::Dot(angular, state.normal), tilt[3];
		for (int i = 0; i < 3; ++i) tilt[i] = angular[i] - state.normal[i] * yaw;
		float rate = std::sqrt(SupportFrameCore::Dot(tilt, tilt));
		if (rate <= 0.6f) state.catching = false;
		//a sharp kick while still upright is recoverable; an already tipped bike is not
		if (rate > 4 && rate <= 8 && SupportFrameCore::Dot(up, state.normal) >= 0.94f)
			state.catching = true;
		if (state.catching) {
			tune.angularDecay = preset == DrivingDynamics::kHandlingArcade ? 20.0f : 14.0f;
			tune.angularLimit = preset == DrivingDynamics::kHandlingArcade ? 60.0f : 40.0f;
		}
		return RoadHandling::Damp(tune, state.normal, tangent, up, angular, 1, false,
			dt, result, state.catching ? 8.0f : 4.0f);
	}

	inline float ContactScale(float scale, float separation, float allowedApproach, float change)
	{
		//keep each stop's nonpenetration bound, including any pre-existing solver residual
		if (change >= 0) return scale;
		float floor = allowedApproach > 0 ? -allowedApproach : 0;
		float margin = separation > floor ? separation - floor : 0;
		float limit = margin / -change;
		return limit < scale ? limit : scale;
	}
}

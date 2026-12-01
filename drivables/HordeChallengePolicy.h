#pragma once
#include <cmath>
#include "HordeRecords.h"

namespace Drivables::HordeChallengePolicy
{
	constexpr float kDuration = HordeRecords::kDurationMs / 1000.0f, kCountdown = 3.0f;
	enum class Phase { Idle, Travelling, Preparing, Countdown, Running, Survived, Failed, Retired };
	using Result = HordeRecords::Result;
	struct State { Phase phase = Phase::Idle; float elapsed = 0, countdown = kCountdown; Result result = Result::None; };
	inline bool Running(Phase phase) { return phase == Phase::Travelling || phase == Phase::Preparing || phase == Phase::Countdown || phase == Phase::Running; }
	inline void Advance(State& state, float dt, bool playing, bool here, bool travelling, bool dead, bool ready, bool wrecked)
	{
		if (!Running(state.phase)) return;
		if (dead) { state.phase = Phase::Failed; state.result = Result::Died; return; }
		if (wrecked) { state.phase = Phase::Failed; state.result = Result::Wrecked; return; }
		if (state.phase == Phase::Travelling) {
			if (!travelling) { state.phase = here ? Phase::Preparing : Phase::Failed; if (!here) state.result = Result::Unavailable; }
			return;
		}
		if (!here) { state.phase = Phase::Retired; state.result = Result::Retired; return; }
		if ((state.phase == Phase::Countdown || state.phase == Phase::Running) && !ready) {
			state.phase = Phase::Failed; state.result = Result::Abandoned; return;
		}
		if (!playing || !std::isfinite(dt) || dt <= 0) return;
		if (state.phase == Phase::Preparing) {
			if (ready) state.phase = Phase::Countdown;
			return;
		}
		if (state.phase == Phase::Countdown) {
			state.countdown -= dt;
			if (state.countdown <= 0) state.phase = Phase::Running;
			return;
		}
		state.elapsed += dt;
		if (state.elapsed >= kDuration) { state.elapsed = kDuration; state.phase = Phase::Survived; state.result = Result::Survived; }
	}
}

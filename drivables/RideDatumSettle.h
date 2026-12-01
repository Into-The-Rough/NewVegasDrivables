#pragma once
#include <cmath>

namespace Drivables::RideDatumSettle
{
	//a ride datum is trusted only once the hull has held still on every contact
	constexpr unsigned kRestFrames = 10;
	constexpr float kGapTolerance = 0.15f;
	constexpr float kMaximumDrift = 10.0f;	//units per second
	constexpr float kWindow = 4.0f;	//seconds

	struct State
	{
		bool pending = false;
		bool settled = false;
		unsigned restFrames = 0;
		float gap = 0, x = 0, y = 0;
		float window = 0;
	};

	enum class Step { Idle, Waiting, Rested, Expired };

	//true when no trusted datum survives and one must be measured now
	inline bool Invalidate(State& state, bool keepSettled)
	{
		state.pending = true;
		state.restFrames = 0;
		state.gap = HUGE_VALF;
		state.window = kWindow;
		if (keepSettled && state.settled) return false;
		state.settled = false;
		return true;
	}

	inline Step Advance(State& state, bool probed, float gap, float x, float y, float dt)
	{
		if (!state.pending) return Step::Idle;
		if (!(dt > 0) || !std::isfinite(dt)) return Step::Waiting;
		float drift = std::sqrt((x - state.x) * (x - state.x) + (y - state.y) * (y - state.y));
		bool still = probed && std::isfinite(gap) && std::fabs(gap - state.gap) < kGapTolerance
			&& std::isfinite(drift) && drift <= kMaximumDrift * dt;
		state.restFrames = still ? state.restFrames + 1 : 0;
		state.gap = gap;
		state.x = x;
		state.y = y;
		if (state.restFrames >= kRestFrames) {
			state.pending = false;
			state.settled = true;
			return Step::Rested;
		}
		state.window -= dt;
		if (state.window > 0) return Step::Waiting;
		state.pending = false;
		return Step::Expired;
	}
}

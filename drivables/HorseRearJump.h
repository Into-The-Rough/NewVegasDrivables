#pragma once

#include <cmath>

namespace HorseRearJump {
	struct State {
		bool key = false;
		bool sampled = false;
		bool consumed = false;
	};

	struct Window {
		float begin, end, phaseDifference, releaseDelay;
	};

	inline bool InWindow(float horse, float rider, const Window& window)
	{
		return std::isfinite(horse) && std::isfinite(rider)
			&& horse >= window.begin && horse <= window.end
			&& rider >= window.begin && rider <= window.end
			&& std::fabs(horse - rider) <= window.phaseDifference;
	}

	inline bool Press(State& state, bool key, bool ready, bool safe,
		float horse, float rider, const Window& window)
	{
		bool pressed = state.sampled && key && !state.key;
		state.sampled = true;
		state.key = key;
		if (!ready) state.consumed = false;
		if (!pressed || !ready || !safe || state.consumed || !InWindow(horse, rider, window)) return false;
		state.consumed = true;
		return true;
	}

	inline bool CanFinish(bool safe, bool slotsClear, float elapsed, const Window& window)
	{
		return safe && slotsClear && std::isfinite(elapsed) && elapsed >= 0
			&& elapsed <= window.releaseDelay + 0.00001f;
	}

	inline bool Takeoff(bool owned, bool safe, float horseTime, float riderTime,
		float marker, float phaseDifference)
	{
		return owned && safe && std::isfinite(horseTime) && std::isfinite(riderTime)
			&& horseTime >= marker && riderTime >= marker
			&& std::fabs(horseTime - riderTime) <= phaseDifference;
	}

	inline float VelocityScale(float height)
	{
		if (!std::isfinite(height)) height = 1.6f;
		return std::sqrt(std::fmax(1.0f, std::fmin(2.0f, height)));
	}
}

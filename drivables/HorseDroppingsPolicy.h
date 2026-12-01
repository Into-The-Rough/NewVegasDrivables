#pragma once
#include <cmath>
#include <cstdint>

namespace HorseDroppingsPolicy
{
	struct State {
		float remaining = -1, quiet = 0, pending = 0;
		bool seen = false, encounter = false;
	};
	inline bool Combat(State& state, bool combat, float dt)
	{
		if (!state.seen) { state.seen = true; state.encounter = combat; return false; }
		if (combat) {
			state.quiet = 0;
			if (!state.encounter) { state.encounter = true; return true; }
		} else if (state.encounter) {
			state.quiet += dt;
			if (state.quiet >= 8) { state.encounter = false; state.quiet = 0; }
		}
		return false;
	}
	inline bool Win(unsigned percentile) { return percentile < 25; }
	inline void Roll(State& state, unsigned percentile, bool busy, bool cancelled)
	{
		if (Win(percentile) && !busy && !cancelled) state.pending = 3;
	}
	inline bool Step(State& state, float dt, bool safe, bool busy, bool cancelled)
	{
		if (!std::isfinite(dt) || dt <= 0) return false;
		if (state.remaining > 0) state.remaining = std::fmax(0.f, state.remaining - dt);
		if (cancelled || busy) state.pending = 0;
		bool request = safe && !busy && (state.remaining == 0 || state.pending > 0);
		state.pending = std::fmax(0.f, state.pending-dt);
		return request;
	}
	inline std::uint32_t Next(std::uint32_t& state)
	{
		if (!state) state = 0xA341316Cu;
		state ^= state << 13; state ^= state >> 17; state ^= state << 5;
		return state;
	}
	inline unsigned Percentile(std::uint32_t& state)
	{
		std::uint32_t draw;
		//reject the incomplete remainder; the nonzero xorshift period is divisible by neither 100 nor 4
		do { draw = Next(state)-1; } while (draw >= 4294967200u);
		return draw % 100;
	}
	inline float Interval(std::uint32_t& state, float minimum, float maximum)
	{
		return minimum + (maximum-minimum)*(Next(state)/4294967296.f);
	}
}

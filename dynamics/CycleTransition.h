#pragma once

#include <cmath>
#include <cstdint>

namespace CycleTransition {
	constexpr float kSwingSeconds = 1.3f;
	constexpr float kHandoffSeconds = 0.4f;
	constexpr float kSeconds = kSwingSeconds + kHandoffSeconds;
	constexpr float kStoppedSpeed = .2f;
	//s a transition waits for its clip to start or advance before it gives up
	constexpr float kPatience = 2.5f;

	enum Kind : uint8_t {
		kNone,
		kMount,
		kDismount
	};

	struct State {
		Kind kind = kNone;
		float time = 0;
		float waiting = 0;
		bool seen = false;
		bool done = false;
		bool visible = false;
		bool stopping = false;
		bool fromRight = false;
	};

	inline float Smooth(float t)
	{
		if (t <= 0) return 0;
		if (t >= 1) return 1;
		return t * t * t * (10 + t * (-15 + t * 6));
	}

	inline bool Active(const State& state) { return state.kind != kNone && !state.done; }

	inline float SeatWeight(const State& state)
	{
		if (state.kind == kNone) return 1;
		if (state.done) return state.kind == kMount ? 1 : 0;
		return state.kind == kMount ? Smooth((state.time - kSwingSeconds) / kHandoffSeconds)
									: Smooth(1 - state.time / kHandoffSeconds);
	}

	inline float LeftHandWeight(const State& state)
	{
		if (state.kind == kNone) return 1;
		if (state.done) return state.kind == kMount ? 1 : 0;
		return Smooth((state.kind == kMount ? state.time : kSeconds - state.time) / .3f);
	}

	inline bool Step(State& state, bool playing, float time, float dt)
	{
		if (!Active(state)) return false;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		state.waiting += dt;
		if (playing && std::isfinite(time) && time >= 0) {
			if (time > state.time || !state.seen) state.waiting = 0;
			state.time = time < kSeconds ? time : kSeconds;
			state.seen = true;
		}
		state.done = (state.seen && (!playing || state.time >= kSeconds - .005f))
			|| state.waiting >= kPatience;
		if (state.done) state.time = kSeconds;
		return state.done;
	}
}

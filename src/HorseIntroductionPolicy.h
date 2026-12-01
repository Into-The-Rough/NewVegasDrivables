#pragma once
#include <cstdint>

namespace Drivables::HorseIntroductionPolicy {
	constexpr float kSettleSeconds = 2.0f;
	constexpr float kMaximumStep = 0.1f;

	enum Guide : uint32_t {
		None = 0,
		Steering = 1,
		Stable = 2,
		Commands = 4
	};

	struct Frame {
		uint32_t world = 0, horse = 0, mount = 0, completed = 0;
		bool riding = false, viewSteer = false;
		bool safe = false, moving = false;
	};

	struct Runtime {
		uint32_t world = 0, horse = 0, mount = 0, completed = 0;
		bool riding = false, blocked = false, postponed = false;
		Guide candidate = None;
		float quiet = 0;
	};

	inline Guide Update(Runtime& state, const Frame& frame, float dt)
	{
		bool changed = state.world != frame.world || state.horse != frame.horse || state.riding != frame.riding;
		bool reset = (state.completed & ~frame.completed) != 0;
		if (reset || state.world != frame.world || state.mount != frame.mount) state.postponed = false;
		if (changed || reset || frame.moving) state.blocked = false;
		state.world = frame.world;
		state.horse = frame.horse;
		state.mount = frame.mount;
		state.riding = frame.riding;
		state.completed = frame.completed;
		Guide guide = None;
		if (frame.horse && frame.riding && frame.viewSteer && !(frame.completed & Steering)) guide = Steering;
		if (changed || reset || guide != state.candidate) state.quiet = 0;
		state.candidate = guide;
		if (!frame.safe || frame.moving || state.blocked || state.postponed || guide == None) {
			state.quiet = 0;
			return None;
		}
		if (dt > 0) state.quiet += dt < kMaximumStep ? dt : kMaximumStep;
		if (state.quiet < kSettleSeconds) return None;
		state.quiet = 0;
		return guide;
	}
}

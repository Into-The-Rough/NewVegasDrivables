#pragma once
#include <cmath>
#include <cstdint>

namespace Drivables::HorseFootwork {
	constexpr float kCycleSeconds = 1.2f;
	constexpr float kSideSpeed = 1.0855145f * 70 / kCycleSeconds;
	constexpr float kSideAcceleration = 4.0f;

	enum class Mode : uint8_t {
		Off,
		Braking,
		Stepping
	};

	struct State {
		uint32_t owner = 0, generation = 0;
		Mode mode = Mode::Off;
		bool held = false, entered = false;
		float side = 0, heading = 0, waiting = 0;
	};

	struct Input {
		uint32_t owner, generation;
		bool held, safe, ready;
		float side, speed, walkSpeed, heading, dt;
	};

	inline float Approach(float from, float to, float amount)
	{
		return from + std::fmax(-amount, std::fmin(amount, to - from));
	}

	inline void Step(State& state, const Input& input)
	{
		if (state.owner != input.owner || state.generation != input.generation) {
			state = {};
			state.owner = input.owner;
			state.generation = input.generation;
			state.held = input.held;
		}
		bool pressed = input.held && !state.held;
		state.held = input.held;
		bool safe = input.safe && input.owner && std::isfinite(input.side)
			&& std::isfinite(input.speed) && std::isfinite(input.heading)
			&& std::isfinite(input.walkSpeed) && input.walkSpeed > 0
			&& std::isfinite(input.dt) && input.dt > 0 && input.dt <= .25f;
		if (!safe) {
			state.mode = Mode::Off;
			state.side = state.waiting = 0;
			return;
		}
		float dt = std::fmin(input.dt, .05f);
		if (pressed && std::fabs(input.speed) <= input.walkSpeed * 1.1f) {
			state.mode = Mode::Braking;
			state.heading = input.heading;
			state.waiting = 0;
			state.entered = false;
		}
		if (!input.held && state.mode == Mode::Braking) state.mode = Mode::Off;
		if (state.mode == Mode::Braking && std::fabs(input.speed) <= .5f)
			state.mode = Mode::Stepping;
		if (state.mode == Mode::Stepping) {
			if (!input.ready && state.entered) state.mode = Mode::Off;
			state.entered = state.entered || input.ready;
			state.waiting = input.ready ? 0 : state.waiting + dt;
			if (state.waiting > 1.5f) state.mode = Mode::Off;
		}
		float target = state.mode == Mode::Stepping && input.held && input.ready
			? (input.side < -.15f ? -1.0f : input.side > .15f ? 1.0f
															  : 0)
			: 0;
		state.side = input.ready ? Approach(state.side, target, kSideAcceleration * dt) : 0;
		if (!input.held && std::fabs(state.side) < .0001f) state.mode = Mode::Off;
		if (state.mode == Mode::Off) state.side = state.waiting = 0;
	}

	inline bool Owns(const State& state) { return state.mode != Mode::Off; }

	inline bool Stepping(const State& state) { return state.mode == Mode::Stepping; }

	inline void Velocity(const State& state, float& worldX, float& worldY)
	{
		if (!Stepping(state)) return;
		worldX = std::cos(state.heading) * state.side * kSideSpeed;
		worldY = -std::sin(state.heading) * state.side * kSideSpeed;
	}
}

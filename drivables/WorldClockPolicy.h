#pragma once

#include <cstdint>

namespace Drivables::WorldClockPolicy {
	constexpr uint32_t kGameMode = 1;
	//0x709bc0 holds the world while the pip-boy arm is raising
	constexpr uint32_t kPipBoyRaising = 2;
	//a clock jump this large is a load or a world swap, never a held step
	constexpr float kResyncSeconds = 0.25f;
	//consecutive planned steps havok skipped while every gate read live
	constexpr uint32_t kUnexplainedHoldFrames = 2;

	struct Gates {
		bool present = false;
		uint32_t mode = 0;
		uint32_t pipBoy = 0;
		bool freeze = false;
		float secondsPassed = 0;
	};

	inline bool GatesHold(const Gates& gates)
	{
		return !gates.present || gates.mode != kGameMode || gates.pipBoy == kPipBoyRaising || gates.freeze
			|| !(gates.secondsPassed > 0);
	}

	struct Sample {
		uintptr_t world = 0;
		float time = 0;
		float planned = 0;
	};

	enum Event : uint32_t {
		kNone = 0,
		kResync = 1u << 0,
		kHoldBegins = 1u << 1,
		kHoldEnds = 1u << 2,
		kReasonChanged = 1u << 3,
		kUnexplainedReport = 1u << 4,
	};

	struct State {
		uintptr_t world = 0;
		float time = 0;
		bool gatesHeld = true;
		bool held = false;
		bool unexplained = false;
		bool unexplainedReported = false;
		uint32_t missed = 0;
		uint32_t reason = 0;
		float stepped = 0;
		float heldStepped = 0;
		uint32_t heldFrames = 0;
	};

	inline uint32_t Reason(const Gates& gates, bool unexplained)
	{
		if (!gates.present) return 1u << 31;
		return (gates.mode & 0xFF) | (gates.pipBoy & 0xFF) << 8 | (gates.freeze ? 1u : 0u) << 16
			| (gates.secondsPassed > 0 ? 0u : 1u) << 17 | (unexplained ? 1u : 0u) << 18;
	}

	inline uint32_t Advance(State& state, const Gates& gates, const Sample& sample)
	{
		uint32_t events = kNone;
		bool measured = false;
		state.stepped = 0;
		if (sample.world && sample.world == state.world) {
			float step = sample.time - state.time;
			if (step >= 0 && step <= kResyncSeconds) {
				state.stepped = step;
				measured = true;
			} else events |= kResync;
		} else if (sample.world) events |= kResync;
		state.world = sample.world;
		state.time = sample.time;
		if (!measured) state.missed = 0;
		else if (state.stepped > 0) state.missed = 0;
		else if (!state.gatesHeld && sample.planned > 0) ++state.missed;
		bool unexplained = state.missed >= kUnexplainedHoldFrames;
		if (unexplained && !state.unexplainedReported) {
			events |= kUnexplainedReport;
			state.unexplainedReported = true;
		}
		state.unexplained = unexplained;
		state.gatesHeld = GatesHold(gates);
		bool held = state.gatesHeld || unexplained;
		uint32_t reason = held ? Reason(gates, unexplained) : 0;
		if (held && !state.held) {
			events |= kHoldBegins;
			state.heldStepped = 0;
			state.heldFrames = 1;
		} else if (held) {
			state.heldStepped += state.stepped;
			++state.heldFrames;
			if (reason != state.reason) events |= kReasonChanged;
		} else if (state.held) events |= kHoldEnds;
		state.held = held;
		state.reason = reason;
		return events;
	}
}

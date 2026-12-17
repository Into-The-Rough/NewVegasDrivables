#pragma once

#include <cmath>

namespace HorseAction
{
	constexpr unsigned kNone = ~0u;

	struct Spec
	{
		unsigned priority;
		float duration;
		float frequency;
		bool loop;
		bool interruptible;
		bool requireGround;
		bool finishOnLanding;
		float minimumDuration;
		bool coast;
	};

	struct State
	{
		unsigned id = kNone;
		unsigned priority = 0;
		float elapsed = 0;
		bool interruptible = false;
		bool started = false;
		bool sawAirborne = false;
	};

	struct PairStart
	{
		unsigned attempts = 0;
		float elapsed = 0;
		float retry = 0;
		unsigned lead = 0;
	};

	enum Result
	{
		kWaiting,
		kPlaying,
		kComplete,
		kAbort
	};

	enum PairResult
	{
		kPairWaiting,
		kPairReady,
		kPairRequest,
		kPairTimeout
	};

	inline bool Active(const State& state)
	{
		return state.id != kNone;
	}

	inline bool CanStart(const State& state, unsigned id, const Spec& spec,
		bool grounded)
	{
		if (id == kNone || (spec.requireGround && !grounded)) return false;
		return !Active(state)
			|| (state.interruptible && spec.priority > state.priority);
	}

	inline bool Start(State& state, unsigned id, const Spec& spec, bool grounded)
	{
		if (Active(state) || !CanStart(state, id, spec, grounded)) return false;
		state.id = id;
		state.priority = spec.priority;
		state.elapsed = 0;
		state.interruptible = spec.interruptible;
		state.started = false;
		state.sawAirborne = false;
		return true;
	}

	inline void BeginPair(PairStart& pair, float retryInterval = 0.25f)
	{
		pair.attempts = 1;
		pair.elapsed = 0;
		pair.retry = retryInterval;
		pair.lead = 0;
	}

	inline PairResult StepPair(PairStart& pair, bool horsePlaying,
		bool riderPlaying, float dt, float retryInterval = 0.25f, unsigned maxAttempts = 4, bool blocked = false)
	{
		float frameTime = std::isfinite(dt) && dt > 0 ? dt : 0;
		pair.elapsed += frameTime;
		pair.retry -= frameTime;
		if (pair.elapsed > 1.25f) return kPairTimeout;
		if (horsePlaying && riderPlaying) return kPairReady;
		if (blocked) return kPairWaiting;
		unsigned lead = horsePlaying ? 1u : riderPlaying ? 2u : 0u;
		if (lead && !pair.lead) {
			pair.lead = lead;
			return kPairWaiting;
		}
		if (lead || pair.lead || pair.retry <= 0) {
			if (pair.attempts >= maxAttempts) return kPairTimeout;
			pair.attempts++;
			pair.retry = retryInterval;
			pair.lead = 0;
			return kPairRequest;
		}
		return kPairWaiting;
	}

	inline Result Step(State& state, const Spec& spec, bool horsePlaying,
		bool riderPlaying, bool grounded, bool airborne, float dt)
	{
		if (!Active(state)) return kAbort;
		if (spec.requireGround && !grounded) return kAbort;
		if (airborne) state.sawAirborne = true;
		if (!state.started) {
			if (!horsePlaying || !riderPlaying) return kWaiting;
			state.started = true;
			state.elapsed = 0;
		}
		else if (!horsePlaying || !riderPlaying) return kComplete;
		float frameTime = std::isfinite(dt) && dt > 0 ? dt : 0;
		state.elapsed += frameTime;
		if (spec.finishOnLanding && state.sawAirborne && grounded
			&& state.elapsed >= spec.minimumDuration) return kComplete;
		if (!spec.loop && std::isfinite(spec.duration) && spec.duration > 0
			&& state.elapsed >= spec.duration) return kComplete;
		return kPlaying;
	}

	inline void Clear(State& state)
	{
		state = State();
	}
}

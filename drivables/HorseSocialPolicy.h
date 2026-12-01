#pragma once
#include "HorseGreetingPolicy.h"

namespace HorseSocialPolicy
{
	enum class Cue { None, Attend, Return };
	struct State {
		HorseGreetingPolicy::State greeting;
		float outside = 0, candidate = 0, settled = 0;
		bool armed = false, approaching = false, called = false;
	};
	struct Sample {
		float distance = -1, bond = 0, attentionSettle = .5f;
		bool eligible = false, riding = false, greetings = true, attention = true;
	};
	inline void SuppressArrival(State& state)
	{
		state.outside = state.candidate = state.settled = 0;
		state.armed = state.approaching = false;
		state.greeting.away = 0;
		state.greeting.returning = false;
		state.greeting.met = true;
	}
	inline Cue Step(State& state, float dt, const Sample& sample)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 1) return Cue::None;
		bool hasDistance = std::isfinite(sample.distance) && sample.distance >= 0;
		if (state.called) {
			if (sample.riding || (hasDistance && sample.distance <= HorseGreetingPolicy::kReturnDistance)) {
				state.called = false;
				SuppressArrival(state);
			}
			return Cue::None;
		}
		bool returned = state.greeting.returning && hasDistance
			&& sample.distance <= HorseGreetingPolicy::kReturnDistance;
		bool greet = HorseGreetingPolicy::Step(state.greeting, dt, sample.distance,
			sample.bond, sample.eligible && sample.greetings, sample.riding);
		if (returned || sample.riding) {
			SuppressArrival(state);
			return greet ? Cue::Return : Cue::None;
		}
		if (!hasDistance || sample.distance > 500) {
			state.outside = std::fmin(10.f, state.outside + dt);
			if (state.outside >= 10) state.armed = true;
			state.approaching = false;
			state.candidate = state.settled = 0;
			return Cue::None;
		}
		state.outside = 0;
		if (state.armed && sample.distance < 240) {
			state.armed = false;
			state.approaching = true;
		}
		if (!state.approaching) return Cue::None;
		state.candidate += dt;
		state.settled = sample.eligible && sample.attention && sample.distance < 240
			? state.settled + dt : 0;
		float settle = std::isfinite(sample.attentionSettle)
			? std::fmax(.25f, std::fmin(1.0f, sample.attentionSettle)) : .5f;
		if (state.settled >= settle) {
			state.approaching = false;
			state.candidate = state.settled = 0;
			return Cue::Attend;
		}
		if (state.candidate >= 2) {
			state.approaching = false;
			state.candidate = state.settled = 0;
		}
		return Cue::None;
	}
}

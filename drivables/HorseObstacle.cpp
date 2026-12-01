#include "HorseObstacle.h"
#include <algorithm>

namespace Drivables::HorseObstacle {
	void Reset(State& state)
	{
		state = {};
	}

	static float Timer(float value, float fallback, float maximum)
	{
		return std::isfinite(value) ? std::clamp(value, 0.05f, maximum) : fallback;
	}

	static void ClearEvidence(State& state)
	{
		state.phase = Phase::Clear;
		state.lowProgress = 0;
		state.noObservation = 0;
		state.serial = 0;
	}

	Decision Step(State& state, const Input& input, const HorseTravel::Observation* observation)
	{
		Decision result;
		if (!input.enabled || !input.generation || !std::isfinite(input.dt)
			|| input.dt < 0 || input.dt > HorseTravel::kMaximumStep) {
			Reset(state);
			return result;
		}
		if (state.generation != input.generation) {
			Reset(state);
			state.generation = input.generation;
			state.continuity = input.continuity;
		}
		state.cooldown = std::fmax(0.0f, state.cooldown - input.dt);
		state.noObservation += input.dt;
		if (state.continuity != input.continuity) {
			state.continuity = input.continuity;
			ClearEvidence(state);
		}
		if (!input.forward || input.reverse || !input.supported || input.swimming
			|| input.excluded || input.action) {
			ClearEvidence(state);
			return result;
		}

		bool valid = observation && observation->generation == input.generation
			&& observation->continuity == input.continuity && std::isfinite(observation->age)
			&& observation->age >= 0 && observation->age <= HorseTravel::kMaximumStep
			&& (!state.serial || observation->serial != state.serial);
		HorseTravel::Progress progress;
		if (valid) {
			progress = HorseTravel::Measure(*observation);
			valid = progress.valid;
		}
		if (valid) {
			bool consecutive = !state.serial || observation->serial == state.serial + 1;
			if (!consecutive) ClearEvidence(state);
			state.serial = observation->serial;
			state.noObservation = 0;
			float dt = observation->before.dt;
			float distance = HorseTravel::Length(HorseTravel::Subtract(
				observation->after.position, observation->before.position));
			bool effort = std::isfinite(input.walkSpeed) && input.walkSpeed > 0
				&& progress.commanded > 0.0001f
				&& std::isfinite(observation->before.forwardSpeed)
				&& observation->before.forwardSpeed + 0.01f >= input.walkSpeed;
			//vertical step-up and sideways travel count as progress too
			float threshold = state.phase == Phase::Blocked ? .20f : .10f;
			bool low = effort && std::isfinite(distance)
				&& distance < input.walkSpeed * dt * threshold
				&& progress.achieved < progress.commanded * .20f;
			if (low) {
				state.lowProgress += dt;
				if (state.phase != Phase::Blocked) {
					state.phase = Phase::Suspect;
					if (state.lowProgress >= Timer(input.blockedSeconds, .25f, 2.0f)) {
						state.phase = Phase::Blocked;
						result.notify = state.cooldown <= 0;
						if (result.notify) state.cooldown = Timer(input.cooldownSeconds, 2.0f, 10.0f);
					}
				}
			} else {
				state.phase = Phase::Clear;
				state.lowProgress = 0;
			}
		} else if (observation || state.noObservation > HorseTravel::kMaximumStep) {
			ClearEvidence(state);
		}
		result.presentationStopped = state.phase == Phase::Blocked;
		result.phase = state.phase;
		return result;
	}
}

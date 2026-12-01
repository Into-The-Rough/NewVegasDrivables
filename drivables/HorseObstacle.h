#pragma once
#include "HorseTravelPolicy.h"

namespace Drivables::HorseObstacle {
	enum class Phase : uint8_t {
		Clear,
		Suspect,
		Blocked
	};

	struct State {
		Phase phase = Phase::Clear;
		uint32_t generation = 0, continuity = 0, serial = 0;
		float lowProgress = 0, noObservation = 0, cooldown = 0;
	};

	struct Input {
		float dt = 0, walkSpeed = 0, blockedSeconds = 0.25f, cooldownSeconds = 2.0f;
		uint32_t generation = 0, continuity = 0;
		bool enabled = false, forward = false, reverse = false;
		bool supported = false, swimming = false;
		bool action = false, excluded = false;
	};

	struct Decision {
		bool presentationStopped = false, notify = false;
		Phase phase = Phase::Clear;
	};

	void Reset(State& state);
	Decision Step(State& state, const Input& input, const HorseTravel::Observation* observation);
}

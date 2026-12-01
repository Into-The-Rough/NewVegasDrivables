#pragma once
#include "HorseImpactPolicy.h"

class Actor;

namespace Drivables::HorseImpactAudio {
	struct Cue {
		const char* path = nullptr;
		Kind kind = Kind::None;
		uint32_t flightSerial = 0;
		int material = -1;
	};

	void Init();
	JumpSound ConfiguredJumpSound(Actor* mount);
	void Configure(Actor* mount, uint32_t generation, bool enabled);
	void Bind(uint32_t refID, uint32_t generation, bool enabled, bool materials, bool ownTakeoff);
	void Reset();
	void Launch(uint32_t refID, uint32_t generation);
	void Observe(const HorseTravel::Observation& observation);
	Cue Update(float dt, HorseTravel::Vector position, uintptr_t cell,
		const HorseHoofContact::Surface* surface);
	Cue Crash(uint32_t refID, uint32_t generation, HorseTravel::Vector position,
		uintptr_t cell, const HorseHoofContact::Surface* surface);
}

#pragma once
#include <cstdint>

struct AnimData;
class TESIdleForm;

namespace CycleClock {
	struct State {
		float phase = 0;
		float rpm = 60;
		float clock = 0;
		float coastClock = 0;
		float coastRate = 0;
		std::uintptr_t root = 0, manager = 0, sequence = 0;
		bool clockValid = false;
		bool pedal = false;
		bool carry = false;
	};

	void Request(State& state, AnimData* data, bool pedal);
	void Update(State& state, AnimData* data, TESIdleForm* form, float rpm, bool sprint, float dt, bool freewheel = false);
	float Phase(const State& state, AnimData* data, TESIdleForm* form);
}

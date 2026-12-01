#pragma once

#include "drivables/CycleClock.h"
#include "dynamics/CycleCadence.h"

//the native clock is exercised by cycleclockharness, these fixtures isolate idle callbacks
namespace CycleClock {
	inline float Phase(const State& state, AnimData*, TESIdleForm*) { return state.phase; }

	inline void Request(State& state, AnimData*, bool pedal) { state.pedal = pedal; }

	inline void Update(State&, AnimData*, TESIdleForm*, float, bool, float, bool) {}
}

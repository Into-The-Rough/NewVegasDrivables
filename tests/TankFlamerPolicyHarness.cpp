#include "../drivables/TankFlamerPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace Drivables::TankFlamerPolicy;

static bool Frame(State& state, float& fuel, float dt, bool held = true, bool allowed = true)
{
	return Advance(state, dt, held, allowed, fuel) == Status::Ready && Reserve(state, fuel);
}

int main()
{
	for (unsigned fps : {30u, 60u, 120u}) {
		State state;
		float fuel = 200;
		unsigned pulses = 0;
		for (unsigned frame = 0; frame < fps * 4; ++frame)
			pulses += Frame(state, fuel, 1.0f / fps);
		assert(pulses == 32 && fuel == 192 && state.overheated);
		//cooling alone cannot restart a held trigger
		for (unsigned frame = 0; frame < fps * 10; ++frame)
			assert(!Frame(state, fuel, 1.0f / fps));
		assert(state.overheated);
		assert(!Frame(state, fuel, 1.0f / fps, false));
		assert(Frame(state, fuel, 1.0f / fps));
	}
	State state;
	float fuel = 1;
	for (unsigned i = 0; i < 4; ++i) assert(Frame(state, fuel, .125f));
	assert(fuel == 0 && !Frame(state, fuel, .125f));
	fuel = kFuelPerPulse - .001f;
	assert(!Frame(state, fuel, .125f) && fuel > 0);
	fuel = 10;
	assert(!Frame(state, fuel, .125f, true, false));
	assert(!Frame(state, fuel, .125f));
	assert(!Frame(state, fuel, .125f, false));
	assert(Frame(state, fuel, .125f));
	assert(!Frame(state, fuel, 0));
	assert(!Frame(state, fuel, -1));
	assert(!Frame(state, fuel, std::numeric_limits<float>::quiet_NaN()));
	assert(!Frame(state, fuel, std::numeric_limits<float>::infinity()));
	state = {};
	assert(!Frame(state, fuel, 0, true, false));
	assert(!Frame(state, fuel, .125f));
	assert(!Frame(state, fuel, 0, false, false));
	assert(Frame(state, fuel, .125f));
	fuel = std::numeric_limits<float>::quiet_NaN();
	assert(!Frame(state, fuel, .125f));
	fuel = 10;
	state = {};
	assert(Frame(state, fuel, 20));
	assert(fuel == 9.75f && state.heat == kHeatPerPulse);
	assert(!Reserve(state, fuel));
	assert(!Frame(state, fuel, .0625f));
	assert(Frame(state, fuel, .0625f));
	state.heat = 1;
	state.overheated = true;
	assert(!Frame(state, fuel, 20, false));
	assert(state.heat == 1 - .25f * kCoolingPerSecond);
	state.heat = 1;
	for (unsigned i = 0; i < 47; ++i)
		assert(!Frame(state, fuel, .125f, false));
	assert(state.heat > kRestartHeat && state.overheated);
	assert(!Frame(state, fuel, .125f, false));
	assert(state.heat == kRestartHeat && !state.overheated);
	state.overheated = true;
	assert(!Frame(state, fuel, .125f));
	assert(state.heat < kRestartHeat && state.overheated);
	assert(!Frame(state, fuel, .125f, false));
	assert(!state.overheated);
	puts("tank flamer: burst limit, fuel, cooling, release gates and stalled frames passed");
}

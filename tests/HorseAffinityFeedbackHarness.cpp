#include "../drivables/HorseAffinityFeedbackPolicy.h"
#include <cassert>
#include <cstdio>

using namespace HorseAffinityFeedbackPolicy;
using HorseAffinityPolicy::Unfamiliar;
using HorseAffinityPolicy::Familiar;
using HorseAffinityPolicy::Trusted;
using HorseAffinityPolicy::Close;

int main()
{
	State state;
	assert(!state.Record(1, {100, 100, false, Familiar}, false, 0, Full, true));
	assert(!state.Record(1, {100, 90, false, Familiar}, false, 0, Full, true));
	assert(!state.Record(1, {100, 200, false, Familiar}, false, 0, Off, true));
	assert(!state.Record(1, {100, 200, false, Familiar}, false, 0, Milestones, true));
	assert(state.Record(1, {900, 1000, true, Familiar}, false, 0, Full, true));
	assert(state.count == 1 && state.pending[0].milestone);
	assert(!state.Tick(.1f, 0, false, 0).horse && !state.visible);
	assert(!state.Tick(.1f, 0, true, 0).horse && state.visible);
	auto serial = state.serial;
	assert(!state.Tick(.1f, 0, true, serial - 1).horse);
	assert(state.Tick(.1f, 0, true, serial).horse == 1);
	assert(!state.Tick(.1f, 0, true, serial).horse);
	float age = state.age;
	for (unsigned i = 0; i < 100; ++i) state.Tick(.1f, 0, false, serial);
	assert(state.age == age && !state.visible);
	for (unsigned i = 0; i < 100; ++i) state.Tick(.1f, 0, true, 0);
	assert(state.age == age);
	state.Reset();
	assert(state.serial != serial && !state.current.horse && !state.count);
	assert(!state.Tick(.1f, 0, true, serial).horse);

	for (unsigned point = 1; point <= 100; ++point)
		state.Record(2, {point - 1, point, false, Unfamiliar}, true, point*kSecond, Full, true);
	assert(state.count == 1 && state.pending[0].before == 0 && state.pending[0].after == 100);
	for (unsigned point = 101; point <= 120; ++point)
		state.Record(2, {point - 1, point, false, Unfamiliar}, true, point*kSecond, Full, true);
	assert(state.count == 1 && state.pending[0].after == 120);
	state.Tick(.1f, 120*kSecond, true, 0);
	assert(state.Tick(.1f, 120*kSecond, true, state.serial).travel);
	for (unsigned i = 0; i < 40; ++i) state.Tick(.1f, 120*kSecond, true, state.serial);
	assert(!state.current.horse);
	assert(!state.Record(2, {120, 220, false, Unfamiliar}, true, 170*kSecond, Full, true));
	assert(state.Record(2, {220, 221, false, Unfamiliar}, true, 210*kSecond, Full, true));
	assert(state.pending[0].before == 120 && state.pending[0].after == 221);
	state.Forget(2);
	assert(!state.count);

	state.Reset();
	state.Record(1, {2000, 2100, false, Familiar}, false, 0, Full, true);
	state.Record(2, {4900, 5000, true, Trusted}, false, 0, Full, true);
	state.Record(2, {5000, 5100, false, Trusted}, false, 0, Full, true);
	assert(state.count == 2 && state.pending[1].before == 4900 && state.pending[1].after == 5100);
	state.Tick(.1f, 0, true, 0);
	assert(state.current.horse == 2 && state.current.milestone && state.current.stage == Trusted);
	state.Forget(2);
	state.Tick(.1f, 0, true, 0);
	assert(state.current.horse == 1 && !state.current.milestone);
	state.Tick(.1f, 31*kSecond, true, 0);
	assert(!state.current.horse && !state.visible);

	state.Reset();
	for (unsigned id = 1; id <= 4; ++id) state.Record(id, {0, 100, false, Unfamiliar}, false, 0, Full, true);
	state.Record(5, {4900, 5000, true, Trusted}, false, 0, Full, true);
	assert(state.count == 4);
	state.Tick(.1f, 31*kSecond, true, 0);
	assert(state.current.horse == 5 && state.count == 0);
	state.Tick(.1f, 181*kSecond, true, 0);
	assert(!state.current.horse);
	state.Reset();
	for (unsigned id = 1; id <= 4; ++id) state.Record(id, {4900, 5000, true, Trusted}, false, 0, Full, true);
	assert(!state.Record(5, {0, 100, false, Unfamiliar}, false, 0, Full, true));
	assert(state.count == 4);
	state.Reset();
	assert(!state.Record(1, {4900, 5000, true, Trusted}, false, 0, Milestones, false));
	assert(state.Record(1, {4900, 5000, true, Trusted}, false, 0, Full, false));
	assert(!state.pending[0].milestone);
	state.Tick(NAN, 0, true, 0);
	assert(!state.visible);
	assert(Progress(2000, Familiar) == .25f && Progress(2100, Familiar) == .275f);
	assert(Progress(10000, Close) == 1 && Progress(4900, Trusted) == 0);
	puts("affinity feedback policy: pause/render receipts, one-shot sound, travel cadence, coalescing, identity, priority, bounds, expiry and reset passed");
}

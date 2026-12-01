#include "../dynamics/CyclePolicy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace CyclePolicy;

static Decision Tick(Machine& machine, const Signals& input, const Available& have, float dt, bool seen = true)
{
	Advance(machine, dt);
	return Step(machine, input, dt, have, seen);
}

int main()
{
	Available have;
	have.group[kGIdle] = have.group[kGRideSlow] = have.group[kGSprint] = true;
	have.group[kGKickL] = have.group[kGKickR] = true;
	for (float dt : {.01f, 1.0f / 30, 1.0f / 60, 1.0f / 144}) {
		Machine machine;
		Signals input;
		assert(Tick(machine, input, have, dt).state == kSIdle);
		input.speedMS = .5f;
		assert(!Tick(machine, input, have, dt).request);
		input.speedMS = 1;
		auto first = Tick(machine, input, have, dt);
		assert(first.request && first.state == kSRide && first.group == kGRideSlow);
		for (unsigned i = 0; i < 1000; ++i) {
			input.speedMS = 1 + i * .03f;
			input.steer = i % 2 ? -1 : 1;
			input.topSpeedMS = 10;
			assert(!Tick(machine, input, have, dt).request);
		}
		input.sprint = true;
		unsigned requests = 0;
		for (float time = 0; time < .6f; time += dt) requests += Tick(machine, input, have, dt).request;
		assert(requests == 1 && machine.state == kSSprint);
		input.sprint = false;
		assert(Tick(machine, input, have, dt).state == kSRide);
		input.pedalling = false;
		assert(!Tick(machine, input, have, dt).request);
		requests = 0;
		for (float time = 0; time < .6f; time += dt) requests += Tick(machine, input, have, dt).request;
		assert(requests == 1 && machine.state == kSCoast);
		input.pedalling = true;
		assert(Tick(machine, input, have, dt).state == kSRide);
		input.brake = true;
		for (float time = 0; time < .3f; time += dt) Tick(machine, input, have, dt);
		assert(machine.state == kSCoast);
		input.speedMS = .2f;
		auto stop = Tick(machine, input, have, dt);
		assert(stop.state == kSIdle && stop.group == kGIdle);
		input.speedMS = 5;
		assert(Tick(machine, input, have, dt).state == kSCoast);
		input.brake = false;
		Tick(machine, input, have, dt);
		input.airborne = true;
		for (float time = 0; time < .3f; time += dt) Tick(machine, input, have, dt);
		assert(machine.state == kSCoast);
		input.airborne = false;
		assert(Tick(machine, input, have, dt).state == kSRide);
	}
	for (auto side : {kSKickL, kSKickR}) {
		Machine machine;
		Signals input;
		input.speedMS = 6;
		Request(machine, side, side == kSKickL ? kGKickL : kGKickR);
		Tick(machine, input, have, 1.0f);
		assert(machine.state == side);
		assert(Tick(machine, input, have, .3f).state == kSRide);
		Request(machine, side, kGKickL);
		input.airborne = true;
		assert(Tick(machine, input, have, .01f).state == kSCoast);
		input.airborne = false;
		Request(machine, side, kGKickL);
		Tick(machine, input, have, 2, false);
		assert(machine.state == side);
		assert(Tick(machine, input, have, .2f, false).state == kSRide);
	}
	Machine machine;
	Signals input;
	input.speedMS = 7;
	input.sprint = true;
	have.group[kGSprint] = false;
	for (unsigned i = 0; i < 100; ++i) Tick(machine, input, have, .01f);
	assert(machine.state == kSRide);
	float time = machine.stateTime;
	Advance(machine, NAN);
	assert(machine.stateTime == time && !Step(machine, input, NAN, have, true).request);
	have.group[kGSprint] = true;
	for (float dt : {1.0f / 30, 1.0f / 60, 1.0f / 144}) {
		Machine rider;
		Signals up;
		up.standing = true;
		assert(Tick(rider, up, have, dt).state == kSIdle);
		up.speedMS = 2;
		auto rise = Tick(rider, up, have, dt);
		assert(rise.request && rise.state == kSSprint && rise.group == kGSprint);
		for (float t = 0; t < 2; t += dt) {
			assert(!Tick(rider, up, have, dt).request);
			Stand(rider, up, dt);
		}
		assert(rider.stand == 0);
		up.speedMS = (kStandFromMS + kStandFullMS) / 2;
		for (float t = 0; t < 3; t += dt) Stand(rider, up, dt);
		assert(rider.stand > .49f && rider.stand < .51f);
		up.speedMS = 5;
		for (float t = 0; t < 2; t += dt) {
			assert(!Tick(rider, up, have, dt).request);
			Stand(rider, up, dt);
		}
		assert(rider.stand > .99f && rider.stand <= 1);
		up.speedMS = NAN;
		for (float t = 0; t < 2; t += dt) Stand(rider, up, dt);
		assert(rider.stand < .01f && rider.stand >= 0);
		up.speedMS = 5;
		for (float t = 0; t < 2; t += dt) Stand(rider, up, dt);
		up.pedalling = false;
		unsigned coasts = 0;
		for (float t = 0; t < 1; t += dt) {
			auto step = Tick(rider, up, have, dt);
			if (step.request) {
				assert(step.state == kSCoast && step.group == kGSprint);
				coasts++;
			}
			Stand(rider, up, dt);
		}
		assert(coasts == 1 && rider.stand > .99f);
		up.pedalling = true;
		assert(Tick(rider, up, have, dt).state == kSSprint);
		Request(rider, kSKickL, kGKickL);
		for (float t = 0; t < .5f; t += dt) Stand(rider, up, dt);
		assert(rider.stand > .99f);
		up.speedMS = .1f;
		Clear(rider);
		assert(Tick(rider, up, have, dt).state == kSIdle);
		for (float t = 0; t < 2; t += dt) Stand(rider, up, dt);
		assert(rider.stand < .01f && rider.stand >= 0);
		float held = rider.stand;
		Stand(rider, up, NAN);
		Stand(rider, up, -1);
		assert(rider.stand == held);
		Machine sitter;
		Signals seated;
		seated.speedMS = 3;
		assert(Tick(sitter, seated, have, dt).state == kSRide);
		seated.sprint = true;
		for (float t = 0; t < 1; t += dt) {
			Tick(sitter, seated, have, dt);
			Stand(sitter, seated, dt);
		}
		assert(sitter.state == kSSprint && sitter.stand == 0);
	}
	puts("PASS seated speed/steer continuity, sprint debounce, coasting/resume/braking/airborne, stop hysteresis, kick timing and a standing profile's rise at 30/60/100/144 Hz");
}

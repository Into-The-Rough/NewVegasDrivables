#include "../dynamics/HoverBikeHop.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace HoverBikeHop;

static void Arm(State& state, float dt)
{
	for (float time = 0; time < .3f; time += dt)
		Update(state, false, true, true, dt, kHangSeconds, true);
}

static void Fall(State& state, float dt)
{
	Arm(state, dt);
	Update(state, true, true, true, dt, kHangSeconds, true);
	for (float time = 0; time < 1.3f; time += dt)
		Update(state, false, true, false, dt, kHangSeconds, false);
	assert(state.elapsed > kRiseSeconds + kHangSeconds);
}

int main()
{
	for (float hz : {30.f, 60.f, 75.f, 144.f}) {
		float dt = 1 / hz;
		State state;
		Fall(state, dt);
		Update(state, true, true, false, dt, kHangSeconds, NearLanding(true, 60, 32, -2));
		for (float time = dt; time < .10f; time += dt)
			Update(state, false, true, false, dt, kHangSeconds, NearLanding(true, 48, 32, -1.2f));
		Update(state, false, true, Settled(true, 36, 32, -.5f), dt,
			kHangSeconds, NearLanding(true, 36, 32, -.5f));
		assert(state.elapsed == 0 && state.buffered == 0 && Thrusting(state));
		for (float time = 0; time < 5; time += dt)
			Update(state, true, true, true, dt, kHangSeconds, true);
		assert(state.elapsed < 0);
		std::printf("PASS %.0f Hz fresh near-landing tap launches once on supported catch\n", hz);
	}
	for (int failure = 0; failure < 6; ++failure) {
		State state;
		Fall(state, .01f);
		Update(state, true, true, false, .01f, kHangSeconds, failure != 0);
		if (failure == 1) Update(state, false, true, false, .01f, kHangSeconds, false);
		if (failure == 2) for (int i = 0; i < 20; ++i) Update(state, false, true, false, .01f, kHangSeconds, true);
		if (failure == 3) Update(state, true, false, false, .01f, kHangSeconds, true);
		if (failure == 4) Update(state, true, true, false, 1, kHangSeconds, true);
		if (failure == 5) Update(state, true, true, false, std::numeric_limits<float>::quiet_NaN(), kHangSeconds, true);
		Update(state, state.held, true, true, .01f, kHangSeconds, true);
		assert(state.elapsed != 0 && state.buffered == 0);
	}
	State mounted;
	for (int i = 0; i < 200; ++i) Update(mounted, true, true, i > 100, .01f, kHangSeconds, true);
	assert(mounted.elapsed < 0);
	State climbing;
	Arm(climbing, .01f);
	Update(climbing, true, true, true, .01f, kHangSeconds, true);
	Update(climbing, false, true, false, .01f, kHangSeconds, true);
	Update(climbing, true, true, false, .01f, kHangSeconds, true);
	assert(climbing.buffered == 0);
	assert(!NearLanding(false, 32, 32, 0));
	assert(!NearLanding(true, 100, 32, -1));
	assert(!NearLanding(true, 32, 32, -10));
	assert(!NearLanding(true, 32, 32, 1));
	assert(!NearLanding(true, std::numeric_limits<float>::quiet_NaN(), 32, 0));
	puts("PASS stale/expired/early presses, ascent, mount-held, engine cutoff, long and invalid frames cannot queue a hop");
}

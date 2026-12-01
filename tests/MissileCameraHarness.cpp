#include "camera/MissileCameraPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace MissileCameraPolicy;

static void FollowAndImpact(float dt)
{
	State state;
	for (float roll : { 0.0f, .01f, .49f, .5f, .99f, std::nextafter(1.0f, 0.0f) }) {
		assert(!Select(state, 0, roll));
		assert(Select(state, 1, roll));
		assert(Select(state, .5f, roll) == (roll < .5f));
	}
	assert(!Select(state, std::numeric_limits<float>::quiet_NaN(), 0));
	assert(!Select(state, 1, std::numeric_limits<float>::quiet_NaN()));
	assert(!Select(state, 1, 1));
	assert(!Select(state, 1, -1));
	for (Phase phase : { kFollow, kImpact, kReturn }) {
		state.phase = phase;
		assert(!Select(state, 1, 0));
	}
	Start(state);
	float previous = 0;
	for (int i = 0; i < int(0.5f / dt); ++i) {
		Step(state, dt, true, false);
		assert(state.phase == kFollow);
		assert(state.weight >= previous && state.weight <= 1);
		previous = state.weight;
	}
	assert(state.weight == 1);
	Step(state, dt, false, true);
	assert(state.phase == kImpact && state.weight == 1);
	float elapsed = 0;
	while (state.phase != kOff && elapsed < 1) {
		previous = state.weight;
		Step(state, dt, false, false);
		assert(state.weight <= previous && state.weight >= 0);
		elapsed += dt;
	}
	assert(state.phase == kOff);
	assert(elapsed >= kImpactTime + kReturnTime - dt);
	assert(elapsed <= kImpactTime + kReturnTime + dt * 3);
}

int main()
{
	for (float dt : { 1.0f / 30, 1.0f / 60, 1.0f / 120 }) FollowAndImpact(dt);
	State state;
	Start(state);
	Step(state, 0.03f, true, false);
	float interrupted = state.weight;
	Return(state);
	assert(state.phase == kReturn && state.weight == interrupted);
	Step(state, 0.05f, false, false);
	assert(state.weight < interrupted);
	float returning = state.weight;
	Return(state);
	assert(state.weight == returning && state.time == 0.05f);
	Start(state);
	Return(state);
	assert(state.phase == kOff);
	Start(state);
	Step(state, 0.1f, true, false);
	Step(state, 0.01f, false, false);
	assert(state.phase == kReturn);
	Start(state);
	for (int i = 0; i < 220; ++i) Step(state, 0.1f, true, false);
	assert(state.phase == kOff);
	for (float invalid : { 0.0f, -0.1f, 0.21f,
		std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() }) {
		Start(state);
		Step(state, invalid, true, false);
		assert(state.phase == kOff && state.weight == 0);
	}
	std::puts("missile camera policy: passed");
}

#include "../drivables/ExhaustPresentation.h"

#include <cassert>
#include <cstdio>

using namespace Drivables::ExhaustPresentation;

static Output Step(State& state, bool on, float throttle, float reverse,
	float speed, float health, float dt = 0.1f, float rpm = -1.0f,
	bool sooty = false)
{
	Input input;
	input.dt = dt;
	input.rpm = rpm >= 0 ? rpm : throttle || reverse ? 4200.0f : 800.0f;
	input.throttle = throttle;
	input.reverse = reverse;
	input.speed = speed;
	input.topSpeed = 50.0f;
	input.healthFraction = health;
	input.engineOn = on;
	input.sooty = sooty;
	return Update(state, input);
}

int main()
{
	State state;
	Output off = Step(state, false, 0, 0, 0, 1);
	assert(off.smokeScale == 0 && off.heatScale == 0.001f);

	Output start = Step(state, true, 0, 0, 0, 1);
	assert(start.smokeScale > 1.8f);
	assert(start.heatScale >= 0.08f);

	Output settled;
	for (int i = 0; i < 40; i++) settled = Step(state, true, 0, 0, 0, 1);
	assert(settled.smokeScale < start.smokeScale);
	assert(settled.smokeScale >= 0.38f && settled.smokeScale <= 0.62f);
	assert(settled.heatScale > start.heatScale);

	Output reverseLoad = Step(state, true, 0, 1, 0, 1);
	assert(reverseLoad.heatScale > settled.heatScale);
	assert(reverseLoad.smokeScale > 1.9f);
	Output heldPuff;
	for (int i = 0; i < 6; i++) heldPuff = Step(state, true, 0, 1, 0, 1);
	assert(heldPuff.smokeScale > 0.9f);
	Output clearedPuff;
	for (int i = 0; i < 6; i++) clearedPuff = Step(state, true, 0, 1, 0, 1);
	assert(clearedPuff.smokeScale < 0.1f);

	State gentleState;
	Step(gentleState, true, 0, 0, 0, 1);
	for (int i = 0; i < 40; i++) Step(gentleState, true, 0, 0, 0, 1);
	Output gentle;
	for (int i = 1; i <= 5; i++)
		gentle = Step(gentleState, true, i * 0.2f, 0, 0, 1);
	assert(gentle.smokeScale < 0.1f);

	State limiterState;
	Step(limiterState, true, 0, 0, 0, 1);
	for (int i = 0; i < 40; i++) Step(limiterState, true, 0, 0, 0, 1);
	Output unloadedRedline = Step(limiterState, true, 0.2f, 0, 0, 1,
		0.1f, 6300.0f);
	assert(unloadedRedline.smokeScale < 0.5f);
	for (int i = 2; i <= 5; i++)
		Step(limiterState, true, i * 0.2f, 0, 0, 1, 0.1f, 4200.0f);
	for (int i = 0; i < 12; i++)
		Step(limiterState, true, 1, 0, 0, 1, 0.1f, 4200.0f);
	Output limiter;
	for (int i = 0; i < 3; i++)
		limiter = Step(limiterState, true, 1, 0, 0, 1, 0.1f, 6300.0f);
	assert(limiter.smokeScale > 0.7f);
	for (int i = 0; i < 4; i++)
		limiter = Step(limiterState, true, 1, 0, 0, 1, 0.1f, 6300.0f);
	assert(limiter.smokeScale < 0.2f);

	State cruiseState;
	Step(cruiseState, true, 0, 0, 0, 1);
	for (int i = 0; i < 40; i++) Step(cruiseState, true, 0, 0, 0, 1);
	Output stationary = Step(cruiseState, true, 0, 0, 0, 1);
	Output moving = Step(cruiseState, true, 0, 0, 50, 1);
	assert(moving.smokeScale < stationary.smokeScale);

	State damageState;
	Step(damageState, true, 0, 0, 0, 1);
	for (int i = 0; i < 40; i++) Step(damageState, true, 0, 0, 0, 1);
	Output healthy = Step(damageState, true, 0, 0, 0, 1);
	Output damaged = Step(damageState, true, 0, 0, 0, 0.1f);
	assert(damaged.smokeScale > healthy.smokeScale);

	State sootState;
	Step(sootState, true, 0, 0, 0, 1, 0.1f, 800.0f, true);
	Output sootIdle;
	for (int i = 0; i < 40; i++)
		sootIdle = Step(sootState, true, 0, 0, 0, 1, 0.1f, 800.0f, true);
	assert(sootIdle.smokeScale >= 0.48f && sootIdle.smokeScale <= 0.82f);
	Output sootPuff = Step(sootState, true, 1, 0, 0, 1,
		0.1f, 4200.0f, true);
	assert(sootPuff.smokeScale > 1.3f && sootPuff.smokeScale <= 1.7f);

	Output stopped = Step(state, false, 1, 0, 0, 0);
	assert(stopped.smokeScale == 0 && stopped.heatScale == 0.001f);
	assert(!state.wasOn && state.startPulse == 0 && state.loadTransient == 0
		&& state.loadHold == 0 && state.limiterPuff == 0
		&& state.limiterTimer == 0 && !state.wasRedlining);
	std::puts("exhaust presentation passed");
	return 0;
}

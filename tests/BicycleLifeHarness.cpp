#include "../dynamics/BicycleLife.h"
#include <cassert>
#include <cstdio>
#include <algorithm>
#include <vector>
#include <limits>

static void Responses()
{
	using namespace BicycleLife;
	float referenceBrake = 0, referenceBump = 0, referenceArea = 0;
	for (int fps : {30, 60, 144}) {
		Response state;
		Input input;
		input.dt = 1.0f / fps;
		input.ownsPose = input.grounded = input.roadContact = true;
		input.speed = 8;
		input.vertical = 1.5f;
		input.brake = 1;
		for (int frame = 0; frame < fps; ++frame) StepResponse(state, input);
		assert(state.braking == 0 && state.bump == 0);
		input.vertical = 0;
		StepResponse(state, input);
		float peakBrake = 0, peakBump = 0, area = 0;
		for (int frame = 1; frame <= fps * 6; ++frame) {
			float time = float(frame) / fps;
			input.speed = time < 1 ? 8 : std::fmax(0, 8 - 4 * (time - 1));
			input.vertical = time > 1 && time < 1.24f ? .8f * std::sin((time - 1) * kTau / .48f) : 0;
			StepResponse(state, input);
			assert(state.braking >= 0 && state.braking <= 1 && state.bump >= 0 && state.bump <= 1);
			peakBrake = std::fmax(peakBrake, state.braking);
			peakBump = std::fmax(peakBump, state.bump);
			area += state.bump * input.dt;
		}
		assert(peakBrake > .65f && peakBrake < .68f && peakBump > .3f);
		assert(state.braking < .001f && state.bump < .00001f);
		if (fps == 30) {
			referenceBrake = peakBrake;
			referenceBump = peakBump;
			referenceArea = area;
		} else {
			assert(std::fabs(peakBrake - referenceBrake) < .015f);
			assert(std::fabs(peakBump - referenceBump) < .04f);
			assert(std::fabs(area - referenceArea) < .02f);
		}
		std::printf("road response %d Hz: brake %.4f bump %.4f impulse area %.4f\n", fps, peakBrake, peakBump, area);
	}
	Input input;
	input.dt = 1.f / 60;
	input.speed = 8;
	input.grounded = input.ownsPose = input.roadContact = true;
	Response neutral;
	StepResponse(neutral, input);
	for (int i = 0; i < 60; ++i) {
		input.speed -= .05f;
		StepResponse(neutral, input);
	}
	assert(neutral.braking == 0);
	Response gentle, hard;
	for (int frame = 0; frame <= 60; ++frame) {
		input.brake = 1;
		input.speed = 8 - 2 * frame * input.dt;
		StepResponse(gentle, input);
		input.speed = 8 - 6 * frame * input.dt;
		StepResponse(hard, input);
	}
	assert(gentle.braking > .3f && hard.braking > gentle.braking * 2.8f);
	Response irregular;
	input.speed = 8;
	StepResponse(irregular, input);
	float time = 0, peak = 0, area = 0;
	for (unsigned frame = 0; time < 6; ++frame) {
		input.dt = frame % 2 ? 1.f / 35 : 1.f / 120;
		time += input.dt;
		input.speed = time < 1 ? 8 : std::fmax(0, 8 - 4 * (time - 1));
		input.vertical = time > 1 && time < 1.24f ? .8f * std::sin((time - 1) * kTau / .48f) : 0;
		StepResponse(irregular, input);
		peak = std::fmax(peak, irregular.bump);
		area += irregular.bump * input.dt;
	}
	assert(std::fabs(peak - referenceBump) < .04f && std::fabs(area - referenceArea) < .02f);
	input.dt = 1.f / 60;
	for (int mode = 0; mode < 5; ++mode) {
		Response state;
		input.speed = 5;
		input.vertical = 0;
		input.brake = 1;
		input.roadContact = input.grounded = input.ownsPose = true;
		StepResponse(state, input);
		input.roadContact = mode != 0;
		input.grounded = mode != 1;
		input.ownsPose = mode != 2;
		input.speed = mode == 3 ? 30 : 4.9f;
		input.vertical = mode == 4 ? 10 : .5f;
		StepResponse(state, input);
		assert(state.braking == 0 && state.bump == 0);
	}
	for (float invalid : {0.f, -.01f, .5f, std::numeric_limits<float>::quiet_NaN()}) {
		Response state;
		state.braking = state.bump = state.impact = 1;
		state.sampled = true;
		input.dt = invalid;
		StepResponse(state, input);
		assert(!state.sampled && state.braking == 0 && state.bump == 0);
		input.dt = 1.f / 60;
		StepResponse(state, input);
		assert(state.braking == 0 && state.bump == 0);
	}
	for (unsigned field = 0; field < 3; ++field) {
		Response state;
		Input corrupt = input;
		float& value = field == 0 ? corrupt.speed : field == 1 ? corrupt.vertical
															   : corrupt.brake;
		value = std::numeric_limits<float>::infinity();
		StepResponse(state, corrupt);
		assert(!state.sampled && state.braking == 0 && state.bump == 0);
	}
	input.speed = 0;
	input.vertical = 0;
	Response parked;
	StepResponse(parked, input);
	input.vertical = 1;
	StepResponse(parked, input);
	assert(parked.bump == 0);
	input.speed = 5;
	input.vertical = 0;
	Response rough;
	for (int i = 0; i < 1200; ++i) {
		input.vertical = i % 4 < 2 ? 1 : -1;
		StepResponse(rough, input);
		assert(rough.bump >= 0 && rough.bump <= 1);
	}
	input.ownsPose = false;
	StepResponse(rough, input);
	assert(!rough.sampled && rough.bump == 0 && rough.braking == 0);
	std::puts("PASS observed braking, stop recovery, real bump pulses, steady-grade neutrality, bounds and motion-history guards");
}

static BicycleLife::State Ride(int fps, float seconds, bool sprint)
{
	BicycleLife::State state;
	BicycleLife::Input input;
	input.dt = 1.0f / fps;
	input.throttle = 1;
	input.cadence = 90;
	input.speed = 6;
	input.sprint = sprint;
	input.grounded = input.ownsPose = true;
	for (int i = 0; i < int(seconds * fps); ++i) BicycleLife::Step(state, input);
	return state;
}

int main()
{
	Responses();
	auto hard = Ride(60, 20, true), easy = Ride(60, 20, false);
	assert(hard.effort > .95f && easy.effort < .45f && easy.effort > .4f);
	assert(std::fabs(Ride(30, 20, true).effort - hard.effort) < .0001f);
	assert(std::fabs(Ride(120, 20, true).effort - hard.effort) < .0001f);
	BicycleLife::Input input;
	input.dt = 1.0f / 60;
	input.grounded = input.ownsPose = true;
	int breaths = 0;
	for (int i = 0; i < 60 * 30; ++i) {
		BicycleLife::Step(hard, input);
		breaths += hard.exhale;
	}
	assert(hard.effort < .1f && breaths > 0);
	BicycleLife::State fresh;
	input.speed = 12;
	input.roll = .4f;
	input.steer = 1;
	for (int i = 0; i < 60 * 120; ++i) {
		BicycleLife::Step(fresh, input);
		assert(!fresh.exhale && fresh.effort == 0 && fresh.sway == 0);
	}
	input.speed = 0;
	input.steer = 0;
	BicycleLife::State left, right;
	for (int i = 0; i < 300; ++i) {
		input.roll = .2f; BicycleLife::Step(left, input);
		input.roll = -.2f; BicycleLife::Step(right, input);
	}
	assert(left.sway < 0 && right.sway > 0 && std::fabs(left.sway + right.sway) < .00001f);
	input.footDown = 1;
	for (int i = 0; i < 300; ++i) BicycleLife::Step(left, input);
	assert(std::fabs(left.sway) < .00001f);
	input.ownsPose = false;
	BicycleLife::Step(right, input);
	assert(right.sway == 0 && right.chest == 0 && right.head == 0);
	input.ownsPose = true;
	input.footDown = 0;
	input.speed = 1;
	right = BicycleLife::State();
	float previous = right.sway;
	for (int i = 0; i < 60 * 180; ++i) {
		BicycleLife::Step(right, input);
		assert(std::fabs(right.sway - previous) < .003f);
		previous = right.sway;
	}
	input.dt = 0;
	BicycleLife::Step(right, input);
	assert(previous == right.sway && !right.exhale);
	std::vector<float> reference;
	for (int fps : {30, 60, 144}) {
		BicycleLife::State rider;
		BicycleLife::Input coast;
		coast.dt = 1.0f / fps;
		coast.speed = 5;
		coast.identity = 0x123456;
		coast.grounded = coast.ownsPose = true;
		float maximum = 0, elbowMin = 1, elbowMax = -1, last = 0;
		for (int frame = 0; frame < fps * 180; ++frame) {
			BicycleLife::Step(rider, coast);
			assert(std::fabs(rider.look) < .15f && std::fabs(rider.headRoll) < .02f);
			assert(std::fabs(rider.look - last) / coast.dt < .3f);
			assert(std::fabs(rider.elbowL) <= 1 && std::fabs(rider.elbowR) <= 1);
			maximum = std::max(maximum, std::fabs(rider.look));
			elbowMin = std::min(elbowMin, rider.elbowL);
			elbowMax = std::max(elbowMax, rider.elbowL);
			last = rider.look;
			if ((frame + 1) % fps == 0) {
				if (fps == 30) reference.push_back(last);
				else assert(std::fabs(last - reference[(frame + 1) / fps - 1]) < .008f);
			}
		}
		assert(maximum > .12f && elbowMax - elbowMin > 1.2f);
		coast.ownsPose = false;
		BicycleLife::Step(rider, coast);
		assert(rider.look == 0 && rider.headRoll == 0 && rider.elbowL == 0 && rider.elbowR == 0);
		coast.ownsPose = true;
		for (int frame = 0; frame < fps * 2; ++frame) {
			BicycleLife::Step(rider, coast);
			assert(rider.look == 0);
		}
		coast.grounded = false;
		for (int frame = 0; frame < fps * 3; ++frame) BicycleLife::Step(rider, coast);
		assert(std::fabs(rider.chest) < .00001f && std::fabs(rider.elbowL) < .00001f);
	}
	BicycleLife::State first, second;
	input.speed = 5;
	input.dt = 1.0f / 60;
	input.grounded = input.ownsPose = true;
	float separation = 0;
	for (int frame = 0; frame < 60 * 40; ++frame) {
		input.identity = 100;
		BicycleLife::Step(first, input);
		input.identity = 101;
		BicycleLife::Step(second, input);
		separation = std::max(separation, std::fabs(first.look - second.look));
	}
	assert(separation > .08f);
	std::puts("PASS bicycle effort/recovery, 30/60/144 Hz attention, bounded head/elbow motion, independent riders, air/ownership suppression and planted foot");
}

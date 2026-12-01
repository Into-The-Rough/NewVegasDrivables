#include "../audio/BicycleAudioState.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool okay, const char* name)
{
	printf("%s %s\n", okay ? "PASS" : "FAIL", name);
	if (!okay) failures++;
}

int main()
{
	BicycleAudio::State state;
	BicycleAudio::Input input;
	input.dt = 1.0f / 60.0f;
	input.throttle = 1.0f;
	auto first = BicycleAudio::Step(state, input);
	auto held = BicycleAudio::Step(state, input);
	Check(first.start && !held.start, "start is an edge");

	input.speed = 2.0f;
	for (int i = 0; i < 60; i++) BicycleAudio::Step(state, input);
	Check(state.motionArmed && state.rollDb > -40.0f && state.pedalDb > -30.0f,
		"pedalling arms motion and raises loops");

	input.throttle = 0;
	for (int i = 0; i < 60; i++) BicycleAudio::Step(state, input);
	Check(state.freewheelDb > -30.0f && state.pedalDb < -40.0f,
		"coasting crossfades to freewheel");

	input.brake = 1.0f;
	for (int i = 0; i < 30; i++) BicycleAudio::Step(state, input);
	Check(state.brakeDb > -25.0f, "moving brake raises drag loop");

	input.hardSlipKW = 2.0f;
	input.softSlipKW = 0;
	for (int i = 0; i < 30; i++) BicycleAudio::Step(state, input);
	Check(state.hardSkidDb > -25.0f && state.softSkidDb < -60.0f,
		"hard slip selects hard skid");

	input.hardSlipKW = 0;
	input.softSlipKW = 2.0f;
	for (int i = 0; i < 60; i++) BicycleAudio::Step(state, input);
	Check(state.softSkidDb > -25.0f && state.hardSkidDb < -60.0f,
		"soft slip selects soft skid");

	input.softSlipKW = 0;
	input.brake = 0;
	input.speed = 0;
	auto stopped = BicycleAudio::Step(state, input);
	auto quiet = BicycleAudio::Step(state, input);
	Check(stopped.stop && !quiet.stop && !state.motionArmed, "stop is an edge");

	input.speed = 3.0f;
	input.airborne = true;
	for (int i = 0; i < 120; i++) BicycleAudio::Step(state, input);
	Check(state.rollDb < -60.0f && state.freewheelDb < -60.0f,
		"flight fades grounded loops");

	input.airborne = false;
	for (int i = 0; i < 60; i++) BicycleAudio::Step(state, input);
	Check(state.rollDb > -40.0f && state.grindDb < -60.0f, "a rolling board makes no grind");
	input.grindSpeed = -4.0f;
	auto landed = BicycleAudio::Step(state, input);
	Check(landed.grindDb > -18.0f && landed.grindDb < -6.0f, "a rail scrapes from the frame the board lands on it, whichever way it runs");
	for (int i = 0; i < 120; i++) BicycleAudio::Step(state, input);
	Check(state.rollDb < -60.0f && state.freewheelDb < -60.0f, "wheels on a rail roll on nothing");
	input.grindSpeed = BicycleAudio::kGrindLoudSpeed;
	auto fast = BicycleAudio::Step(state, input);
	Check(fast.grindDb > landed.grindDb && fast.grindPitch > landed.grindPitch, "a faster grind is louder and higher");
	input.grindSpeed = 0;
	auto left = BicycleAudio::Step(state, input);
	for (int i = 0; i < 120; i++) BicycleAudio::Step(state, input);
	Check(left.grindDb < fast.grindDb && left.grindDb > -60.0f && state.grindDb < -60.0f && state.rollDb > -40.0f,
		"leaving the rail fades the scrape and the wheels roll again");
	input.grindSpeed = std::numeric_limits<float>::quiet_NaN();
	Check(BicycleAudio::Step(state, input).grindDb < -60.0f, "a bad grind speed is no grind");

	input.dt = std::numeric_limits<float>::quiet_NaN();
	input.speed = std::numeric_limits<float>::infinity();
	auto invalid = BicycleAudio::Step(state, input);
	Check(std::isfinite(invalid.rollDb) && std::isfinite(invalid.pedalPitch),
		"invalid input remains finite");

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}

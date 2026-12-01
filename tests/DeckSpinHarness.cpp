#include "../dynamics/DeckSpin.h"

#include <cstdio>
#include <initializer_list>

using namespace DeckSpin;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//seconds into a flight the key goes down
static const float kPress = 0.05f;

//a flight with a steer key pressed just after take-off and held for part of it, then the board down until it has swung
//round. returns what the landing counted
static Output Fly(State& s, float steer, float heldSeconds, float flightSeconds, float hz, float* mostSwing = nullptr)
{
	float dt = 1.0f / hz;
	Output landing;
	for (float t = 0; t < flightSeconds; t += dt) Advance(s, {t >= kPress && t < kPress + heldSeconds ? steer : 0, dt, true});
	float before = s.angle;
	for (int i = 0; i < (int)(hz * 2); i++) {
		Output out = Advance(s, {0, dt, false});
		if (out.landed) landing = out;
		if (mostSwing && std::fabs(s.angle - before) > *mostSwing) *mostSwing = std::fabs(s.angle - before);
	}
	return landing;
}

int main()
{
	Check(Halves(0) == 0 && Halves(kPi * 0.5f) == 0 && Halves(kPi - 0.5f) == 1 && Halves(kPi) == 1 && Halves(-kPi) == 1,
		"a quarter turn is no spin, a half turn a little short still counts, either way round");
	Check(Halves(2 * kPi) == 2 && Halves(3 * kPi - 0.3f) == 3 && Halves(0.0f / 0.0f) == 0, "whole and one and a half turns count their halves");
	Check(Facing(0.4f) == 0 && std::fabs(Facing(kPi + 0.1f) - 2 * kPi) < 1e-5f && std::fabs(Facing(-kPi - 0.1f) + 2 * kPi) < 1e-5f
			&& std::fabs(Facing(kPi) - 2 * kPi) < 1e-5f,
		"a board under half round swings back, one half round or more goes on round");

	for (float hz : {30.0f, 60.0f, 144.0f}) {
		{
			State s;
			//a key held for the half second a half turn takes
			Output landing = Fly(s, 1, kCommitSeconds + kPi / kRate, 0.8f, hz);
			Check(landing.landed && landing.halves == 1, "a half turn held to the right lands as one half turn");
			Check(std::fabs(std::fabs(s.angle) - kPi) < 1e-4f && s.angle == s.target && Switched(s),
				"and the board rests half round on its travel, the rider riding the other way round");
			Output back = Fly(s, -1, kCommitSeconds + kPi / kRate, 0.8f, hz);
			Check(back.halves == 1 && s.angle == 0 && !Switched(s), "a half turn back the other way rides the right way round again");
			Fly(s, 1, kCommitSeconds + kPi / kRate, 0.8f, hz);
			Fly(s, 1, kCommitSeconds + kPi / kRate, 0.8f, hz);
			Check(std::fabs(s.angle) < 1e-4f && !Switched(s), "two half turns the same way ride the right way round again");
		}
		{
			State s;
			Output landing = Fly(s, -1, 2.0f, kPress + kCommitSeconds + 2 * kPi / kRate + 0.02f, hz);
			Check(landing.halves == 2 && std::fabs(s.angle) < 1e-4f && !Switched(s), "a full turn to the left counts two halves and ends facing forward");
		}
		{
			State s;
			float most = 0;
			Output landing = Fly(s, 1, kCommitSeconds + 0.12f, 0.6f, hz, &most);
			Check(landing.landed && landing.halves == 0 && s.angle == 0 && most > 0.3f && most < 1.5f, "a short hold is no spin and swings back the short way");
		}
		{
			State s;
			Output landing = Fly(s, 1, 0.09f, 0.09f, hz);
			Check(landing.halves == 0 && s.angle == 0, "a hop shorter than the arming time never turns the board");
		}
		{
			State s;
			float most = 0;
			Output landing = Fly(s, 1, kCommitSeconds - 0.03f, 0.6f, hz, &most);
			Check(landing.landed && landing.halves == 0 && most == 0, "a tap of the key turns nothing");
		}
		{
			//the key down from the ground, as a rider steering toward a rail holds it
			State s;
			float dt = 1.0f / hz, most = 0;
			for (float t = 0; t < 0.7f; t += dt) {
				Advance(s, {1, dt, true});
				if (std::fabs(s.angle) > most) most = std::fabs(s.angle);
			}
			Check(most == 0, "a key carried up from the ground turns nothing however long it is held");
			for (float t = 0; t < 0.05f; t += dt) Advance(s, {0, dt, true});
			for (float t = 0; t < kCommitSeconds + 0.2f; t += dt) Advance(s, {1, dt, true});
			Check(s.angle < -1.0f, "let go and pressed again in the same flight it spins");
		}
		{
			State s;
			float dt = 1.0f / hz;
			for (float t = 0; t < 0.05f; t += dt) Advance(s, {0, dt, true});
			for (float t = 0; t < kCommitSeconds - 0.03f; t += dt) Advance(s, {1, dt, true});
			for (float t = 0; t < kCommitSeconds - 0.03f; t += dt) Advance(s, {-1, dt, true});
			Check(s.angle == 0, "changing keys starts the hold again");
		}
	}
	{
		State s;
		float dt = 1.0f / 60.0f;
		for (int i = 0; i < 60; i++) Advance(s, {1, dt, false});
		Check(s.angle == 0, "the steer keys on the ground never spin the drawing");
	}
	{
		//a bounce: down for two frames mid swing, then up again with the key still held
		State s;
		float dt = 1.0f / 60.0f;
		for (int i = 0; i < 3; i++) Advance(s, {0, dt, true});
		for (int i = 0; i < 36; i++) Advance(s, {1, dt, true});
		Output first = Advance(s, {1, dt, false});
		Advance(s, {1, dt, false});
		float carried = s.angle - Facing(s.target);
		for (int i = 0; i < 6; i++) Advance(s, {0, dt, true});
		Check(first.landed && std::fabs(s.angle - carried) < 1e-4f && s.origin == s.angle,
			"a swing cut short by the next flight carries on from where it stood and counts from there");
		Output second;
		for (int i = 0; i < 120; i++) {
			Output out = Advance(s, {0, dt, false});
			if (out.landed) second = out;
		}
		Check(second.landed && second.halves == 0 && std::fabs(std::fabs(s.angle) - kPi) < 1e-4f && Switched(s),
			"that second flight with no key held counts no spin and keeps the half turn the first one landed");
	}
	{
		State s;
		Advance(s, {1, 0, true});
		Advance(s, {0.0f / 0.0f, 0.016f, true});
		Advance(s, {1, 5.0f, true});
		Check(s.angle == 0 && !s.aloft, "a frozen, broken or overlong frame changes nothing");
	}

	if (failures) {
		printf("HARNESS FAIL (%d)\n", failures);
		return 1;
	}
	printf("deck spin passed\n");
	return 0;
}

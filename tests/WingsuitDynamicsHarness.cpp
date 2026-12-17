#include "dynamics/WingsuitDynamics.h"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <cmath>
#include <cstdio>

using namespace Drivables::WingsuitDynamics;

static void CheckRange(int fps, float pitch, float expectedTime, float expectedRange)
{
	Params p;
	State s;
	Launch(s, p, 0, 0, 4, -17);
	float dt = 1.0f / fps;
	float height = 30, distance = 0;
	while (height > 0 && s.flightTime < 12) {
		Step(s, p, {dt, pitch, 0, 0, height});
		assert(s.vz < 0);
		distance += s.vy * (s.vz * dt < -height ? -height / s.vz : dt);
		height += s.vz * dt;
	}
	assert(height <= 0);
	assert(std::fabs(s.flightTime - expectedTime) < 0.1f);
	assert(std::fabs(distance - expectedRange) < 1.0f);
}

static void CheckOpening(int fps, float fall, float height, float pitch, bool expectClean)
{
	Params p;
	State s;
	Launch(s, p, 0, 0, 4, -fall);
	assert(s.vz == -fall);
	float dt = 1.0f / fps;
	while (height > 0 && s.flightTime < 30) {
		float previous = s.vz;
		bool opening = s.opening > 0.0f;
		Step(s, p, {dt, pitch, 0, 0, height});
		if (opening) assert(s.vz - previous <= p.openingBrake * dt + 0.0001f);
		height += s.vz * dt;
	}
	assert(height <= 0);
	assert(CleanLanding(p, std::hypot(s.vx, s.vy), -s.vz) == expectClean);
	if (!expectClean) assert(-s.vz > p.safeLandSink);
}

int main()
{
	Params p;
	State s;

	for (int fps : {30, 60, 120}) {
		for (float pitch : {0.0f, 1.0f}) {
			for (float sink : {15.0f, 30.0f, 50.0f}) {
				CheckOpening(fps, sink, 1.5f, pitch, false);
				CheckOpening(fps, sink, 3.5f, pitch, false);
				CheckOpening(fps, sink, 90.0f, pitch, true);
			}
		}
		CheckRange(fps, 0, 5.52f, 166);
		CheckRange(fps, -1, 1.99f, 91);
		CheckRange(fps, 1, 7.77f, 165.6f);
	}

	//1. Cliff drop launch converts vertical fall into crisp forward glide
	Launch(s, p, 0.0f, 0.0f, 2.0f, -22.0f);
	assert(s.active);
	assert(s.airspeed > 32.0f && s.airspeed <= p.maxSpeed);
	assert(s.vz == -22.0f && s.opening > 0.0f);

	//2. Neutral cruise settles cleanly around trimSpeed (~30 m/s) with ~6.2:1 glide ratio and zero jitter
	for (int i = 0; i < 300; ++i) {
		Input in{1.0f / 60.0f, 0.0f, 0.0f, 0.0f, 80.0f};
		Step(s, p, in);
	}
	float horiz = std::hypot(s.vx, s.vy);
	float ld = horiz / (-s.vz);
	assert(std::fabs(s.airspeed - p.trimSpeed) < 0.8f);
	assert(ld > 6.1f && ld < 6.3f);

	//3. Sustained dive (W -> pitchIn = -1) builds kinetic energy past 48 m/s
	for (int i = 0; i < 240; ++i) {
		Input in{1.0f / 60.0f, -1.0f, 0.0f, 0.0f, 120.0f};
		Step(s, p, in);
	}
	assert(s.airspeed > 48.0f && std::fabs(s.vz + 15.0f) < 0.1f);

	//4. Energy-trade swoop: pulling back (S -> pitchIn = +1) from a dive converts speed into real climb (vz > 0)
	float peakVz = -100.0f;
	for (int i = 0; i < 90; ++i) {
		Input in{1.0f / 60.0f, 1.0f, 0.0f, 0.0f, 8.0f};
		Step(s, p, in);
		if (s.vz > peakVz) peakVz = s.vz;
	}
	assert(peakVz > 1.5f);

	//5. Sustained pull-back settles smoothly at minSpeed with zero jitter
	float prevVz = s.vz, maxDvz = 0.0f;
	for (int i = 0; i < 300; ++i) {
		Input in{1.0f / 60.0f, 1.0f, 0.0f, 0.0f, 50.0f};
		Step(s, p, in);
		if (i > 120) {
			float dv = std::fabs(s.vz - prevVz);
			if (dv > maxDvz) maxDvz = dv;
		}
		prevVz = s.vz;
	}
	assert(s.airspeed >= p.minSpeed - 0.1f && s.airspeed <= p.minSpeed + 1.0f);
	assert(maxDvz < 0.05f);

	//6. Banked turning: +rollIn (D / right) increases heading clockwise; -rollIn (A / left) decreases heading
	Launch(s, p, 0.0f, 0.0f, 30.0f, -8.0f);
	for (int i = 0; i < 60; ++i) Step(s, p, {1.0f / 60.0f, 0.0f, 1.0f, 0.0f, 50.0f});
	assert(s.bank > 0.5f && s.heading > 0.35f);
	Launch(s, p, 0.0f, 0.0f, 30.0f, -8.0f);
	for (int i = 0; i < 60; ++i) Step(s, p, {1.0f / 60.0f, 0.0f, -1.0f, 0.0f, 50.0f});
	assert(s.bank < -0.5f && s.heading < -0.35f);

	//7. Proximity adrenaline factor activates when skimming low at high speed
	Launch(s, p, 0.0f, 0.0f, 40.0f, -8.0f);
	Step(s, p, {1.0f / 60.0f, 0.0f, 0.0f, 0.0f, 4.0f});
	assert(s.proximity > 0.4f);

	//8. Deploy gate blocks flat-ground double jumps and low curbs, allows real cliff/tower/aircraft drops
	assert(!CanDeploy(0.35f, -2.0f, 1.2f));
	assert(!CanDeploy(0.60f, -6.0f, 1.0f));
	assert(!CanDeploy(0.1f, -4.0f, 2.0f));
	assert(!CanDeploy(0.25f, -0.1f, 2.0f));
	assert(!CanDeploy(0.25f, -2.0f, 1.4f));
	assert(CanDeploy(0.25f, -2.0f, 1.6f));
	assert(CanDeploy(0.18f, -1.0f, 1.5f));
	assert(CanDeploy(0.85f, -7.0f, 2.0f));
	assert(!CanDeploy(0.25f, -2.0f, -1.0f));
	assert(!CanDeploy(0.85f, -8.0f, NAN));
	assert(!CanDeploy(0.85f, 1.5f, 20.0f));
	assert(CanDeploy(0.85f, -8.0f, 12.0f));
	assert(CanDeploy(0.85f, -8.0f, -1.0f));

	//9. Clean landing vs hard slam classification
	for (int fps : {30, 60, 120}) {
		float dt = 1.0f / fps;
		FlightProgress progress;
		for (int i = 0; i < fps; ++i) assert(!progress.Blocked(i * 700.0f / fps, 0, 12, dt, 33, 4));
		for (int i = 0; i < fps / 8; ++i) assert(!progress.Blocked(700, 0, 12, dt, 33, 4));
		assert(!progress.Blocked(710, 0, 12, dt, 33, 4));
		bool stopped = false;
		for (int i = 0; i < fps / 4; ++i)
			stopped = progress.Blocked(710, 0, 12, dt, i ? 18 : 50, i ? 0 : 14);
		assert(stopped && progress.contactSpeed == 50 && progress.contactSink == 14);
		assert(!CleanLanding(p, progress.contactSpeed, progress.contactSink));
		assert(!progress.Blocked(710, 0, 22, dt, 10, 0));

		for (int i = 0; i < fps / 4; ++i)
			stopped = progress.Blocked(710, 0, 22, dt, 20, 3);
		assert(stopped && CleanLanding(p, progress.contactSpeed, progress.contactSink));

		DeployInput input;
		for (int i = 0; i < 2 * fps; ++i) assert(!input.Requested(dt, false, true));
		assert(!input.Requested(dt, false, false));
		assert(input.Requested(dt, true, true));
		for (int i = 0; i < fps / 3; ++i) assert(input.Requested(dt, false, false));
		for (int i = 0; i < fps / 4; ++i) input.Requested(dt, false, false);
		assert(!input.Requested(dt, false, false));
		assert(!input.Requested(dt, false, true));
		assert(input.Requested(dt, true, true));
		for (int i = 0; i < fps; ++i) assert(input.Requested(dt, false, true));
		input = {};
		input.waitForRelease = true;
		assert(!input.Requested(dt, false, true));
		assert(!input.Requested(dt, false, false));
		assert(input.Requested(dt, true, true));
	}
	assert(!SuddenStop(0.1f, 36, 1));
	assert(!SuddenStop(0.91f, 11, 10));
	assert(!SuddenStop(10.59f, 31, 22));
	assert(SuddenStop(0.91f, 33, 4));
	assert(!OpposingFace(0, 0));
	assert(!OpposingFace(-0.3f, 0.95f));
	assert(!OpposingFace(-0.6f, 0.8f));
	assert(OpposingFace(-0.92f, 0.1f));
	assert(LandingDamage(p, p.safeLandSpeed, p.safeLandSink, false) == 0);
	assert(LandingDamage(p, p.safeLandSpeed, p.safeLandSink, true) > 0);
	assert(LandingDamage(p, 1, 1, true) == 12);
	assert(LandingDamage(p, 0, 60, false) > 130);
	assert(LandingDamage(p, 54, 0, true) > 130);
	assert(LandingDamage(p, 0, p.safeLandSink + 0.01f, false) < 0.01f);
	assert(std::fabs(LandingDamage(p, 0, p.safeLandSink + 1, false) - 6) < 0.001f);
	assert(LandingDamage(p, 0, p.safeLandSink + 2, false) == 12);
	for (bool vertical : {false, true}) {
		float previous = 0;
		for (int i = 0; i <= 500; ++i) {
			float excess = i * 0.01f;
			float speed = p.safeLandSpeed + (vertical ? 0 : excess);
			float sink = p.safeLandSink + (vertical ? excess : 0);
			float damage = LandingDamage(p, speed, sink, false);
			assert(damage >= previous && damage - previous < 0.4f);
			if (excess >= 2) assert(std::fabs(damage - (std::hypot(0.55f * speed, sink) - 9) * 3.4f) < 0.001f);
			previous = damage;
		}
	}
	assert(CleanLanding(p, p.trimSpeed, p.trimSink));
	assert(!CleanLanding(p, p.maxSpeed, p.trimSink));
	assert(CleanLanding(p, 22.0f, 5.5f));
	State approach;
	approach.vz = -6.0f;
	assert(!LandingCue(p, approach, 38.6f));
	approach.heightAGL = 30.1f;
	assert(!LandingCue(p, approach, 38.6f));
	approach.heightAGL = 20;
	assert(!strcmp(LandingCue(p, approach, 38.6f), "TOO FAST"));
	approach.vz = -16.0f;
	assert(!strcmp(LandingCue(p, approach, 50.8f), "PULL UP"));
	approach.vz = -p.safeLandSink;
	assert(!strcmp(LandingCue(p, approach, p.safeLandSpeed), "LANDING SPEED"));
	approach.vz = 2;
	assert(!LandingCue(p, approach, 20));
	assert(!CleanLanding(p, 42.0f, 16.0f));

	std::printf("WingsuitDynamicsHarness: PASS (cruise L/D=%.2f, swoop peakVz=+%.2f m/s, maxDvz=%.4f)\n", ld, peakVz, maxDvz);
	return 0;
}

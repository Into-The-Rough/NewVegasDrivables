#include "../dynamics/AerobaticsJudge.h"
#include "PlaneFlightSim.h"

#include <cstring>
#include <cassert>
#include <cmath>
#include <cstdio>

using AerobaticsJudge::Advance;
using Frame = AerobaticsJudge::Frame;
using Result = AerobaticsJudge::Result;

static constexpr float kStep = 1.0f / 60;

//feeds a steady manoeuvre and collects what the judge calls
struct Run
{
	AerobaticsJudge::State state;
	Result last;
	unsigned rolls = 0, loops = 0, inverted = 0;
	float upsideSeconds = 0;
	void Feed(Frame f)
	{
		f.dt = kStep;
		Result r;
		if (!Advance(state, f, r)) return;
		last = r;
		if (r.kind == AerobaticsJudge::kRolls) rolls += r.count;
		if (r.kind == AerobaticsJudge::kLoop) loops++;
		if (r.kind == AerobaticsJudge::kInverted) { inverted++; upsideSeconds = r.seconds; }
	}
	void Roll(float rate, float seconds)
	{
		float bank = 0;
		for (float t = 0; t < seconds; t += kStep) {
			bank += rate * kStep;
			Frame f; f.flying = true; f.rollRate = rate; f.upZ = std::cos(bank); f.speed = 55;
			Feed(f);
		}
	}
	void Loop(float rate, float seconds, float start = 0)
	{
		float angle = start;
		for (float t = 0; t < seconds; t += kStep) {
			angle += rate * kStep;
			Frame f; f.flying = true; f.pitchRate = rate; f.forwardZ = std::sin(angle); f.upZ = std::cos(angle); f.speed = 60;
			Feed(f);
		}
	}
	void Level(float seconds, float upZ = 1)
	{
		for (float t = 0; t < seconds; t += kStep) { Frame f; f.flying = true; f.upZ = upZ; f.speed = 55; Feed(f); }
	}
};

int main()
{
	{
		Run run;
		run.Roll(4, 1.7f);
		run.Level(1);
		assert(run.rolls == 1 && run.last.count == 1);
		Run triple;
		triple.Roll(-4, 3 * 1.6f);
		triple.Level(1);
		assert(triple.rolls == 3 && triple.last.count == 3);
	}
	{
		Run half;
		half.Roll(4, .8f);
		half.Level(1);
		assert(half.rolls == 0);
		Run reversed;
		reversed.Roll(4, 1.7f);
		reversed.Roll(-4, .5f);
		reversed.Level(1);
		assert(reversed.rolls == 1);
	}
	{
		Run loop;
		loop.Loop(1.2f, 2 * AerobaticsJudge::kPi / 1.2f + .1f);
		assert(loop.loops == 1 && loop.last.count == 1 && loop.inverted == 0);
		loop.Loop(1.2f, 2 * AerobaticsJudge::kPi / 1.2f, 0.1f * 1.2f);
		assert(loop.loops == 2 && loop.last.count == 2);
	}
	{
		//a flat turn at 90 degrees of bank pitches the body round a full turn without going over the top
		Run turn;
		for (float t = 0; t < 14; t += kStep) {
			Frame f; f.flying = true; f.pitchRate = .5f; f.upZ = 0; f.forwardZ = 0; f.speed = 50;
			turn.Feed(f);
		}
		assert(turn.loops == 0);
	}
	{
		Run inverted;
		inverted.Roll(4, AerobaticsJudge::kPi / 4);
		inverted.Level(3, -1);
		inverted.Roll(4, AerobaticsJudge::kPi / 4);
		inverted.Level(1);
		assert(inverted.inverted == 1 && std::fabs(inverted.upsideSeconds - 3.4f) < .3f);
		Run brief;
		brief.Level(1.5f, -1);
		brief.Level(1);
		assert(brief.inverted == 0);
	}
	{
		Run crashed;
		crashed.Roll(4, 1.2f);
		Frame f; f.flying = true; f.crashed = true; f.rollRate = 4;
		crashed.Feed(f);
		crashed.Roll(4, .6f);
		crashed.Level(1);
		assert(crashed.rolls == 0);
		Run landed;
		landed.Loop(1.2f, 4);
		Frame ground; ground.flying = false;
		landed.Feed(ground);
		landed.Loop(1.2f, 2);
		assert(landed.loops == 0);
	}
	{
		//the light twin flown by hand through the flight model, read the way Plane.cpp reads it
		Sim start;
		start.position.z = 600; start.velocity = {60, 0, 0}; start.s.grounded = false; start.s.spool = 1;
		start.s.throttle = 1; start.s.gearDown = false; start.s.gear = 0; start.rate = true;
		Sim sim = start;
		Run run;
		auto fly = [&](float pitch, float roll, float seconds) {
			for (float t = 0; t < seconds; t += kStep) {
				sim.Step(kStep, t, pitch, roll, true);
				Frame f; f.flying = true; f.rollRate = sim.omega.x; f.pitchRate = -sim.omega.y;
				f.upZ = sim.u.z; f.forwardZ = sim.f.z; f.speed = std::sqrt(Dot(sim.velocity, sim.velocity));
				run.Feed(f);
			}
		};
		fly(0, 1, 1.9f);
		fly(0, 0, 1.5f);
		assert(run.rolls == 1);
		sim = start;
		fly(1, 0, 18);
		fly(0, 0, 1);
		std::printf("flown: rolls %u loops %u\n", run.rolls, run.loops);
		assert(run.loops >= 1);
	}
	char eyebrow[48], title[96], body[128];
	Result r; r.kind = AerobaticsJudge::kRolls; r.count = 3; r.speed = 51.4f;
	AerobaticsJudge::Describe(r, true, eyebrow, sizeof(eyebrow), title, sizeof(title), body, sizeof(body));
	std::printf("%s | %s | %s\n", eyebrow, title, body);
	assert(!std::strcmp(body, "at 100 knots"));
	AerobaticsJudge::Describe(r, false, eyebrow, sizeof(eyebrow), title, sizeof(title), body, sizeof(body));
	assert(!std::strcmp(body, "at 115 mph"));
	std::puts("PASS aerobatics: single and repeated rolls, half and reversed rolls, loops and repeat loops, flat turns are not loops, inverted stretches, crash and landing reset, flown through the flight model");
	return 0;
}

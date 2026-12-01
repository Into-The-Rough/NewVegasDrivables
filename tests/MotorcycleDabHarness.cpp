#include "../dynamics/MotorcycleDab.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace MotorcycleDab;

static Tuning DirtBike()
{
	Tuning t;
	t.enterSpeed = 3.5f * 70;
	t.exitSpeed = 4.5f * 70;
	t.pivot = 1;
	t.legOutSpeed = 18.0f * 70;
	t.grip = 0.08f;
	return t;
}

static void Run(State& s, const Tuning& t, Signals in, float seconds)
{
	in.dt = 1.0f / 60;
	for (int i = 0; i < int(seconds * 60); ++i) {
		Filter(s, t, in);
		Signals frame = in;
		frame.grounded = HoldGround(s, t, in.grounded, in.dt) || in.grounded;
		Step(s, t, frame);
	}
}

int main()
{
	Tuning off;
	assert(!Enabled(off));
	Signals still;
	still.grounded = true;
	still.leanSide = -1;
	State s;
	Run(s, off, still, 1);
	assert(s.side == 0 && s.weight == 0);

	Tuning t = DirtBike();
	//a standstill puts a foot down and holds it
	Run(s, t, still, 1);
	assert(s.side == -1 && s.weight > 0.99f);
	//rolling away lifts it
	Signals rolling = still;
	rolling.speed = 2.0f * 70;
	Run(s, t, rolling, 1.5f);
	assert(s.side == 0 && s.weight == 0);
	//a slow left lean lowers the left foot, a right lean the right
	Signals lean = rolling;
	lean.lean = 0.2f;
	Run(s, t, lean, 0.6f);
	assert(s.side == -1 && s.weight > 0.99f);
	//a lean the other way right after it went down waits out the hold before the swap
	lean.lean = -0.2f;
	Run(s, t, lean, 0.02f);
	assert(s.side == -1 && s.weight > 0.9f);
	Run(s, t, lean, 2.0f);
	assert(s.side == 1 && s.weight > 0.99f);
	//hysteresis, the foot stays down through a gentler lean and lifts past the exit speed
	lean.lean = -0.09f;
	Run(s, t, lean, 1);
	assert(s.side == 1 && s.weight > 0.99f);
	lean.speed = 4.0f * 70;
	Run(s, t, lean, 1);
	assert(s.side == 1);
	lean.speed = 5.0f * 70;
	Run(s, t, lean, 1.5f);
	assert(s.side == 0 && s.weight == 0);
	//a fresh lean below the enter speed only
	lean.speed = 4.0f * 70;
	Run(s, t, lean, 1);
	assert(s.side == 0);
	//no ground, no foot
	Signals air = still;
	air.grounded = false;
	Run(s, t, air, 1);
	assert(s.side == 0);
	//a planted foot rides out a short probe dropout, a long one lifts it
	Run(s, t, still, 1.5f);
	assert(s.side != 0 && s.weight > 0.99f);
	int planted = s.side;
	Run(s, t, air, 0.2f);
	assert(s.side == planted && s.weight > 0.99f);
	Run(s, t, still, 0.5f);
	assert(s.side == planted && s.weight > 0.99f);
	Run(s, t, air, 1.5f);
	assert(s.side == 0 && s.weight == 0);
	//a one frame lean spike moves nothing, a lifted foot waits before it plants again
	State quiet;
	Signals spike = rolling;
	Run(quiet, t, rolling, 1);
	spike.lean = 0.5f;
	spike.dt = 1.0f / 60;
	Filter(quiet, t, spike);
	Step(quiet, t, spike);
	assert(quiet.side == 0);
	Run(quiet, t, rolling, 0.5f);
	assert(quiet.side == 0 && quiet.weight == 0);
	Signals leanLeft = rolling;
	leanLeft.lean = 0.2f;
	Run(quiet, t, leanLeft, 1);
	assert(quiet.side == -1);
	Run(quiet, t, rolling, 0.7f);
	assert(quiet.side == 0 && quiet.weight == 0);
	Run(quiet, t, leanLeft, 0.15f);
	assert(quiet.side == 0 && quiet.weight == 0);
	Run(quiet, t, leanLeft, 1);
	assert(quiet.side == -1 && quiet.weight > 0.99f);
	s = State();
	//a foot that cannot reach never goes down
	Signals deep = still;
	deep.reachable = false;
	Run(s, t, deep, 1);
	assert(s.side == 0 && s.weight == 0);
	//a committed corner at speed throws the inside leg out, a gentle curve does not
	Signals corner = still;
	corner.speed = 12.0f * 70;
	corner.lean = 0.35f;
	Run(s, t, corner, 1);
	assert(s.side == -1 && s.weight > 0.99f);
	assert(LegOut(t, corner.speed) == 1 && LegOut(t, 0) == 0);
	assert(std::fabs(LegOut(t, 3.375f * 70) - 0.5f) < 1e-4f);
	//it holds through a gentler lean, lifts when the bike straightens
	corner.lean = 0.22f;
	Run(s, t, corner, 1);
	assert(s.side == -1);
	corner.lean = 0.1f;
	Run(s, t, corner, 1.5f);
	assert(s.side == 0 && s.weight == 0);
	//too fast for a leg out, the lean alone does nothing
	corner.speed = 25.0f * 70;
	corner.lean = 0.35f;
	Run(s, t, corner, 1);
	assert(s.side == 0);
	//a leg out above the speed holds until 15 percent over it
	corner.speed = 17.0f * 70;
	Run(s, t, corner, 1);
	assert(s.side == -1);
	corner.speed = 20.0f * 70;
	Run(s, t, corner, 0.5f);
	assert(s.side == -1 && s.weight > 0.5f);
	corner.speed = 21.0f * 70;
	Run(s, t, corner, 1.5f);
	assert(s.side == 0);
	//the grip bonus is small, bounded and gone with the leg on the peg
	assert(GripScale(0.08f, 1) == 1.08f);
	assert(std::fabs(GripScale(0.08f, 0.5f) - 1.04f) < 1e-6f);
	assert(GripScale(0.08f, 0) == 1 && GripScale(0, 1) == 1);
	assert(GripScale(3, 2) == 1.5f);
	//the lock opens with the planted foot and never closes below the preset
	float preset = 32 * 0.0174532925f, profile = 45 * 0.0174532925f;
	assert(std::fabs(CrawlLock(preset, profile, 0) - preset) < 1e-6f);
	assert(std::fabs(CrawlLock(preset, profile, 1) - profile) < 1e-6f);
	assert(std::fabs(CrawlLock(preset, profile, 0.5f) - (preset + profile) * 0.5f) < 1e-6f);
	assert(CrawlLock(preset, 0.4f, 1) == preset);
	assert(CrawlLock(preset, profile, NAN) == preset);
	assert(CrawlLock(preset, profile, 7) == profile);
	std::puts("motorcycle dab harness passed");
	return 0;
}

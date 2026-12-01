#include "../dynamics/AiSteering.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace AiSteering;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tol = 0.001f)
{
	return std::fabs(a - b) <= tol;
}

static PursuitState Chasing()
{
	PursuitState s;
	s.phase = kDriving;
	return s;
}

static bool Empty(const Command& c)
{
	return c.throttle == 0 && c.brake == 0 && c.reverse == 0 && c.steer == 0;
}

static bool SameState(const PursuitState& a, const PursuitState& b)
{
	return a.phase == b.phase && a.stuckTime == b.stuckTime
		&& a.reverseTime == b.reverseTime && a.lostTime == b.lostTime
		&& a.lastSteer == b.lastSteer && a.strikes == b.strikes
		&& a.aimX == b.aimX && a.aimY == b.aimY && a.aimValid == b.aimValid
		&& a.abortReason == b.abortReason;
}

static bool SameCommand(const Command& a, const Command& b)
{
	return a.throttle == b.throttle && a.brake == b.brake
		&& a.reverse == b.reverse && a.steer == b.steer;
}

//range scale the steer gain is expected to carry at a given gap
static float FarScale(const PursuitTuning& t, float gap)
{
	return 1.0f + (t.steerGainFarScale - 1.0f)
		* Clamp((gap - t.gapFull) / (t.farGap - t.gapFull), 0, 1.0f);
}

static PursuitFeelers Feel(float left, float centre, float right)
{
	PursuitFeelers f;
	f.left = left;
	f.centre = centre;
	f.right = right;
	f.valid = true;
	return f;
}

int main()
{
	const float frame = 1.0f / 60.0f;
	const PursuitFeelers blind;
	//the shipped route follower owns the sign convention, so read it off Step in the
	//same geometry rather than assuming which way negative steer points
	float leftSign = 0;
	{
		State r;
		r.phase = kDriving;
		r.route.push_back({ -300.0f, 1000.0f, 0 });
		r.route.push_back({ -600.0f, 2000.0f, 0 });
		Command sc = Step(r, 0, 0, 0, 10.0f, 12.0f, frame);
		Check(std::fabs(sc.steer) > 0.05f, "step steers off a left-hand route");
		leftSign = sc.steer < 0 ? -1.0f : 1.0f;

		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.x = -300.0f;
		t.y = 1000.0f;
		PursuitState s = Chasing();
		Command pc = Pursue(s, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(pc.steer * sc.steer > 0, "pursuit steers a left target the way step does");
		Check(Near(s.lastSteer, pc.steer), "steer recorded for the reverse recovery");

		t.x = 300.0f;
		PursuitState mirror = Chasing();
		Command mc = Pursue(mirror, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(mc.steer * pc.steer < 0, "right target steers the other way");

		t.x = 0;
		PursuitState ahead = Chasing();
		Command ac = Pursue(ahead, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(Near(ac.steer, 0), "target dead ahead holds the wheel straight");

		//same bearing seen from a vehicle already facing it
		PursuitState turned = Chasing();
		t.x = 1000.0f;
		t.y = 0;
		Command tc = Pursue(turned, 0, 0, 1.5707963f, 10.0f, t, blind, tune, frame);
		Check(Near(tc.steer, 0, 0.01f), "heading folded into the error");
	}
	//velocity lead pulls the aim point along the target's travel and caps at leadTimeMax
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.x = 0;
		t.y = 1000.0f;
		t.velX = -200.0f;
		PursuitState a = Chasing();
		Command slow = Pursue(a, 0, 0, 0, 0, t, blind, tune, frame);
		Check(slow.steer * leftSign > 0, "lead follows a target sliding left");
		t.velX = -400.0f;
		PursuitState b = Chasing();
		Command fast = Pursue(b, 0, 0, 0, 0, t, blind, tune, frame);
		Check(std::fabs(fast.steer) > std::fabs(slow.steer) + 0.05f,
			"faster target leads further");
		t.velX = 400.0f;
		PursuitState right = Chasing();
		Command rc = Pursue(right, 0, 0, 0, 0, t, blind, tune, frame);
		Check(rc.steer * fast.steer < 0, "lead reverses with the target");

		//at 20 m/s the 700 unit gap wants 0.5 s of lead, the 2800 unit gap wants 2 s
		t.velX = -200.0f;
		t.y = 700.0f;
		PursuitState nearS = Chasing();
		Command nearC = Pursue(nearS, 0, 0, 0, 20.0f, t, blind, tune, frame);
		float wantNear = std::fabs(std::atan2(200.0f * 0.5f, 700.0f) * tune.steerGain
			* FarScale(tune, 700.0f));
		Check(Near(std::fabs(nearC.steer), wantNear, 0.01f), "lead time inside the cap");
		t.y = 2800.0f;
		PursuitState farS = Chasing();
		Command farC = Pursue(farS, 0, 0, 0, 20.0f, t, blind, tune, frame);
		float wantCapped = std::fabs(std::atan2(200.0f * tune.leadTimeMax, 2800.0f)
			* tune.steerGain * FarScale(tune, 2800.0f));
		float wantUncapped = std::fabs(std::atan2(200.0f * 2.0f, 2800.0f) * tune.steerGain
			* FarScale(tune, 2800.0f));
		Check(Near(std::fabs(farC.steer), wantCapped, 0.01f)
			&& !Near(std::fabs(farC.steer), wantUncapped, 0.01f),
			"lead time capped by leadTimeMax");

		//a standing start still leads, the floor on closing speed keeps it finite
		PursuitState parked = Chasing();
		t.y = 1000.0f;
		Command pc = Pursue(parked, 0, 0, 0, 0, t, blind, tune, frame);
		float wantParked = std::fabs(std::atan2(200.0f * tune.leadTimeMax, 1000.0f)
			* tune.steerGain * FarScale(tune, 1000.0f));
		Check(Near(std::fabs(pc.steer), wantParked, 0.01f), "standing start leads at the cap");

		//parked on top of the target, no wheel lock from a degenerate bearing
		PursuitTarget onTop;
		onTop.valid = true;
		PursuitState sat = Chasing();
		Command sc = Pursue(sat, 0, 0, 2.0f, 0, onTop, blind, tune, frame);
		Check(Near(sc.steer, 0), "no lock when sat on the target");
	}
	//intercept smoothing
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.x = 0;
		t.y = 1000.0f;
		t.velX = -200.0f;
		PursuitState seed = Chasing();
		Pursue(seed, 0, 0, 0, 0, t, blind, tune, frame);
		Check(seed.aimValid && Near(seed.aimX, -200.0f * tune.leadTimeMax, 0.01f)
			&& Near(seed.aimY, 1000.0f, 0.01f), "first sample seeds the aim on the intercept");

		t.velX = 0;
		PursuitState lagged = Chasing();
		Pursue(lagged, 0, 0, 0, 10.0f, t, blind, tune, frame);
		t.x = -600.0f;
		Command nudge = Pursue(lagged, 0, 0, 0, 10.0f, t, blind, tune, frame);
		float k = 1.0f - std::exp(-tune.interceptSmoothRate * frame);
		Check(Near(lagged.aimX, -600.0f * k, 0.05f), "the aim moves at the tuned rate");
		PursuitState fresh = Chasing();
		Command direct = Pursue(fresh, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(std::fabs(nudge.steer) < 0.3f * std::fabs(direct.steer)
			&& nudge.steer * direct.steer > 0, "a jumped target only nudges the wheel");
		Command settled = nudge;
		for (int i = 0; i < 200; i++) settled = Pursue(lagged, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(Near(settled.steer, direct.steer, 0.005f) && Near(lagged.aimX, -600.0f, 0.5f),
			"the aim converges on the new intercept");

		PursuitState whole = Chasing(), halves = Chasing();
		t.x = 0;
		Pursue(whole, 0, 0, 0, 10.0f, t, blind, tune, 0.016f);
		Pursue(halves, 0, 0, 0, 10.0f, t, blind, tune, 0.008f);
		t.x = -600.0f;
		Pursue(whole, 0, 0, 0, 10.0f, t, blind, tune, 0.016f);
		Pursue(halves, 0, 0, 0, 10.0f, t, blind, tune, 0.008f);
		Pursue(halves, 0, 0, 0, 10.0f, t, blind, tune, 0.008f);
		Check(Near(whole.aimX, halves.aimX, 0.05f), "two half steps smooth like one whole step");

		PursuitState dropped = Chasing();
		t.x = 0;
		Pursue(dropped, 0, 0, 0, 10.0f, t, blind, tune, frame);
		PursuitTarget gone;
		Pursue(dropped, 0, 0, 0, 10.0f, gone, blind, tune, frame);
		Check(!dropped.aimValid, "losing the target drops the smoothed aim");
		t.x = -600.0f;
		Command reseeded = Pursue(dropped, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(Near(reseeded.steer, direct.steer, 0.001f) && dropped.lostTime == 0,
			"a target coming back reseeds the aim");
	}
	//range scaled steer gain and the far deadband
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		const float bearing = 0.3f;
		float wantFull = bearing * tune.steerGain;
		PursuitState nearS = Chasing();
		t.x = 200.0f * std::sin(bearing);
		t.y = 200.0f * std::cos(bearing);
		Command nearC = Pursue(nearS, 0, 0, 0, 12.0f, t, blind, tune, frame);
		Check(Near(nearC.steer, wantFull, 0.005f), "full gain inside gapFull");

		PursuitState atFull = Chasing();
		t.x = tune.gapFull * std::sin(bearing);
		t.y = tune.gapFull * std::cos(bearing);
		Check(Near(Pursue(atFull, 0, 0, 0, 12.0f, t, blind, tune, frame).steer, wantFull, 0.005f),
			"full gain right on gapFull");

		PursuitState farS = Chasing();
		t.x = 2000.0f * std::sin(bearing);
		t.y = 2000.0f * std::cos(bearing);
		Command farC = Pursue(farS, 0, 0, 0, 12.0f, t, blind, tune, frame);
		Check(Near(farC.steer, wantFull * tune.steerGainFarScale, 0.005f),
			"the same bearing steers less beyond farGap");

		PursuitState midS = Chasing();
		float midGap = 0.5f * (tune.gapFull + tune.farGap);
		t.x = midGap * std::sin(bearing);
		t.y = midGap * std::cos(bearing);
		Check(Near(Pursue(midS, 0, 0, 0, 12.0f, t, blind, tune, frame).steer,
			wantFull * FarScale(tune, midGap), 0.005f), "the gain scale ramps across the band");

		const float micro = 0.5f * tune.steerDeadband;
		PursuitState farMicro = Chasing();
		t.x = 2000.0f * std::sin(micro);
		t.y = 2000.0f * std::cos(micro);
		Check(Pursue(farMicro, 0, 0, 0, 12.0f, t, blind, tune, frame).steer == 0,
			"the deadband zeroes micro errors at range");

		PursuitState farReal = Chasing();
		const float past = 2.0f * tune.steerDeadband;
		t.x = 2000.0f * std::sin(past);
		t.y = 2000.0f * std::cos(past);
		Check(Near(Pursue(farReal, 0, 0, 0, 12.0f, t, blind, tune, frame).steer,
			past * tune.steerGain * tune.steerGainFarScale, 0.002f),
			"errors past the deadband still steer at range");

		PursuitState nearMicro = Chasing();
		t.x = 200.0f * std::sin(micro);
		t.y = 200.0f * std::cos(micro);
		Check(Near(Pursue(nearMicro, 0, 0, 0, 12.0f, t, blind, tune, frame).steer,
			micro * tune.steerGain, 0.002f), "no deadband up close");
	}
	//throttle governor: full far out, rush close in, monotonic between, never brakes
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		bool monotonic = true, clean = true;
		float prev = -1.0f;
		for (float gap = 40.0f; gap <= 900.0f; gap += 10.0f) {
			PursuitState s = Chasing();
			t.x = 0;
			t.y = gap;
			Command c = Pursue(s, 0, 0, 0, 12.0f, t, blind, tune, frame);
			if (c.throttle < prev - 0.0001f) monotonic = false;
			if (c.brake != 0 || c.reverse != 0) clean = false;
			if (c.throttle < tune.rushThrottle - 0.0001f || c.throttle > 1.0001f)
				clean = false;
			prev = c.throttle;
		}
		Check(monotonic, "throttle rises with the gap");
		Check(clean, "no brake or reverse on approach, throttle bounded by rush");

		PursuitState s = Chasing();
		t.y = 1000.0f;
		Check(Near(Pursue(s, 0, 0, 0, 12.0f, t, blind, tune, frame).throttle, 1.0f),
			"full throttle beyond gapFull");
		s = Chasing();
		t.y = tune.gapFull;
		Check(Near(Pursue(s, 0, 0, 0, 12.0f, t, blind, tune, frame).throttle, 1.0f),
			"full throttle at gapFull");
		s = Chasing();
		t.y = tune.gapEase;
		Check(Near(Pursue(s, 0, 0, 0, 12.0f, t, blind, tune, frame).throttle, tune.rushThrottle),
			"rush throttle at gapEase");
		s = Chasing();
		t.y = 30.0f;
		Check(Near(Pursue(s, 0, 0, 0, 12.0f, t, blind, tune, frame).throttle, tune.rushThrottle),
			"rush throttle right on top of the target");
		s = Chasing();
		t.y = 0.5f * (tune.gapEase + tune.gapFull);
		Check(Near(Pursue(s, 0, 0, 0, 12.0f, t, blind, tune, frame).throttle,
			tune.rushThrottle + 0.5f * (1.0f - tune.rushThrottle), 0.005f),
			"linear ramp across the ease band");

		//closing fast on a near target must still not brake
		s = Chasing();
		t.y = 60.0f;
		Command hot = Pursue(s, 0, 0, 0, 30.0f, t, blind, tune, frame);
		Check(hot.brake == 0 && hot.throttle >= tune.rushThrottle, "no lift at ramming speed");
	}
	//throttle lift under steering load
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.x = 1000.0f * std::sin(1.2f);
		t.y = 1000.0f * std::cos(1.2f);
		PursuitState locked = Chasing();
		Command hard = Pursue(locked, 0, 0, 0, 25.0f, t, blind, tune, frame);
		Check(Near(hard.steer, 1.0f) && Near(hard.throttle, tune.throttleFloor),
			"hard steer at speed sheds throttle to the floor");

		PursuitState half = Chasing();
		Command mid = Pursue(half, 0, 0, 0, 10.0f, t, blind, tune, frame);
		Check(Near(mid.throttle, 1.0f - tune.throttleSteerLift * 0.5f, 0.005f),
			"the lift scales with speed");

		PursuitState easy = Chasing();
		const float bearing = 0.3f;
		t.x = 200.0f * std::sin(bearing);
		t.y = 200.0f * std::cos(bearing);
		Command part = Pursue(easy, 0, 0, 0, 25.0f, t, blind, tune, frame);
		float gov = tune.rushThrottle + (1.0f - tune.rushThrottle)
			* (200.0f - tune.gapEase) / (tune.gapFull - tune.gapEase);
		Check(Near(part.throttle, gov - tune.throttleSteerLift * bearing * tune.steerGain, 0.005f),
			"the lift scales with the commanded steer");

		PursuitState straight = Chasing();
		t.x = 0;
		t.y = 1000.0f;
		Check(Near(Pursue(straight, 0, 0, 0, 30.0f, t, blind, tune, frame).throttle, 1.0f),
			"a straight line keeps full throttle");

		PursuitTuning meek = tune;
		meek.rushThrottle = 0.2f;
		PursuitState timid = Chasing();
		t.x = 100.0f * std::sin(1.2f);
		t.y = 100.0f * std::cos(1.2f);
		Check(Near(Pursue(timid, 0, 0, 0, 25.0f, t, blind, meek, frame).throttle, 0.2f),
			"the lift never raises throttle to the floor");
	}
	//feeler avoidance
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.x = 0;
		t.y = 1000.0f;
		float split = tune.avoidGain * 0.8f * 0.5f;

		PursuitState clearLeft = Chasing();
		Command lc = Pursue(clearLeft, 0, 0, 0, 12.0f, t, Feel(1.0f, 0.5f, 0.2f), tune, frame);
		Check(Near(lc.steer, leftSign * split, 0.005f), "a clear left leans the way step turns left");
		Check(Near(clearLeft.lastSteer, lc.steer), "the recovery remembers the biased steer");

		PursuitState clearRight = Chasing();
		Command rc = Pursue(clearRight, 0, 0, 0, 12.0f, t, Feel(0.2f, 0.5f, 1.0f), tune, frame);
		Check(Near(rc.steer, -leftSign * split, 0.005f), "a clear right mirrors the bias");

		PursuitState openCentre = Chasing();
		PursuitState pureS = Chasing();
		Command oc = Pursue(openCentre, 0, 0, 0, 12.0f, t, Feel(1.0f, 1.0f, 0.2f), tune, frame);
		Command pure = Pursue(pureS, 0, 0, 0, 12.0f, t, blind, tune, frame);
		Check(SameCommand(oc, pure), "a clear centre damps the bias away");

		PursuitState shutCentre = Chasing();
		Command shut = Pursue(shutCentre, 0, 0, 0, 12.0f, t, Feel(1.0f, 0, 0.2f), tune, frame);
		Check(Near(std::fabs(shut.steer), 2.0f * std::fabs(lc.steer), 0.005f),
			"a blocked centre doubles the bias");

		t.x = -300.0f;
		PursuitState mixed = Chasing();
		PursuitState alone = Chasing();
		Command mc = Pursue(mixed, 0, 0, 0, 12.0f, t, Feel(0.2f, 0.5f, 1.0f), tune, frame);
		Command solo = Pursue(alone, 0, 0, 0, 12.0f, t, blind, tune, frame);
		Check(Near(mc.steer, solo.steer - leftSign * split, 0.005f)
			&& mc.steer * leftSign < solo.steer * leftSign,
			"the bias adds to the pursuit steer and leans off the blocked side");

		t.x = 1000.0f * std::sin(1.2f);
		t.y = 1000.0f * std::cos(1.2f);
		PursuitState hardS = Chasing();
		Command hard = Pursue(hardS, 0, 0, 0, 25.0f, t, blind, tune, frame);
		PursuitState boxedS = Chasing();
		Command boxed = Pursue(boxedS, 0, 0, 0, 25.0f, t, Feel(0.2f, 0.2f, 0.2f), tune, frame);
		Check(Near(hard.steer, 1.0f) && boxed.steer == 0,
			"boxed in drops the pursuit steer for the bias alone");
		Check(Near(boxed.brake, tune.avoidBrake) && Near(boxed.throttle, tune.throttleFloor)
			&& boxed.reverse == 0, "boxed in brakes back to the throttle floor");

		//dead ahead there is no steering lift, so the floor has to come off the feelers
		t.x = 0;
		t.y = 1000.0f;
		PursuitState wallS = Chasing();
		Command wall = Pursue(wallS, 0, 0, 0, 12.0f, t, Feel(0.2f, 0.2f, 0.2f), tune, frame);
		Check(Near(wall.throttle, tune.throttleFloor) && Near(wall.brake, tune.avoidBrake)
			&& wall.steer == 0, "a wall dead ahead cuts an untroubled full throttle");
		t.x = 1000.0f * std::sin(1.2f);
		t.y = 1000.0f * std::cos(1.2f);

		PursuitState leanS = Chasing();
		Command lean = Pursue(leanS, 0, 0, 0, 25.0f, t, Feel(0.05f, 0.1f, 0.25f), tune, frame);
		Check(Near(lean.steer, -leftSign * tune.avoidGain * 0.2f * 0.9f, 0.005f)
			&& Near(lean.brake, tune.avoidBrake), "boxed in still leans to the clearer side");

		PursuitState ajarS = Chasing();
		Command ajar = Pursue(ajarS, 0, 0, 0, 25.0f, t,
			Feel(0.05f, tune.avoidBrakeClear, 0.25f), tune, frame);
		Check(ajar.brake == 0 && Near(ajar.throttle, hard.throttle),
			"one feeler on the clear threshold cancels the brake");

		PursuitState violentS = Chasing();
		Command violent = Pursue(violentS, 0, 0, 0, 25.0f, t, Feel(0, 0, 1.0f), tune, frame);
		Check(Near(violent.steer, 1.0f) && violent.brake == 0,
			"a violent bias stays clamped to the steer limit");

		PursuitState wildS = Chasing();
		PursuitState tameS = Chasing();
		Command wild = Pursue(wildS, 0, 0, 0, 12.0f, t, Feel(5.0f, -3.0f, 0.2f), tune, frame);
		Command tame = Pursue(tameS, 0, 0, 0, 12.0f, t, Feel(1.0f, 0, 0.2f), tune, frame);
		Check(SameCommand(wild, tame), "out of range feeler fractions clamp");
	}
	//invalid feelers must be pure pursuit down to the bits
	{
		PursuitTuning tune;
		PursuitFeelers garbage;
		garbage.left = 0;
		garbage.centre = 0;
		garbage.right = 0;
		const float tx[] = { 0, -300.0f, 900.0f, -1800.0f, 20.0f };
		const float ty[] = { 1000.0f, 1000.0f, 200.0f, 2600.0f, 60.0f };
		const float sp[] = { 0, 10.0f, 25.0f, 0.2f, 30.0f };
		bool identical = true;
		for (int i = 0; i < 5; i++) {
			PursuitState a = Chasing(), b = Chasing();
			PursuitTarget t;
			t.valid = true;
			t.x = tx[i];
			t.y = ty[i];
			t.velX = -120.0f;
			t.velY = 40.0f;
			for (int step = 0; step < 60; step++) {
				Command ca = Pursue(a, 0, 0, 0.2f, sp[i], t, blind, tune, frame);
				Command cb = Pursue(b, 0, 0, 0.2f, sp[i], t, garbage, tune, frame);
				if (!SameCommand(ca, cb) || !SameState(a, b)) identical = false;
			}
		}
		Check(identical, "invalid feelers are bit identical to a feelerless chase");
	}
	//leash
	{
		PursuitTuning tune;
		PursuitTarget far;
		far.valid = true;
		far.x = 0;
		far.y = 4000.0f;
		PursuitState s = Chasing();
		int steps = 0;
		while (s.phase == kDriving && steps < 400) {
			Pursue(s, 0, 0, 0, 12.0f, far, blind, tune, 0.1f);
			steps++;
		}
		Check(s.phase == kAborted && strcmp(s.abortReason, "lost") == 0,
			"sustained beyond-leash target aborts");
		Check(steps >= 39 && steps <= 41, "leash abort lands on leashTime");

		PursuitState r = Chasing();
		for (int i = 0; i < 35; i++) Pursue(r, 0, 0, 0, 12.0f, far, blind, tune, 0.1f);
		Check(r.phase == kDriving && r.lostTime > 3.0f, "still chasing inside leash time");
		PursuitTarget close = far;
		close.y = 500.0f;
		Pursue(r, 0, 0, 0, 12.0f, close, blind, tune, 0.1f);
		Check(r.lostTime == 0, "coming back inside resets the leash clock");
		for (int i = 0; i < 35; i++) Pursue(r, 0, 0, 0, 12.0f, far, blind, tune, 0.1f);
		Check(r.phase == kDriving, "leash clock restarted after the dip");

		PursuitState turning = Chasing();
		for (int i = 0; i < 100; i++) Pursue(turning, 0, 0, 3.0f, 12.0f, far, blind, tune, 0.1f);
		Check(turning.phase == kDriving && turning.lostTime == 0,
			"turning toward a far target holds the leash clock");
		PursuitState gaining = Chasing();
		PursuitTarget nearer = far;
		for (int i = 0; i < 100; i++) {
			Pursue(gaining, 0, 0, 0, 12.0f, nearer, blind, tune, 0.1f);
			nearer.y -= 8.0f;
		}
		Check(gaining.phase == kDriving && gaining.lostTime < 0.2f, "gaining beyond the leash keeps the chase");
		PursuitState outrun = Chasing();
		PursuitTarget away = far;
		int fled = 0;
		while (outrun.phase == kDriving && fled < 400) {
			Pursue(outrun, 0, 0, 0, 12.0f, away, blind, tune, 0.1f);
			away.y += 8.0f;
			fled++;
		}
		Check(outrun.phase == kAborted && fled >= 39 && fled <= 41, "a target pulling away is lost on leashTime");

		PursuitState v = Chasing();
		PursuitTarget gone;
		Command idleCmd = Pursue(v, 0, 0, 0, 12.0f, gone, blind, tune, 0.1f);
		Check(Empty(idleCmd) && v.phase == kDriving && v.lostTime > 0,
			"vanished target commands nothing while the clock runs");
		int n = 1;
		while (v.phase == kDriving && n < 400) {
			Pursue(v, 0, 0, 0, 12.0f, gone, blind, tune, 0.1f);
			n++;
		}
		Check(v.phase == kAborted && strcmp(v.abortReason, "target lost") == 0,
			"vanished target aborts");
		Check(n >= 39 && n <= 41, "vanished target waits leashTime");

		//boxed-in feelers must not buy the chase any extra leash time
		PursuitFeelers boxedIn = Feel(0.1f, 0.1f, 0.1f);
		PursuitState walled = Chasing();
		int held = 0;
		while (walled.phase == kDriving && held < 400) {
			Pursue(walled, 0, 0, 0, 12.0f, far, boxedIn, tune, 0.1f);
			held++;
		}
		Check(walled.phase == kAborted && held == steps, "feelers leave the leash alone");
		PursuitState blindGone = Chasing();
		Check(Empty(Pursue(blindGone, 0, 0, 0, 12.0f, gone, boxedIn, tune, 0.1f)),
			"a vanished target commands nothing even boxed in");
	}
	//stuck recovery cycle and the wedged give-up
	{
		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.x = -400.0f;
		t.y = 1000.0f;
		PursuitState s = Chasing();
		int steps = 0;
		while (s.phase == kDriving && steps < 400) {
			Pursue(s, 0, 0, 0, 0.2f, t, blind, tune, 0.1f);
			steps++;
		}
		Check(s.phase == kReversing && s.strikes == 1, "stuck under demand takes a strike");
		Check(steps >= 19 && steps <= 23, "reverse begins after stuckTime");
		float aimed = s.lastSteer;
		Command rc = Pursue(s, 0, 0, 0, 0.2f, t, blind, tune, 0.1f);
		Check(Near(rc.reverse, 1.0f) && rc.throttle == 0 && rc.brake == 0,
			"recovery backs out under power");
		Check(Near(rc.steer, -aimed), "recovery counter steers");
		int back = 1;
		while (s.phase == kReversing && back < 400) {
			Pursue(s, 0, 0, 0, 0.2f, t, blind, tune, 0.1f);
			back++;
		}
		Check(s.phase == kDriving && s.stuckTime == 0, "recovery hands back to driving");
		Check(back >= 13 && back <= 16, "recovery lasts reverseTime");
		while (s.phase != kAborted && steps < 5000) {
			Pursue(s, 0, 0, 0, 0.2f, t, blind, tune, 0.1f);
			steps++;
		}
		Check(s.phase == kAborted && strcmp(s.abortReason, "wedged") == 0
			&& s.strikes == tune.maxStrikes + 1, "repeated recoveries give up");

		//moving again drains the stuck clock instead of banking it
		PursuitState moving = Chasing();
		for (int i = 0; i < 15; i++) Pursue(moving, 0, 0, 0, 0.2f, t, blind, tune, 0.1f);
		float banked = moving.stuckTime;
		for (int i = 0; i < 10; i++) Pursue(moving, 0, 0, 0, 9.0f, t, blind, tune, 0.1f);
		Check(moving.phase == kDriving && moving.stuckTime < banked && moving.strikes == 0,
			"driving off drains the stuck clock");

		//the boxed-in throttle floor must not stall or hurry the stuck clock
		PursuitFeelers boxedIn = Feel(0.05f, 0.1f, 0.25f);
		PursuitState walled = Chasing();
		int wedgedSteps = 0;
		while (walled.phase == kDriving && wedgedSteps < 400) {
			Pursue(walled, 0, 0, 0, 0.2f, t, boxedIn, tune, 0.1f);
			wedgedSteps++;
		}
		int plain = 0;
		PursuitState open = Chasing();
		while (open.phase == kDriving && plain < 400) {
			Pursue(open, 0, 0, 0, 0.2f, t, blind, tune, 0.1f);
			plain++;
		}
		Check(walled.phase == kReversing && wedgedSteps == plain && walled.strikes == 1,
			"feelers leave the stuck clock alone");

		//a floor under the stuck threshold would stall the clock if it watched the brake-out
		PursuitTuning shy = tune;
		shy.throttleFloor = 0.1f;
		PursuitState pinned = Chasing();
		int pinnedSteps = 0;
		while (pinned.phase == kDriving && pinnedSteps < 400) {
			Pursue(pinned, 0, 0, 0, 0.2f, t, boxedIn, shy, 0.1f);
			pinnedSteps++;
		}
		Check(pinned.phase == kReversing && pinnedSteps == plain,
			"a boxed-in throttle floor below the stuck threshold still strikes");
		//the strike was taken on the boxed-in bias, so the recovery counters that
		float bias = tune.avoidGain * 0.2f * 0.9f;
		Command wrc = Pursue(walled, 0, 0, 0, 0.2f, t, boxedIn, tune, 0.1f);
		Check(Near(wrc.reverse, 1.0f) && wrc.brake == 0 && wrc.throttle == 0
			&& Near(wrc.steer, leftSign * bias, 0.005f),
			"feelers leave the reverse recovery alone");
	}
	//guards
	{
		float nan = std::nanf("");
		float inf = std::numeric_limits<float>::infinity();
		bool guarded = true;
		for (int pass = 0; pass < 2; pass++) {
			float bad = pass ? inf : nan;
			for (int field = 0; field < 32; field++) {
				PursuitState s = Chasing();
				s.stuckTime = 0.4f;
				s.lostTime = 0.3f;
				s.lastSteer = 0.5f;
				s.strikes = 1;
				s.aimX = 40.0f;
				s.aimY = 800.0f;
				s.aimValid = true;
				PursuitState before = s;
				PursuitTuning tune;
				PursuitTarget t;
				t.valid = true;
				t.x = 100.0f;
				t.y = 900.0f;
				t.velX = 5.0f;
				t.velY = -5.0f;
				PursuitFeelers f = Feel(0.8f, 0.9f, 0.7f);
				float x = 0, y = 0, heading = 0.2f, speed = 9.0f, dt = 1.0f / 60.0f;
				switch (field) {
				case 0: x = bad; break;
				case 1: y = bad; break;
				case 2: heading = bad; break;
				case 3: speed = bad; break;
				case 4: dt = bad; break;
				case 5: t.x = bad; break;
				case 6: t.y = bad; break;
				case 7: t.velX = bad; break;
				case 8: t.velY = bad; break;
				case 9: tune.leadTimeMax = bad; break;
				case 10: tune.gapFull = bad; break;
				case 11: tune.gapEase = bad; break;
				case 12: tune.rushThrottle = bad; break;
				case 13: tune.steerGain = bad; break;
				case 14: tune.leash = bad; break;
				case 15: tune.leashTime = bad; break;
				case 16: tune.stuckSpeed = bad; break;
				case 17: tune.stuckTime = bad; break;
				case 18: tune.reverseTime = bad; break;
				case 19: tune.interceptSmoothRate = bad; break;
				case 20: tune.steerGainFarScale = bad; break;
				case 21: tune.farGap = bad; break;
				case 22: tune.steerDeadband = bad; break;
				case 23: tune.throttleSteerLift = bad; break;
				case 24: tune.throttleFloor = bad; break;
				case 25: tune.avoidGain = bad; break;
				case 26: tune.avoidBrakeClear = bad; break;
				case 27: tune.avoidBrake = bad; break;
				case 28: f.left = bad; break;
				case 29: f.centre = bad; break;
				case 30: f.right = bad; break;
				case 31: tune.leashGain = bad; break;
				}
				Command c = Pursue(s, x, y, heading, speed, t, f, tune, dt);
				if (!Empty(c) || !SameState(s, before)) {
					guarded = false;
					printf("  unguarded pass %d field %d\n", pass, field);
				}
			}
		}
		Check(guarded, "non-finite inputs command nothing and leave state alone");

		PursuitTuning tune;
		PursuitTarget t;
		t.valid = true;
		t.y = 900.0f;
		PursuitState s = Chasing();
		PursuitState before = s;
		Check(Empty(Pursue(s, 0, 0, 0, 9.0f, t, blind, tune, 0)) && SameState(s, before),
			"zero dt rejected");
		Check(Empty(Pursue(s, 0, 0, 0, 9.0f, t, blind, tune, -0.02f)) && SameState(s, before),
			"negative dt rejected");
		Check(Empty(Pursue(s, 0, 0, 0, 9.0f, t, blind, tune, 0.25f)) && SameState(s, before),
			"long frame rejected");

		PursuitState idle;
		Check(Empty(Pursue(idle, 0, 0, 0, 9.0f, t, blind, tune, frame)) && idle.phase == kIdle,
			"idle chase commands nothing");
		PursuitState done;
		done.phase = kDone;
		Check(Empty(Pursue(done, 0, 0, 0, 9.0f, t, blind, tune, frame)) && done.phase == kDone,
			"finished chase commands nothing");
		PursuitState aborted;
		aborted.phase = kAborted;
		Check(Empty(Pursue(aborted, 0, 0, 0, 9.0f, t, blind, tune, frame))
			&& aborted.phase == kAborted, "aborted chase commands nothing");
		PursuitState blank;
		Check(!blank.aimValid && blank.aimX == 0 && blank.aimY == 0,
			"a reset chase has no smoothed aim");
	}
	//route follower regression
	{
		State straight;
		straight.phase = kDriving;
		straight.route.push_back({ 0, 600.0f, 0 });
		straight.route.push_back({ 0, 3000.0f, 0 });
		Command c = Step(straight, 0, 0, 0, 5.0f, 12.0f, frame);
		Check(Near(c.steer, 0) && Near(c.throttle, 1.0f) && c.brake == 0
			&& straight.phase == kDriving && straight.cursor == 0,
			"step drives a straight route");

		State advancing;
		advancing.phase = kDriving;
		advancing.route.push_back({ 0, 100.0f, 0 });
		advancing.route.push_back({ 0, 900.0f, 0 });
		advancing.route.push_back({ 0, 2000.0f, 0 });
		Step(advancing, 0, 0, 0, 5.0f, 12.0f, frame);
		Check(advancing.cursor == 1, "step advances the cursor inside 160");

		State stub;
		stub.phase = kDriving;
		stub.route.push_back({ 0, 100.0f, 0 });
		Step(stub, 0, 0, 0, 5.0f, 12.0f, frame);
		Check(stub.phase == kAborted && strcmp(stub.abortReason, "route too short") == 0,
			"step rejects a one point route");

		State strayed;
		strayed.phase = kDriving;
		strayed.route.push_back({ 0, 2000.0f, 0 });
		strayed.route.push_back({ 0, 3000.0f, 0 });
		Step(strayed, 0, 0, 0, 5.0f, 12.0f, frame);
		Check(strayed.phase == kAborted && strcmp(strayed.abortReason, "left the route") == 0,
			"step aborts off route");

		State arriving;
		arriving.phase = kDriving;
		arriving.route.push_back({ 0, 0, 0 });
		arriving.route.push_back({ 0, 100.0f, 0 });
		Command rolling = Step(arriving, 0, 0, 0, 5.0f, 12.0f, frame);
		Check(arriving.cursor == 1 && Near(rolling.brake, 1.0f)
			&& arriving.phase == kDriving, "step brakes into the last point");
		Step(arriving, 0, 0, 0, 0.4f, 12.0f, frame);
		Check(arriving.phase == kDone, "step finishes when it stops on the last point");

		State wedged;
		wedged.phase = kDriving;
		wedged.route.push_back({ -300.0f, 1000.0f, 0 });
		wedged.route.push_back({ -600.0f, 2000.0f, 0 });
		int steps = 0;
		while (wedged.phase == kDriving && steps < 400) {
			Step(wedged, 0, 0, 0, 0.1f, 12.0f, 0.1f);
			steps++;
		}
		Check(wedged.phase == kReversing && wedged.strikes == 1 && steps >= 24 && steps <= 28,
			"step still recovers from being stuck");
	}
	printf(failures ? "HARNESS FAIL (%d)\n" : "HARNESS PASS\n", failures);
	return failures ? 1 : 0;
}

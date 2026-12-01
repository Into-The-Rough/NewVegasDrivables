#include "../dynamics/WanderSteer.h"
#include "../dynamics/AiSteering.h"
#include "../drivables/AiMountReins.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static const LivingMount::Params kHorse = { 708.75f, 91.875f, 183.75f, 75.0f, 216.7685f, 140.0f,
	708.75f, 620.0f, 336.0f, 260.0f, 84.375f, 0.8f, 0.5f, 0.65f, 507.2f, 420.0f };
constexpr float kDt = 1.0f / 60.0f;
//the climb waits for the rider's clip to start animating, a fresh driver's 3d can keep
//it waiting past the bare 1.57 s climb
constexpr float kSeatHold = 3.0f;

static WanderSteer::Probe Open(bool ground)
{
	WanderSteer::Probe p;
	p.valid = true;
	p.roadLike = ground;
	return p;
}

struct Start { int strikes = 0; bool reversed = false; float speed = 0; };

//a fresh wander ride: the seat hold zeroes the horse's reins exactly as the session does,
//then the reins carry the controller onto the living mount
static Start WanderRideStart(bool reportHold)
{
	WanderSteer::State s;
	LivingMount::State horse = {};
	Start out;
	for (float t = 0; t < kSeatHold + 4.0f; t += kDt) {
		bool held = t < kSeatHold;
		WanderSteer::Inputs in;
		in.heading = horse.heading;
		in.speedMS = horse.speed / 70.0f;
		in.dt = kDt;
		in.cruise = 5.76f;
		in.feelerLeft = in.feelerCentre = in.feelerRight = Open(false);
		in.groundLeft = in.groundCentre = in.groundRight = Open(true);
		in.nearLeft = in.nearCentre = in.nearRight = Open(true);
		in.held = reportHold && held;
		WanderSteer::Command c = WanderSteer::Step(s, in);
		if (c.reverse) out.reversed = true;
		AiMountReins::Actions a;
		a.throttle = c.reverse ? 0 : c.throttle;
		a.reverse = c.reverse ? c.throttle : 0;
		a.brake = c.brake;
		a.steer = c.steer;
		LivingMount::Input reins = held ? LivingMount::Input() : AiMountReins::Reins(a);
		LivingMount::Step(horse, kHorse, reins, 91.875f, kDt);
	}
	out.strikes = s.strikes;
	out.speed = horse.speed;
	return out;
}

static void Wander()
{
	Start unheld = WanderRideStart(false);
	Check(unheld.strikes > 0 && unheld.reversed, "an unreported seat hold reads as a wedge and backs off");
	Start held = WanderRideStart(true);
	Check(held.strikes == 0 && !held.reversed, "a reported seat hold never strikes at ride start");
	Check(held.speed > 70.0f, "the horse moves off once the hold ends");

	//a real wedge after the hold still recovers
	WanderSteer::State s;
	WanderSteer::Inputs in;
	in.dt = kDt;
	in.cruise = 5.0f;
	in.held = true;
	for (int i = 0; i < 600; i++) WanderSteer::Step(s, in);
	Check(s.stuckTime == 0 && s.strikes == 0 && s.reverseTime == 0, "ten held seconds accrue nothing");
	in.held = false;
	bool backed = false;
	for (int i = 0; i < 180 && !backed; i++) backed = WanderSteer::Step(s, in).reverse;
	Check(backed && s.strikes == 1, "released, a standing ride still backs off after the stall time");
}

static void Route()
{
	AiSteering::State s;
	s.phase = AiSteering::kDriving;
	s.route = { { 0, 1000.0f, 0 }, { 0, 3000.0f, 0 } };
	for (int i = 0; i < 600; i++) AiSteering::Step(s, 0, 0, 0, 0, 5.0f, kDt, true);
	Check(s.phase == AiSteering::kDriving && s.strikes == 0 && s.stuckTime == 0,
		"a held route ride never strikes");
	for (int i = 0; i < 200; i++) AiSteering::Step(s, 0, 0, 0, 0, 5.0f, kDt);
	Check(s.strikes == 1, "released, a standing route ride reverses");

	AiSteering::PursuitState p;
	p.phase = AiSteering::kDriving;
	AiSteering::PursuitTarget target;
	target.valid = true;
	target.y = 1000.0f;
	AiSteering::PursuitFeelers blind;
	AiSteering::PursuitTuning tuning;
	for (int i = 0; i < 600; i++) AiSteering::Pursue(p, 0, 0, 0, 0, target, blind, tuning, kDt, true);
	Check(p.phase == AiSteering::kDriving && p.strikes == 0 && p.stuckTime == 0,
		"a held chase never strikes");
	for (int i = 0; i < 200; i++) AiSteering::Pursue(p, 0, 0, 0, 0, target, blind, tuning, kDt);
	Check(p.strikes == 1, "released, a standing chase reverses");
}

int main()
{
	Wander();
	Route();
	std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}

#include "../dynamics/HoverBikePolish.h"
#include "../dynamics/FlightPlanner.h"
#include "../dynamics/HoverBikeObstacleFx.h"
#include <cstdio>
#include <limits>
#include <initializer_list>

using namespace HoverBikePolish;
static int failures;
static void Check(bool result, const char* name)
{
	std::printf("%s %s\n", result ? "PASS" : "FAIL", name);
	if (!result) ++failures;
}

static Output Settle(State& state, const Input& in, float seconds = 3, float hz = 60)
{
	Output out;
	for (int i = 0; i < int(seconds * hz); ++i) out = Update(state, in, 1 / hz);
	return out;
}

int main()
{
	{
		FlightPlanner::State flight;
		flight.admitted = true; flight.snap.powered = true;
		flight.mode = FlightPlanner::kClimbing;
		flight.candidateActive = true; flight.candidateRiseGu = 96;
		Check(HoverBikeObstacleFx::Read(flight, true, true).lift == 0,
			"unapproved climb candidates cannot light stabilisers");
		flight.plan.valid = true; flight.plan.expiry = .4f;
		flight.plan.anchorZ = 100; flight.plan.rise = 96; flight.snap.position.z = 100;
		auto approved = HoverBikeObstacleFx::Read(flight, true, true);
		Check(approved.allowed && approved.lift == 1, "approved rise lights jets before vertical motion starts");
		State fx; Input climb; climb.running = true; climb.obstacleFx = approved.allowed;
		climb.obstacleLift = approved.lift; climb.support = true; climb.gap = 47;
		Output lifting = Settle(fx, climb, .4f);
		Check(lifting.liftJet > 1 && lifting.wash > 0, "automatic lift flares downward jets and wash");
		flight.snap.position.z = 180;
		Check(HoverBikeObstacleFx::Read(flight, true, true).lift < approved.lift * .3f,
			"jets ease as the measured hull reaches the crest");
		flight.snap.position.z = 196;
		climb.obstacleLift = HoverBikeObstacleFx::Read(flight, true, true).lift;
		climb.gap = 250;
		Output crest = Settle(fx, climb, 1);
		Check(crest.liftJet < .02f && crest.wash < .03f, "crest eases lift and drops the distant ground wake");
		climb.gap = 60; climb.verticalSpeed = -3;
		Output descent = Settle(fx, climb, .2f);
		Check(descent.catchJet > .5f && descent.wash > crest.wash,
			"supported descent catches the bike and reconnects the wake");
		for (int failure = 0; failure < 7; ++failure) {
			auto denied = flight;
			denied.snap.position.z = 100;
			if (failure == 0) denied.plan.expiry = 0;
			if (failure == 1) denied.plan.tokens.bodyGeneration++;
			if (failure == 2) denied.safetyBlocked = true;
			if (failure == 3) denied.mode = FlightPlanner::kTrafficBrake;
			if (failure == 4) denied.snap.powered = false;
			auto signal = HoverBikeObstacleFx::Read(denied, failure != 5, failure != 6);
			Check(!signal.allowed && signal.lift == 0, "invalid, blocked and inactive flight cannot sustain glide FX");
		}
		climb.obstacleFx = false;
		Check(Update(fx, climb, .016f).liftJet == 0, "losing flight permission immediately kills automatic lift jets");
		flight.plan.rise = 0;
		Check(HoverBikeObstacleFx::Read(flight, true, true).lift == 0, "flat travel does not announce an obstacle climb");
	}
	Input in;
	State state;
	Output stopped = Settle(state, in);
	Check(stopped.core[0] == 0 && stopped.wash == 0, "parked cold bike is silent and dark");
	in.starting = .5f;
	Output crank = Settle(state, in, .3f);
	Check(crank.core[0] > 0 && crank.core[0] < .2f, "ignition has a restrained pre-catch glow");
	in.starting = 0; in.running = true; in.support = true; in.gap = 47;
	Check(Update(state, in, 1.f / 60).caught, "engine catch fires once");
	Check(!Update(state, in, 1.f / 60).caught, "running does not repeat catch");
	Output idle = Settle(state, in);
	in.throttle = 1;
	Output full = Settle(state, in);
	Check(full.core[0] > idle.core[0] * 5, "throttle visibly opens the jet");
	in.boost = true;
	Check(Update(state, in, 1.f / 60).boostStart, "approved boost has a single onset");
	Check(!Update(state, in, 1.f / 60).boostStart, "held boost cannot retrigger blast");
	Output boosted = Settle(state, in);
	Check(boosted.core[0] > full.core[0] * 2, "boost remains distinct at full throttle");
	in.boost = false;
	Output spent = Settle(state, in);
	Check(spent.core[0] < boosted.core[0] * .5f, "spent charge drops the afterburner while throttle stays open");
	in.steer = 1;
	Output left = Settle(state, in);
	in.steer = -1;
	Output right = Settle(state, in);
	Check(left.outer[0] > left.outer[1] && right.outer[0] < right.outer[1], "steering reverses the differential jets");
	in.brake = 1; in.speed = 20;
	Output brake = Settle(state, in);
	Check(brake.brake[0] > .7f && brake.core[0] < full.core[0], "braking lights forward jets and reduces rear thrust");
	in = Input(); in.running = true; in.support = true; in.gap = 47;
	State nearState, farState;
	float nearWash = Settle(nearState, in).wash;
	in.gap = 250;
	Check(Settle(farState, in).wash == 0 && nearWash > .3f, "wash falls away outside ground-effect reach");
	in.gap = 47; in.support = false;
	Check(Settle(farState, in).wash == 0, "unknown ground never creates wash");
	in.support = true; in.verticalSpeed = -4;
	Check(Settle(farState, in, .25f).wash > nearWash, "arresting a descent produces a wash burst");
	State catchState;
	in.gap = 95; in.verticalSpeed = -4;
	Output hardCatch = Settle(catchState, in, .3f);
	Check(hardCatch.catchJet > .4f, "downward jets flare before reaching hover height");
	State softState; in.verticalSpeed = -1;
	Check(Settle(softState, in, .3f).catchJet < hardCatch.catchJet,
		"catch brightness follows descent speed");
	in.verticalSpeed = 0;
	Check(Settle(catchState, in, 1).catchJet == 0, "settled hover ends the catch flare");
	in.verticalSpeed = -4; in.support = false;
	Check(Settle(catchState, in, .3f).catchJet == 0, "unknown ground cannot light landing jets");
	in.dodge = 1;
	Output dodgeRight = Update(catchState, in, .016f);
	Check(dodgeRight.dodge[0] > 1 && dodgeRight.dodge[1] == 0, "right dodge fires left vent");
	in.dodge = -1;
	Output dodgeLeft = Update(catchState, in, .016f);
	Check(dodgeLeft.dodge[1] > 1 && dodgeLeft.dodge[0] == 0, "left dodge fires right vent");
	in.running = false;
	Check(Update(catchState, in, .016f).dodge[1] == 0, "unpowered dodge jets stay dark");
	in = Input();
	Output coast = Settle(state, in, 2);
	Check(coast.core[0] < .02f && coast.heat > .02f, "shutdown leaves heat after the flame dies");
	Check(Settle(state, in, 22).heat < .004f, "longer cooling tail eventually goes cold");
	{
		State trail; Input cruise; cruise.running = true; cruise.speed = 5;
		Check(Settle(trail, cruise).trail == 0, "slow riding has no speed streak");
		cruise.speed = 24;
		float normal = Settle(trail, cruise).trail;
		cruise.boost = true;
		Check(Settle(trail, cruise).trail > normal * 1.7f, "boost strengthens speed streaks");
		cruise.speed = 0;
		Check(Settle(trail, cruise).trail < .001f, "stationary boost does not leave a speed trail");
		cruise.running = false;
		Check(Update(trail, cruise, .016f).trail == 0, "dismount immediately stops trail emission");
	}
	{
		State parked; Input visit; visit.parked = true; visit.greetingAllowed = true;
		visit.approachDistance = 150;
		Check(!Update(parked, visit, .016f).recognised, "loading nearby does not trigger recognition");
		visit.approachDistance = 500; Settle(parked, visit, 2);
		visit.approachDistance = 150;
		Check(Update(parked, visit, .016f).recognised, "returning after walking away triggers recognition");
		Output pulse = Settle(parked, visit, .15f);
		Check(pulse.welcome[0] > .5f && pulse.welcome[1] == 0 && pulse.catchJet == 0,
			"recognition starts with one vent and adds no landing thrust");
		int repeats = 0;
		for (int i = 0; i < 1200; ++i) repeats += Update(parked, visit, .016f).recognised;
		Check(repeats == 0, "standing nearby cannot retrigger the greeting");
		visit.approachDistance = 500; Settle(parked, visit, 2);
		visit.approachDistance = 150; visit.greetingAllowed = false;
		Check(!Update(parked, visit, .016f).recognised, "combat and driving gate recognition");
		visit.parked = false; visit.running = true;
		Output mounted = Update(parked, visit, .016f);
		Check(mounted.welcome[0] == 0 && mounted.welcome[1] == 0, "mounting cancels greeting presentation");
	}
	{
		State vents; Input run; run.running = true; Settle(vents, run);
		run.running = false; Output tail = Settle(vents, run, .5f);
		Check(tail.outer[1] > tail.outer[0] * 1.4f, "vents wind down at different rates");
	}
	for (float hz : {30.f, 60.f, 120.f}) {
		State s; Input running; running.running = true; running.throttle = 1;
		Output result = Settle(s, running, 2, hz);
		Check(std::fabs(result.core[0] - full.core[0]) < .15f, "presentation remains stable across frame rates");
		running.speed = 24;
		Check(std::fabs(Settle(s, running, 2, hz).trail - 1) < .001f, "speed trail remains stable across frame rates");
	}
	Input bad; bad.speed = std::numeric_limits<float>::quiet_NaN();
	{
		Input ride; ride.running = true; ride.speed = 24; ride.forwardSpeed = 24;
		ride.support = true; ride.gap = 47;
		State left, right;
		Settle(left, ride); Settle(right, ride);
		ride.steer = 1;
		Output onset = Update(left, ride, 1.f / 60);
		ride.steer = -1;
		Output mirror = Update(right, ride, 1.f / 60);
		Check(onset.dodge[0] > .8f && onset.dodge[1] == 0
			&& std::fabs(onset.dodge[0] - mirror.dodge[1]) < .001f,
			"hard steering fires the opposite side jet with mirrored strength");
		ride.steer = 1;
		Output held = Settle(left, ride, 1);
		Check(held.dodge[0] < .31f && held.dodge[0] > .29f,
			"holding a corner leaves a restrained stabiliser without repeated bursts");
		ride.steer = -1;
		Check(Update(left, ride, 1.f / 60).dodge[1] > .8f,
			"a steering reversal immediately fires the new outside vent");
		ride.dodge = 1;
		Check(Update(left, ride, 1.f / 60).dodge[0] >= 1.4f,
			"corner presentation cannot weaken an active dodge");
		ride.running = false;
		Output off = Update(left, ride, 1.f / 60);
		Check(off.dodge[0] == 0 && off.dodge[1] == 0 && off.wake == 0,
			"shutdown immediately ends turn jets and wake emission");
		State parked; ride = Input(); ride.running = true; ride.steer = 1;
		Check(Settle(parked, ride).dodge[0] == 0, "stationary steering cannot fire turn jets");
	}
	{
		Input ride; ride.running = true; ride.speed = 24; ride.forwardSpeed = 24;
		ride.support = true; ride.gap = 47;
		State straight, left, right;
		Output cruise = Settle(straight, ride);
		ride.yawRate = 1;
		Output clockwise = Settle(right, ride);
		ride.yawRate = -1;
		Output counter = Settle(left, ride);
		Check(cruise.wake > .99f && cruise.wakeForward < -79 && std::fabs(cruise.wakeRight) < .001f,
			"cruise wake trails the measured direction of travel");
		Check(clockwise.wakeRight < -27 && counter.wakeRight > 27
			&& std::fabs(clockwise.wakeRight + counter.wakeRight) < .001f
			&& clockwise.wakeWidth > cruise.wakeWidth + 15 && clockwise.wash > cruise.wash,
			"corners sweep wash outward and widen it symmetrically");
		ride.yawRate = 0; ride.forwardSpeed = -24;
		Check(Settle(left, ride).wakeForward > 79, "reverse travel leaves its wake ahead of the bike");
		ride.forwardSpeed = 0; ride.rightSpeed = 24;
		Output slide = Settle(left, ride);
		Check(slide.wakeRight < -79 && std::fabs(slide.wakeForward) < .01f,
			"a sideways dodge leaves wash behind measured lateral movement");
		ride.forwardSpeed = 4; ride.rightSpeed = 0; ride.speed = 4;
		Output slow = Settle(left, ride);
		Check(slow.wake > .1f && slow.trail < .001f, "slow riding has a gentle wake before speed streaks start");
		ride.throttle = 1;
		Check(Settle(left, ride, .1f).wash > slow.wash + .1f, "acceleration briefly throws up stronger wash");
		ride.support = false;
		Check(Settle(left, ride).wash < .0001f, "reactive wake cannot sustain wash without ground support");
		for (float hz : {30.f, 60.f, 144.f}) {
			State s; ride = Input(); ride.running = true; ride.speed = 24; ride.forwardSpeed = 24;
			Settle(s, ride, 2, hz);
			ride.steer = 1; ride.yawRate = 1;
			Output result = Settle(s, ride, .5f, hz);
			Check(result.dodge[0] > .33f && result.dodge[0] < .36f
				&& result.wakeRight < -27 && result.wakeWidth > 51,
				"turn flare decay and wake response remain stable across frame rates");
		}
		for (int field = 0; field < 3; ++field) {
			Input invalid = ride;
			float nan = std::numeric_limits<float>::quiet_NaN();
			if (field == 0) invalid.forwardSpeed = nan;
			if (field == 1) invalid.rightSpeed = nan;
			if (field == 2) invalid.yawRate = nan;
			Output out = Update(left, invalid, .016f);
			Check(out.wake == 0 && out.wash == 0 && out.dodge[0] == 0,
				"non-finite measured motion disables presentation");
		}
	}
	Check(Update(state, bad, .016f).core[0] == 0, "invalid input cannot reach scene transforms");
	float ratio = BoostRatio(.19f, .23f, true);
	Check(BoostRatio(.19f, .23f, false) == 1 && ratio > 1.2f && ratio < 1.22f,
		"boost uses authored power ratio and leaves normal driving unchanged");
	Check(BoostRatio(0, .23f, true) == 1 && BoostRatio(.01f, 100, true) == 1.5f,
		"invalid or extreme tuning cannot produce unbounded thrust");
	HoverDynamics::State normalMotion, boostMotion;
	auto normal = HoverDynamics::AdvancePlanar(normalMotion, 0, 0, 1, 0, 0, 0, .016f,
		43.7f, 5, 7.5f, 1.5f, 68, 34, 18, 5, 1);
	auto boost = HoverDynamics::AdvancePlanar(boostMotion, 0, 0, 1, 0, 0, 0, .016f,
		43.7f * ratio, 5, Acceleration(7.5f, ratio), 1.5f, 68, 34, 18, 5, 1);
	Check(boost.forward > normal.forward * 1.6f, "boost reaches the hover movement solver");
	FlightPlanner::Params p;
	p.clearanceGated = false;
	p.maxPlanarSpeed *= ratio;
	p.planarAccel = Acceleration(7.5f, ratio);
	FlightPlanner::State flight;
	flight.admitted = true;
	flight.snap.hasBody = true;
	flight.snap.powered = true;
	flight.snap.requestedVelocity = {50, 0, 0};
	flight.snap.velocity = {24, 0, 0};
	auto cmd = FlightPlanner::FinishFrame(flight, p, .016f);
	Check(cmd.linearVelocity.x > 24 && cmd.linearVelocity.x <= 24 + p.planarAccel * .016f + .001f,
		"flight publication admits boost with bounded acceleration");
	{
		Input idle;
		idle.running = true; idle.support = true; idle.gap = 60;
		State calm, blast;
		Output before = Settle(calm, idle);
		Settle(blast, idle);
		Input pulse = idle;
		pulse.repulse = 1;
		Output out = Update(blast, pulse, .016f);
		Check(out.outer[0] > before.outer[0] + 1.5f && out.core[1] > before.core[1] + 2
			&& out.brake[0] >= 1.2f && out.dodge[1] >= 1.4f && out.catchJet >= 1.6f,
			"a repulsor pulse flares every vent on both sides");
		Check(out.wash > before.wash + 2, "a supported repulsor pulse throws up the wash");
		Input airborne = pulse;
		airborne.support = false;
		State high;
		Settle(high, idle);
		Check(Update(high, airborne, .016f).wash < out.wash - 2, "an airborne pulse raises no ground wash");
		pulse.repulse = std::numeric_limits<float>::quiet_NaN();
		Check(Update(blast, pulse, .016f).outer[0] == 0, "a non-finite pulse is rejected");
		Output after = Update(blast, idle, .016f);
		Check(after.outer[0] < before.outer[0] + .1f, "the flare holds no state once the pulse ends");
	}
	return failures ? 1 : 0;
}

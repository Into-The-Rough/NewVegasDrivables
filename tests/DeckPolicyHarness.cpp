#include "../dynamics/DeckPolicy.h"
#include <cmath>
#include <cstdio>

static int s_failures = 0;
static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckPolicy;

static Available Full()
{
	Available a;
	for (int i = 0; i < kGroupCount; i++) a.count[i] = 1;
	a.count[kGRide] = 7;
	a.count[kGCrouch] = 6;
	a.count[kGGesture] = 3;
	return a;
}

static Decision Tick(Machine& m, const Signals& in, const Available& have, bool seen,
	std::uint8_t current = kNoGroup)
{
	Advance(m, 1.0f / 60.0f);
	return Step(m, in, 1.0f / 60.0f, have, seen, current);
}

static Decision Run(Machine& m, const Signals& in, const Available& have, float seconds,
	bool seen, std::uint8_t current = kNoGroup)
{
	Decision d;
	for (float t = 0; t < seconds; t += 1.0f / 60.0f) {
		d = Tick(m, in, have, seen, current);
		if (d.request) return d;
	}
	return d;
}

static Machine Riding()
{
	Machine m;
	m.state = kSRide;
	m.stateTime = 5.0f;
	return m;
}

int main()
{
	Available have = Full();
	Signals still;
	Signals ride;
	ride.speedMS = 4.0f;

	//standing still: stand at once, a gesture after twelve seconds, back after five
	{
		Machine m;
		Decision d = Tick(m, still, have, false);
		Check(d.request && d.state == kSStand, "a fresh machine stands at once");
		d = Run(m, still, have, 11.5f, true);
		Check(!d.request, "no gesture before twelve seconds");
		d = Run(m, still, have, 1.0f, true);
		Check(d.request && d.state == kSGesture, "a gesture after twelve seconds");
		d = Run(m, still, have, 5.5f, true);
		Check(d.request && d.state == kSStand, "the gesture yields after five seconds");
	}

	//moving off from the stand plays the start ride clip, which hands over to the ride
	{
		Machine m;
		Tick(m, still, have, true);
		Decision d = Tick(m, ride, have, true);
		Check(d.request && d.state == kSStartRide, "moving off plays the start ride");
		d = Run(m, ride, have, 2.0f, true);
		Check(!d.request && m.state == kSStartRide, "the start ride holds while its clip runs");
		Finish(m);
		d = Tick(m, ride, have, true);
		Check(d.request && d.state == kSRide && d.group == kGRide, "a finished start ride becomes the ride");
		Machine stalled;
		Tick(stalled, still, have, true);
		Tick(stalled, ride, have, true);
		Signals crawl;
		crawl.speedMS = 0.2f;
		d = Run(stalled, crawl, have, 0.5f, true);
		Check(d.request && d.state == kSStand, "a start ride with no speed gives up after 0.4s");
	}

	//a push is one stroke of the back leg: it runs its length whatever the key does, then the ride rests before the next
	{
		Machine m = Riding();
		Signals kick = ride;
		kick.kicking = true;
		Decision d = Tick(m, kick, have, true);
		Check(d.request && d.state == kSPush && d.group == kGPushR, "a kick pushes with the back leg");
		d = Run(m, ride, have, 2.0f, true, kGPushR);
		Check(!d.request && m.state == kSPush, "a released key lets the stroke finish");
		d = Run(m, kick, have, 1.0f, true, kGPushR);
		Check(d.request && d.state == kSRide, "the stroke ends in the ride though the key is held");
		d = Run(m, kick, have, 1.0f, true);
		Check(!d.request && m.state == kSRide, "the rider rests between strokes");
		d = Run(m, kick, have, 1.0f, true);
		Check(d.request && d.state == kSPush && d.group == kGPushR, "the next stroke is the back leg again");
		Signals brake = kick;
		brake.brake = true;
		d = Run(m, brake, have, 1.0f, true, kGPushR);
		Check(d.request && d.state == kSDrag, "the brake cuts a stroke short");
		Machine crouched = Riding();
		crouched.crouched = true;
		crouched.state = kSCrouch;
		d = Tick(crouched, kick, have, true);
		Check(!d.request, "a crouched rider never pushes");
		Available backOnly = have;
		backOnly.count[kGPushL] = 0;
		Machine b = Riding();
		d = Tick(b, kick, backOnly, true);
		Check(d.request && d.group == kGPushR, "the back leg's clip alone is enough to push");
		Machine slow = Riding();
		Signals calm = kick;
		calm.pushRate = 0.8f;
		Tick(slow, calm, have, true);
		d = Run(slow, calm, have, kPushStroke + 0.2f, true, kGPushR);
		Check(!d.request && slow.state == kSPush, "a slower clip holds the stroke past its own length");
		d = Run(slow, calm, have, 1.0f, true, kGPushR);
		Check(d.request && d.state == kSRide && std::fabs(PushStroke(0.8f) - kPushStroke / 0.8f) < 1e-5f, "and ends it at the slower length");
		Check(PushStroke(0) == kPushStroke && PushStroke(5.0f) == kPushStroke, "a rate out of range plays the clip as made");
		Machine sw = Riding();
		Signals switched = kick;
		switched.switched = true;
		d = Run(sw, switched, have, 3.0f, true);
		Check(!d.request && sw.state == kSRide, "a rider riding the other way round kicks in the ride pose");
	}

	//drag on the brake, balance on strain, the turn with hysteresis
	{
		Machine m = Riding();
		Signals drag = ride;
		drag.brake = true;
		Decision d = Tick(m, drag, have, true);
		Check(d.request && d.state == kSDrag, "braking at speed drags a foot");
		Machine b = Riding();
		Signals strain = ride;
		strain.balanceStrain = 0.5f;
		d = Tick(b, strain, have, true);
		Check(d.request && d.state == kSBalance, "balance strain over 0.35 plays the balance loop");
		Machine t = Riding();
		Signals turn = ride;
		turn.steer = 1.0f;
		d = Run(t, turn, have, 0.10f, true);
		Check(!d.request, "the smoothed steer takes time to reach the turn threshold");
		d = Run(t, turn, have, 0.5f, true);
		Check(d.request && d.state == kSTurnR && d.group == kGTurnR, "a held right steer turns right");
		t.stateTime = 5.0f;
		turn.steer = 0.4f;
		d = Run(t, turn, have, 1.0f, true);
		Check(!d.request, "easing to 0.4 keeps the turn through hysteresis");
		turn.steer = 0;
		d = Run(t, turn, have, 1.0f, true);
		Check(d.request && d.state == kSRide, "centring returns to the ride");
		Available straight = have;
		straight.count[kGTurnL] = straight.count[kGTurnR] = 0;
		straight.count[kGCrouchTurnL] = straight.count[kGCrouchTurnR] = 0;
		Machine s = Riding();
		turn.steer = 1.0f;
		d = Run(s, turn, straight, 1.0f, true);
		Check(!d.request && s.state == kSRide, "a pack without turn clips keeps the ride through a held steer");
		Machine p = Riding();
		p.state = kSPush;
		p.stateTime = kPushStroke + 0.1f;
		d = Run(p, turn, straight, 1.0f, true);
		Check(d.request && d.state == kSRide, "a finished stroke returns to the ride while steering without turn clips");
	}

	//crouch transitions are one-shots that set the stance when they finish
	{
		Machine m = Riding();
		Signals crouch = ride;
		crouch.crouch = true;
		Decision d = Tick(m, crouch, have, true);
		Check(d.request && d.state == kSToCrouch, "crouch input plays the to-crouch clip");
		d = Run(m, crouch, have, 1.0f, true);
		Check(!d.request && !m.crouched, "the transition holds and the stance waits for it");
		Finish(m);
		Check(m.crouched, "finishing the transition sets the crouch");
		d = Tick(m, crouch, have, true);
		Check(d.request && d.state == kSCrouch, "then the crouch loop plays");
		m.stateTime = 5.0f;
		Signals turn = crouch;
		turn.steer = -1.0f;
		d = Run(m, turn, have, 1.0f, true);
		Check(d.request && d.state == kSTurnL && d.group == kGCrouchTurnL, "a crouched turn uses the crouch turn clip");
		Machine up = Riding();
		up.crouched = true;
		up.state = kSCrouch;
		d = Tick(up, ride, have, true);
		Check(d.request && d.state == kSFromCrouch, "releasing crouch plays the from-crouch clip");
		Finish(up);
		Check(!up.crouched, "finishing it stands the rider up");
	}

	//coming to rest plays the stop, then stands
	{
		Machine m = Riding();
		Decision d = Tick(m, still, have, true);
		Check(d.request && d.state == kSStop && d.group == kGStopStand, "stopping from the ride plays the stop clip");
		Finish(m);
		d = Tick(m, still, have, true);
		Check(d.request && d.state == kSStand, "the finished stop stands");
	}

	//a pop during a ground transition is not kept waiting for it
	{
		Machine m = Riding();
		Signals coil = ride;
		coil.crouch = true;
		Decision d = Tick(m, coil, have, true);
		Check(d.request && d.state == kSToCrouch, "winding up coils the rider down");
		NotifyJump(m, have, false, 0.6f);
		Signals up = ride;
		up.airborne = true;
		d = Tick(m, up, have, true);
		Check(d.request && d.state == kSJumpStart && m.crouched, "the pop takes the floor from the coil");
	}

	//a stop that the board rolls out of hands the rider straight back to the ride
	{
		Machine m = Riding();
		Decision d = Tick(m, still, have, true);
		Check(d.request && d.state == kSStop, "a stall plays the stop clip");
		Signals crawl = still;
		crawl.speedMS = 0.9f;
		d = Run(m, crawl, have, 0.5f, true);
		Check(!d.request && m.state == kSStop, "the stop holds while the board only creeps");
		Signals away = ride;
		away.speedMS = 2.0f;
		d = Tick(m, away, have, true);
		Check(d.request && d.state == kSRide, "rolling again leaves the stop for the ride at once");
	}

	//a jump: start pop, air pose, landing by severity, the land clip, then the ride
	{
		Machine m = Riding();
		NotifyJump(m, have, false, 0.5f);
		Signals air = ride;
		air.airborne = true;
		Decision d = Tick(m, air, have, true);
		Check(d.request && d.state == kSJumpStart, "a jump plays the jump start");
		d = Run(m, air, have, 0.25f, true);
		Check(!d.request, "the pop holds for 0.3s");
		d = Run(m, air, have, 0.2f, true);
		Check(d.request && d.state == kSAir && d.group == kGAirNormal, "then the normal air pose");
		Machine flip = Riding();
		NotifyJump(flip, have, true, 0.5f);
		Check(flip.airGroup == kGAirFlip, "a flip picks the flip pose");
		Machine roll = Riding();
		NotifyJump(roll, have, false, 1.0f);
		Check(roll.airGroup == kGAirRoll, "a ride's first long flight takes a roll pose");
		NotifyJump(roll, have, false, 1.0f);
		Check(roll.airGroup == kGAirNormal, "the next long flight stays normal");
		NotifyJump(roll, have, false, 0.5f);
		NotifyJump(roll, have, true, 1.0f);
		NotifyJump(roll, have, false, 1.0f);
		Check(roll.airGroup == kGAirRoll, "short hops and flips do not take a long flight's turn");
		Available noRoll = have;
		noRoll.count[kGAirRoll] = 0;
		Machine plainAir = Riding();
		NotifyJump(plainAir, noRoll, false, 1.0f);
		Check(plainAir.airGroup == kGAirNormal, "a pack without roll poses keeps the normal one");
		Check(NotifyLanding(m, have, 0.7f) && m.landGroup == kGLandHard, "a hard landing picks the hard land");
		Signals ground = ride;
		d = Tick(m, ground, have, true);
		Check(d.request && d.state == kSLand && d.group == kGLandHard, "the land clip plays at once");
		d = Run(m, ground, have, 1.0f, true);
		Check(!d.request, "the land clip holds the floor");
		Finish(m);
		d = Tick(m, ground, have, true);
		Check(d.request && d.state == kSRide, "and the ride resumes");
		Machine idle = Riding();
		Check(!NotifyLanding(idle, have, 0.3f), "a landing with no flight in progress is ignored");
		Machine soft = Riding();
		NotifyJump(soft, have, false, 0.3f);
		NotifyLanding(soft, have, 0.3f);
		Check(soft.landGroup == kGLandSoft, "a middling landing is soft");
		Machine touch = Riding();
		NotifyJump(touch, have, false, 0.3f);
		NotifyLanding(touch, have, 0.05f);
		Check(touch.landGroup == kGLandTouch, "a light landing is a touch");
	}

	//an unjumped drop reads as flight after 0.3s, and lost air clears on the ground
	{
		Machine m = Riding();
		Signals air = ride;
		air.airborne = true;
		Decision d = Run(m, air, have, 0.25f, true);
		Check(!d.request && !m.airLatched, "a short drop is not flight");
		d = Run(m, air, have, 0.2f, true);
		Check(d.request && d.state == kSAir && m.airLatched, "sustained air latches the air pose");
		d = Run(m, ride, have, 0.3f, true);
		Check(!m.airLatched && m.state != kSAir, "ground contact for 0.25s drops the latch");
	}

	//long loops rotate their variants every nine seconds when there is more than one
	{
		Machine m = Riding();
		Decision d = Run(m, ride, have, 8.5f, true);
		Check(!d.request, "no rotation before nine seconds");
		d = Run(m, ride, have, 1.0f, true);
		Check(d.request && d.state == kSRide && d.group == kGRide, "the ride rotates its variant after nine seconds");
		Available single = have;
		single.count[kGRide] = 1;
		Machine one = Riding();
		d = Run(one, ride, single, 12.0f, true);
		Check(!d.request, "a single variant never rotates");
	}

	//missing clips fall back
	{
		Available bare;
		bare.count[kGStand] = bare.count[kGRide] = bare.count[kGAirNormal]
			= bare.count[kGLandSoft] = bare.count[kGLandHard] = 1;
		Machine m;
		Tick(m, still, bare, true);
		Decision d = Run(m, ride, bare, 1.0f, true);
		Check(d.request && d.state == kSRide, "no start ride clip, moving off rides after the settle");
		Signals kick = ride;
		kick.kicking = true;
		m.stateTime = 5.0f;
		d = Tick(m, kick, bare, true);
		Check(!d.request, "no push clips, a kick keeps the ride");
		Signals crouch = ride;
		crouch.crouch = true;
		d = Tick(m, crouch, bare, true);
		Check(m.crouched && !d.request && m.state == kSRide,
			"no crouch clips, the stance flips silently and the ride stays");
		d = Tick(m, still, bare, true);
		Check(d.request && d.state == kSStand, "no stop clip, coming to rest stands");
	}

	//the rider's height follows the clip on the channel
	{
		float level = 0, most = 0;
		for (int i = 0; i < 60; i++) {
			float next = FollowFootLevel(level, kGRide, 1.0f / 60.0f);
			if (next - level > most) most = next - level;
			level = next;
		}
		Check(std::fabs(level - FootLevel(kGRide)) < 0.01f, "a second into the ride the rider sits at its foot level");
		Check(most < 0.3f, "taken in steps under a third of a unit");
		Check(FollowFootLevel(level, kNoGroup, 1.0f / 60.0f) == level, "between clips the level holds");
		Check(FollowFootLevel(level, kGRide, 0) == level && FollowFootLevel(level, kGRide, NAN) == level, "a bad frame holds it");
		float slow = 0, fast = 0;
		for (int i = 0; i < 6; i++) slow = FollowFootLevel(slow, kGCrouch, 1.0f / 30.0f);
		for (int i = 0; i < 29; i++) fast = FollowFootLevel(fast, kGCrouch, 1.0f / 145.0f);
		Check(std::fabs(slow - fast) < 0.01f, "30 and 145 frames a second settle alike");
		Check(FootLevel(kGStand) == 0 && FootLevel(kGAirNormal) == 0 && FootLevel(kGJumpStart) == FootLevel(kGRide)
				&& FootLevel(kGLandHard) == FootLevel(kGRide) && FootLevel(kGPushL) == FootLevel(kGRide),
			"the stand and air poses keep the trim, a push, a jump and a landing stand at the ride's level");
	}

	//a grind takes the rider from the air at once, swallows the landing it lands as, and lets go at once
	{
		Machine m = Riding();
		Signals air = ride;
		air.airborne = true;
		NotifyJump(m, have, false, 0.6f);
		Tick(m, air, have, true);
		Finish(m);
		Run(m, air, have, 0.1f, true);
		Check(m.state == kSAir, "the board is in the air");
		Signals rail = ride;
		rail.grinding = true;
		Decision d = Tick(m, rail, have, true);
		Check(d.request && d.state == kSGrind && d.group == kGBalance, "a board along its rail balances in the riding stance at once");
		Check(NotifyLanding(m, have, 0.3f) == false, "the rail landing is no landing to play");
		d = Run(m, rail, have, 3.0f, true, kGBalance);
		Check(!d.request && m.state == kSGrind, "the grind holds while it lasts, with no variant turns");
		Signals wound = rail;
		wound.crouch = true;
		d = Tick(m, wound, have, true, kGBalance);
		Check(d.request && d.state == kSGrind && d.group == kGCrouch, "winding the jump up on the rail crouches");
		d = Tick(m, rail, have, true, kGCrouch);
		Check(!d.request, "a pose holds a quarter second before the next");
		d = Run(m, rail, have, 0.5f, true, kGCrouch);
		Check(d.request && d.group == kGBalance && Facing(d.group, m.railAcross) == 0, "letting go stands up again, facing with the board");
		Signals steered = rail;
		steered.steer = -1;
		d = Run(m, steered, have, 1.0f, true, kGBalance);
		Check(!d.request, "a board along its rail has no lean");
		d = Tick(m, air, have, true);
		Check(d.request && d.state == kSRide, "leaving the rail lets go at once");

		Signals slide = rail;
		slide.railAcross = 1;
		Machine across = Riding();
		d = Tick(across, slide, have, true);
		Check(d.request && d.state == kSGrind && d.group == kGGrind && across.railAcross == 1, "a board across its rail takes the rail stance");
		Check(Facing(kGGrind, 1) == -kQuarter && Facing(kGGrind, -1) == kQuarter && Facing(kGGrindCrouchLeanR, -1) == kQuarter,
			"the rider turns a quarter toward the side that leads");
		Check(Facing(kGRide, 1) == 0 && Facing(kGBalance, 1) == 0 && Facing(kGAirNormal, -1) == 0 && Facing(kNoGroup, 1) == 0,
			"and faces with the board in every other pose");
		Signals leanLeft = slide;
		leanLeft.steer = -1;
		d = Run(across, leanLeft, have, 1.0f, true, kGGrind);
		Check(d.request && d.group == kGGrindLeanL, "a held left key leans left");
		Signals leanRight = slide;
		leanRight.steer = 1;
		d = Run(across, leanRight, have, 1.0f, true, kGGrindLeanL);
		Check(d.request && d.group == kGGrindLeanR, "the right key leans right");
		Signals low = slide;
		low.crouch = true;
		d = Run(across, low, have, 1.0f, true, kGGrindLeanR);
		Check(d.request && d.group == kGGrindCrouch, "winding the jump up crouches on the rail");
		Signals lowLeft = low;
		lowLeft.steer = -1;
		d = Run(across, lowLeft, have, 1.0f, true, kGGrindCrouch);
		Check(d.request && d.group == kGGrindCrouchLeanL, "and leans crouched");
		Available noLean = have;
		noLean.count[kGGrindLeanL] = noLean.count[kGGrindCrouch] = 0;
		Machine stiff = Riding();
		Tick(stiff, slide, noLean, true);
		d = Run(stiff, leanLeft, noLean, 1.0f, true, kGGrind);
		Check(!d.request, "a pack without the lean keeps the rail stance");
		d = Run(stiff, low, noLean, 1.0f, true, kGGrind);
		Check(!d.request, "and without the rail crouch too");
		{
			float slow = 0, fast = 0;
			for (int i = 0; i < 30; i++) slow = FollowFacing(slow, kGGrind, 1, 1.0f / 30.0f);
			for (int i = 0; i < 145; i++) fast = FollowFacing(fast, kGGrind, 1, 1.0f / 145.0f);
			Check(std::fabs(slow - fast) < 0.01f && std::fabs(slow + kQuarter) < 0.01f, "the turn settles in a second at any frame rate");
			float held = FollowFacing(0.7f, kNoGroup, 1, 0.016f);
			Check(held == 0.7f && FollowFacing(0.7f, kGGrind, 1, 0) == 0.7f, "with no clip or no time the turn holds");
			float back = 0.7f;
			for (int i = 0; i < 60; i++) back = FollowFacing(back, kGAirNormal, 1, 1.0f / 60.0f);
			Check(std::fabs(back) < 0.01f, "off the rail the rider turns back to the board");
			for (int i = 0; i < 60; i++) back = FollowFacing(back, kGAirNormal, 1, 1.0f / 60.0f);
			Check(back == 0, "and ends square to it");
		}

		Machine hard = Riding();
		hard.airLatched = true;
		NotifyLanding(hard, have, 0.8f);
		d = Tick(hard, ride, have, true);
		Check(d.request && d.state == kSLand, "a hard landing plays");
		d = Tick(hard, rail, have, true);
		Check(d.request && d.state == kSGrind && !hard.landPending, "a grind cuts a landing clip short");
		Machine popped = Riding();
		Tick(popped, rail, have, true);
		NotifyJump(popped, have, false, 0.6f);
		d = Tick(popped, air, have, true);
		Check(d.request && d.state == kSJumpStart, "a pop off the rail plays its jump start");
		Available none = have;
		none.count[kGBalance] = none.count[kGRide] = 0;
		Machine bare = Riding();
		d = Run(bare, rail, none, 1.0f, true);
		Check(bare.state != kSGrind, "with no clip for the rail the rider keeps what it had");
		Available lone = have;
		lone.count[kGBalance] = 0;
		Machine fallback = Riding();
		d = Tick(fallback, rail, lone, true);
		Check(d.request && d.state == kSGrind && d.group == kGRide, "without the balance pose a board along its rail keeps the riding stance");
		Check(FootLevel(kGGrind) == 2.0f && FootLevel(kGGrindCrouch) == 3.9f && FootLevel(kGGrindLeanL) == FootLevel(kGGrindLeanR)
				&& FootLevel(kGGrindCrouchLeanL) == FootLevel(kGGrindCrouchLeanR),
			"the rail poses stand their own heights over the deck, a lean the same either way");
	}

	//the upper body is drawn part of the way back to the riding stance in the clips that throw it about
	{
		Check(Calm(kGRide) == 0 && Calm(kGStand) == 0 && Calm(kGCrouch) == 0 && Calm(kGToCrouch) == 0 && Calm(kGGrind) == 0
				&& Calm(kGGrindLeanL) == 0 && Calm(kGGesture) == 0 && Calm(kNoGroup) == 0,
			"the stances, the crouch, the rail poses and a standing gesture are held as made");
		Check(Calm(kGPushL) == Calm(kGPushR) && Calm(kGPushL) > Calm(kGLandHard) && Calm(kGLandHard) > Calm(kGAirNormal) && Calm(kGAirNormal) > 0
				&& Calm(kGPushL) < 1.0f,
			"a push is calmed most, a landing less, an air pose least, none of them all the way");
		float slow = 0, fast = 0;
		for (int i = 0; i < 30; i++) slow = FollowCalm(slow, kGPushL, 1.0f / 30.0f);
		for (int i = 0; i < 145; i++) fast = FollowCalm(fast, kGPushL, 1.0f / 145.0f);
		Check(slow == Calm(kGPushL) && fast == Calm(kGPushL), "the calming settles in a second at any frame rate");
		Check(FollowCalm(0.3f, kNoGroup, 0.016f) == 0.3f && FollowCalm(0.3f, kGPushL, 0) == 0.3f, "with no clip or no time it holds");
		for (int i = 0; i < 90; i++) slow = FollowCalm(slow, kGRide, 1.0f / 60.0f);
		Check(slow == 0, "back in the stance it lets go altogether");
	}

	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	std::puts("deck policy passed");
	return 0;
}

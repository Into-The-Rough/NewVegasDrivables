#include "../drivables/RecoveryPolicy.h"
#include <cstdio>
#include <limits>

using namespace RecoveryPolicy;
static unsigned failures = 0;
static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) ++failures;
}

static Sample Ground()
{
	Sample in;
	in.vehicle = 1; in.cell = 2; in.world = 3;
	in.available = in.valid = in.supported = in.stableWheels = in.powered = true;
	return in;
}

static void Run(State& state, const Sample& in, unsigned frames, bool fade = false)
{
	for (unsigned i = 0; i < frames; ++i) Observe(state, in, 0.05f, fade);
}

static void Stuck(State& state, Sample in)
{
	in.forward = 1;
	Run(state, in, 20);
}

int main()
{
	State state;
	Sample in = Ground();
	in.race = true; in.up = 0.1f; in.stableWheels = false;
	Run(state, in, 9);
	Check(Classify(state, in).action == Action::None, "overturned racer must settle for half a second");
	Run(state, in, 2);
	Check(Classify(state, in).action == Action::Right, "settled overturned racer can be righted in place");
	state = {}; in.speed = 1.5f;
	Run(state, in, 11);
	Check(Classify(state, in).action == Action::Right, "a racer still sliding on its roof under two metres per second is righted");
	in.speed = 2.5f;
	Check(Classify(state, in).reason == Reason::Moving, "a racer sliding faster than that is still moving");
	in.speed = 0; state = {}; Run(state, in, 11);
	in.powered = false;
	Check(Classify(state, in).action == Action::Right, "righting does not require fuel or a running engine");
	in.speed = 2;
	Check(Classify(state, in).action == Action::None, "moving overturned racer cannot recover");
	in.speed = 0; in.angular = 3;
	Run(state, in, 140);
	Check(Classify(state, in).action == Action::None, "spinning racer must settle instead of resetting");
	in.angular = 0; in.supported = false;
	Check(Classify(state, in).action == Action::None, "airborne overturned racer cannot recover");
	in.supported = true; in.up = 1; in.forward = 1; in.powered = true;
	Run(state, in, 60);
	Check(Classify(state, in).action == Action::None, "upright racer cannot request a reset or backtrack");
	state = {}; in = Ground();
	Run(state, in, 40);
	Check(Classify(state, in).reason == Reason::Healthy && state.count == 1, "healthy stop refused; initial supported breadcrumb");
	in.speed = 10;
	Run(state, in, 80);
	Check(Classify(state, in).action == Action::None, "motion always blocks ordinary rescue");
	in = Ground(); in.forward = 1;
	state = {};
	Run(state, in, 19);
	Check(Classify(state, in).action == Action::None, "less than one second cannot qualify a fresh stuck request");
	Run(state, in, 1);
	Check(Classify(state, in).action == Action::Backtrack && state.reverseTime == 0,
		"one second forward without progress qualifies without a second settling wait");
	state = {};
	in.forward = 0; in.reverse = 1;
	Run(state, in, 20);
	Check(Classify(state, in).action == Action::Backtrack && state.forwardTime == 0,
		"one second reverse alone also qualifies");
	state = {};
	in.forward = 1;
	in.reverse = 1;
	Run(state, in, 200);
	Check(Classify(state, in).action == Action::None, "simultaneous forward/reverse cannot manufacture effort");
	state = {}; in = Ground(); Run(state,in,50);
	state.demand = .47f;
	Check(Classify(state,in).action==Action::None, "settled vehicle still needs half a second of failed driving effort");
	state.demand=.5f;
	Check(Classify(state,in).action==Action::Backtrack, "half a second of effort starts escape without a reset stage");
	state.demand=.62f;
	Check(Classify(state,in).action==Action::Backtrack, "logged 0.62-second attempt qualifies on the first press");
	state.demand=.86f;
	Check(Classify(state,in).action==Action::Backtrack, "logged 0.86-second attempt does not require more button presses");
	state = {};
	Stuck(state, Ground());
	Check(Classify(state, state.latest).action == Action::Backtrack, "sustained genuine attempts qualify directly for escape");
	Check(!LooksStuck(state), "a second of effort is not yet worth a hint");
	{
		State edge;
		Sample trying = Ground();
		Run(edge, trying, 30);
		edge.demand = 0.4999f;
		Check(Classify(edge, edge.latest).action == Action::Backtrack, "a frame short of half a second is the same proof");
		edge.demand = 0.45f;
		Check(Classify(edge, edge.latest).action == Action::None, "a real shortfall is still refused");
	}
	{
		State patch;
		Run(patch, Ground(), 30);
		Pose first = {0, 0, 0, 0}, landed = {70, 0, 0, 0};
		Committed(patch, Action::Backtrack, first, landed);
		Check(Avoided(patch, {35, 60, 0, 0}) == false && Avoided(patch, first) && Avoided(patch, landed),
			"a first recovery avoids only the two spots it used");
		Pose again = {78, 0, 0, 0}, next = {300, 0, 0, 0};
		Committed(patch, Action::Backtrack, again, next);
		Check(patch.restuck == 1 && Avoided(patch, {78 + 140, 0, 0, 0}) && !Avoided(patch, {78 + 160, 40, 0, 0}),
			"stuck again beside the last destination avoids the patch around it");
		Pose third = {305, 0, 0, 0};
		Committed(patch, Action::Backtrack, third, {900, 0, 0, 0});
		Check(patch.restuck == 2 && Avoided(patch, {305 + 290, 0, 0, 0}), "each repeat widens the avoided patch");
		Committed(patch, Action::Backtrack, {5000, 0, 0, 0}, {5100, 0, 0, 0});
		Check(patch.restuck == 0, "getting stuck somewhere new starts over");
		for (unsigned i = 0; i < 12; ++i) Committed(patch, Action::Backtrack, {5100.0f + i, 0, 0, 0}, {5100.0f + i, 0, 0, 0});
		Check(patch.avoid[1].radius <= kRestuckMaximumRadius, "the patch stops widening at its limit");
	}
	{
		State armed;
		Sample parked = Ground();
		Run(armed, parked, 30);
		armed.armed = kArmSeconds;
		Check(!ArmedReady(armed), "an armed press waits for proof instead of recovering a healthy car");
		Sample trying = parked;
		trying.forward = 1;
		Run(armed, trying, 11);
		Check(ArmedReady(armed), "half a second of driving without moving fires the armed press");
		armed.armed = kArmSeconds;
		trying.combat = true;
		Run(armed, trying, 1);
		Check(!ArmedReady(armed), "an armed press never fires in combat");
		State late;
		Run(late, parked, 30);
		late.armed = kArmSeconds;
		Run(late, parked, (unsigned)(kArmSeconds / 0.05f) + 1);
		trying = parked;
		trying.forward = 1;
		Run(late, trying, 11);
		Check(!ArmedReady(late) && late.armed == 0, "an armed press lapses after its window");
		State freed;
		Run(freed, parked, 30);
		freed.armed = kArmSeconds;
		Sample drove = parked;
		drove.pose.x += 40;
		Run(freed, drove, 1);
		Check(freed.armed == 0, "driving out cancels the armed press");
	}
	{
		State hinted;
		Sample trying = Ground();
		trying.forward = 1;
		Run(hinted, trying, 50);
		Check(LooksStuck(hinted), "two seconds of driving without moving earns the recover hint");
		trying.combat = true;
		Run(hinted, trying, 1);
		Check(Classify(hinted, trying).reason == Reason::Combat && !LooksStuck(hinted),
			"a stuck car in combat is neither recovered nor hinted");
		trying.up = 0.1f;
		trying.forward = 0;
		Run(hinted, trying, 30);
		Check(Classify(hinted, trying).reason == Reason::Combat, "an upturned car in combat is not righted either");
	}
	Pose origin = state.latest.pose, moved = {origin.x + 140, origin.y, origin.z, origin.yaw};
	Committed(state, Action::Backtrack, origin, moved);
	Check(Classify(state, state.latest).action == Action::None, "committed escape consumes the previous effort");
	Check(Avoided(state, origin) && Avoided(state, moved) && !Avoided(state, {origin.x + 70, origin.y, origin.z, 0}),
		"a recovery's origin and destination are avoided, the ground between them is not");
	Stuck(state, Ground());
	Check(Classify(state, state.latest).action == Action::Backtrack, "a new snag qualifies directly without an in-place reset");
	Committed(state, Action::Backtrack, origin, origin);
	Stuck(state, Ground());
	Check(Avoided(state, origin) && Classify(state, state.latest).action == Action::Backtrack,
		"an in-place reseat is remembered across another stuck attempt in place");
	ClearAttempt(state);
	Check(Avoided(state, origin), "clearing the attempt keeps the recent recoveries");
	Run(state, Ground(), (unsigned)(kAvoidSeconds / 0.05f) + 2);
	Check(!Avoided(state, origin), "recent recoveries expire");
	for (unsigned i = 0; i < kAvoidCapacity + 3; ++i) Avoid(state, {1000.0f * i, 0, 0, 0});
	Check(state.avoidCount == kAvoidCapacity && Avoided(state, {1000.0f * (kAvoidCapacity + 2), 0, 0, 0}),
		"the avoid list keeps the newest entries in fixed capacity");
	Avoid(state, {std::numeric_limits<float>::quiet_NaN(), 0, 0, 0});
	Check(state.avoidCount == kAvoidCapacity, "an invalid pose is never remembered");
	Committed(state, Action::Reset, origin, origin);
	Check(state.resetTried, "a physics reset is not a move and leaves the avoid list alone");
	in = Ground(); in.pose.x = 36;
	Run(state, in, 1);
	Check(state.demand == 0, "actual progress clears recovery permission");
	state = {};
	in = Ground(); in.braked = true;
	Stuck(state, in);
	Check(Classify(state, in).action == Action::None, "brakes cannot manufacture stuck evidence");
	in.braked = false; in.powered = false;
	Stuck(state, in);
	Check(Classify(state, in).action == Action::None, "no propulsion is not a physics fault");
	state = {}; in = Ground(); in.forward = 1;
	Run(state, in, 5);
	in.braked = true;
	Run(state, in, 200);
	Check(Classify(state, in).action == Action::None && state.demand > 0.24f && state.demand < 0.26f,
		"braking pauses partial effort without adding time or discarding it");
	in.braked = false;
	Run(state, in, 10);
	Check(Classify(state, in).action == Action::Backtrack, "effort resumes after releasing the brake");
	in.forward = 0; in.braked = true;
	Run(state, in, 200);
	Check(Classify(state, in).action == Action::Backtrack, "holding the brake after earning recovery preserves permission");
	in.braked = false;
	Run(state, in, 161);
	Check(Classify(state, in).action == Action::Backtrack, "a pause in place keeps the proof the car is stuck");
	state = {}; in = Ground(); in.forward = 1;
	Run(state, in, 10);
	in.forward = 0; in.reverse = 1;
	Run(state, in, 10);
	Check(Classify(state, in).action == Action::Backtrack, "forward and reverse effort can combine into one second");
	state = {}; in = Ground(); in.forward = 1; in.vertical = 0.9f; in.angular = 0.8f;
	Run(state, in, 20);
	Check(Classify(state, in).action == Action::Backtrack, "small grounded bounce and rocking do not erase stuck effort");
	Check(state.count == 0, "rocking tolerance does not weaken stable destination capture");
	in.vertical = 1.25f;
	Check(Classify(state, in).reason == Reason::Settling, "large grounded bounce asks to settle rather than stop driving");
	in.vertical = 0; in.transient = true;
	Check(Classify(state, in).reason == Reason::Settling, "active jump or landing response still blocks recovery");
	float earned = state.demand;
	Run(state, in, 20);
	Check(state.demand == earned, "landing transients neither build nor erase stuck effort");
	state = {}; in = Ground(); in.reverse = 1; in.up = .99f;
	in.vertical = .29f; in.angular = .15f;
	const float rocking[] = {.42f,.69f,.39f,.53f,.37f,.65f};
	for (unsigned i=0; i<30; ++i) {
		in.speed=rocking[i%6]; in.pose.x=(i%2)*.1f;
		Observe(state,in,.05f,false);
	}
	Check(Classify(state,in).action==Action::Backtrack,
		"logged grounded tree rocking counts failed reverse effort below the live motion cutoff");
	state={}; in=Ground(); in.reverse=1; Run(state,in,5);
	in.speed=1.1f; Run(state,in,1);
	Check(Classify(state,in).action==Action::None && state.demand>.24f,
		"a velocity spike without displacement blocks live recovery but preserves failed effort");
	in.speed=.65f; Run(state,in,20);
	Check(Classify(state,in).action==Action::Backtrack,
		"contact jitter can settle and recover without restarting failed effort");
	state={}; in=Ground(); in.reverse=1; in.speed=.8f;
	for (unsigned i=0;i<40;++i) { in.pose.x+=2.8f; Observe(state,in,.05f,false); }
	Check(state.demand<kStuckEffortSeconds,
		"real grounded progress still clears effort below the speed cutoff");
	state = {}; in = Ground(); in.forward = 1; in.speed = 0.4f;
	for (unsigned i = 0; i < 20; ++i) {
		in.pose.x += 1.4f;
		Observe(state, in, 0.05f, false);
	}
	Check(Classify(state, in).action == Action::Backtrack, "minor creep within half a metre tolerates one second of effort");
	Run(state, in, 10, true);
	Check(Classify(state, in).action == Action::Backtrack, "fade cannot add effort or discard an immobilised request");
	in.pose.x += 36;
	Run(state, in, 1);
	Check(Classify(state, in).action == Action::None, "meaningful progress clears earned recovery even below the speed cutoff");
	state = {}; in = Ground(); Stuck(state, in);
	in.speed = 1;
	Check(Classify(state, in).reason == Reason::Moving, "live motion cutoff remains one metre per second");
	in.speed = 0; in.supported = in.stableWheels = false; in.vertical = -0.9f;
	Check(Classify(state, in).reason == Reason::Airborne, "grounded rocking tolerance never permits an unsupported slow fall");
	float before = state.demand;
	Run(state, in, 20);
	Check(state.demand == before && Classify(state, in).reason == Reason::Airborne,
		"a slow fall adds no effort and cannot recover while it lasts");
	in.pose.z -= 40;
	Run(state, in, 1);
	Check(state.demand == 0, "a fall that carries the car clear of the spot ends its proof");
	state = {};
	in = Ground(); in.up = -1; in.stableWheels = false;
	Run(state, in, 19);
	Check(Classify(state, in).action == Action::None, "rollover still needs one second to subside");
	Run(state, in, 1);
	Check(Classify(state, in).action == Action::Right, "settled grounded rollover rights in place");
	state = {}; in.angular = 0.8f; in.vertical = 0.9f;
	Run(state, in, 20);
	Check(Classify(state, in).action == Action::Right, "a flipped car can recover while gently rocking");
	in.angular = 1.5f;
	Check(Classify(state, in).action == Action::None, "an active tumble still cannot be cancelled");
	in.supported = false; in.vertical = -2;
	Run(state, in, 200);
	Check(Classify(state, in).action == Action::None, "airborne rollover cannot cancel a fall");
	state = {};
	in = Ground(); in.angular = 4; in.stableWheels = false;
	Run(state, in, 140);
	Check(Classify(state, in).reason == Reason::Spin, "persistent neutral grounded spin qualifies");
	in.vertical = 0.9f;
	Check(Classify(state, in).action == Action::None, "spin escape keeps its strict live vertical-motion guard");
	in.vertical = 0;
	in.speed = 0.5f;
	Check(Classify(state, in).action == Action::None, "spin escape keeps its strict live translation guard");
	in.speed = 0;
	in.angular = 2.5f;
	Run(state, in, 1);
	Check(Classify(state, in).action == Action::None, "decaying spin loses fault qualification");
	state = {};
	in = Ground(); Run(state, in, 40);
	in.supported = in.stableWheels = false; in.vertical = -40; in.pose.z = -5000;
	Run(state, in, 220);
	Check(Classify(state, in).action == Action::None, "long fall with floor below stays blocked");
	in.noFloor = true;
	Run(state, in, 170);
	Check(Classify(state, in).reason == Reason::Void, "long descent plus missing floor and trusted history qualifies");
	in.flight = true;
	Check(Classify(state, in).action == Action::None, "flight exception cannot use void escape");
	in.flight = false; in.race = true;
	Check(Classify(state, in).action == Action::None, "race exception cannot use void escape");
	in.race = false; in.noFloor = false;
	Check(Classify(state, in).action == Action::None, "newly detected floor cancels void recovery at commit");
	in.noFloor = true; state.count = 0;
	Check(Classify(state, in).action == Action::None, "no history means no guessed void destination");
	state = {}; in = Ground(); Run(state, in, 40);
	in.cell = 4; Run(state, in, 1);
	Check(state.count == 1, "crossing an exterior cell border keeps the places driven");
	in.world = 0;
	Run(state, in, 1);
	in.cell = 5;
	Run(state, in, 1);
	Check(state.count == 0, "a different interior cell clears previous destinations");
	in.world = 3;
	in.cell = 2;
	state = {}; in = Ground(); Run(state, in, 40);
	in.pose.x = 140; Run(state, in, 1);
	Check(state.count == 2, "grounded progress appends a value-only breadcrumb");
	in.supported = false; in.stableWheels = false; in.vertical = -2;
	Run(state, in, 10);
	Check(state.count == 2, "airborne samples cannot poison history");
	in = Ground(); in.pose.x = 280; Run(state, in, 40);
	Check(state.count == 3, "places either side of a jump are both kept, each is a place the car stood");
	state.time += 121;
	Check(!UsableTrail(state, 0), "old destinations expire");
	state = {}; in = Ground(); Stuck(state, in);
	Sample freed = state.latest; freed.speed = 2;
	Check(Classify(state, freed).action == Action::None, "live motion cancels pending recovery");
	Run(state, in, 20, true);
	Check(Classify(state, in).action == Action::Backtrack, "suppressed fade input preserves proved stuck evidence");
	in.powered = false;
	Check(Classify(state, in).action == Action::None, "engine cut at commit cancels stuck recovery");
	in.powered = true;
	in.valid = false; in.pose.x = std::numeric_limits<float>::quiet_NaN();
	Check(Classify(state, in).reason == Reason::Invalid, "invalid transform is separated from ordinary rescue");
	in.available = false;
	Check(Classify(state, in).action == Action::None, "missing body cannot masquerade as invalid-transform permission");
	state = {}; in = Ground(); Run(state, in, 40);
	in.speed = std::numeric_limits<float>::quiet_NaN();
	Check(Classify(state, in).reason == Reason::Invalid, "malformed telemetry fails validation even with a stale valid flag");
	state = {}; in = Ground(); Stuck(state, in);
	state.pending = Classify(state, state.latest);
	in.cell = 9;
	in.pose.x += 5000;
	Run(state, in, 1, true);
	Check(Classify(state, in).action == Action::None, "travel within the worldspace during the fade leaves no permission");
	in.world = 9;
	Run(state, in, 1, true);
	Check(state.pending.action == Action::None && Classify(state, in).action == Action::None,
		"travel to another worldspace during the fade invalidates pending permission");
	state = {}; in = Ground(); in.up = 0.75f; in.stableWheels = false; Stuck(state, in);
	Check(Classify(state, in).action == Action::Backtrack && Classify(state, in).reason == Reason::Stuck,
		"a car tilted on a rock between flipped and level is stuck, not healthy");
	state = {}; in = Ground(); in.up = 0.66f; Stuck(state, in);
	Check(Classify(state, in).reason == Reason::Stuck, "the stuck band reaches down to the flipped limit");
	state = {}; in = Ground(); in.up = 0.6f; Stuck(state, in);
	Check(Classify(state, in).reason == Reason::Flipped, "below the flipped limit the car is righted instead");
	state = {}; in = Ground(); in.up = 0.75f; Run(state, in, 20);
	Check(Classify(state, in).reason == Reason::Healthy, "a tilted car nobody tried to drive is still told to try driving");
	std::printf("%u failures\n", failures);
	return failures ? 1 : 0;
}

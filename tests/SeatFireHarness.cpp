#include "drivables/SeatFirePolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Drivables::SeatFirePolicy;

static bool Near(float a, float b, float tolerance = 1e-4f) { return std::fabs(a - b) <= tolerance; }

//gamebryo NiMatrix3::MakeZRotation 0x4A0C90: m[0]=cos, m[1]=sin, m[3]=-sin, m[4]=cos, acting on column vectors
static Vec ZRotate(float angle, const Vec& v)
{
	float c = std::cos(angle), s = std::sin(angle);
	return {c * v.x + s * v.y, -s * v.x + c * v.y, v.z};
}

static void Frame()
{
	//the seated body is turned by MakeZRotation(90 + yaw): its forward +y lands on Facing, its right +x on the ride's -y
	for (float yaw = -180; yaw <= 180; yaw += 7.5f) {
		Vec forward = ZRotate(1.5707963268f + yaw * kRadians, {0, 1, 0});
		Vec right = ZRotate(1.5707963268f + yaw * kRadians, {1, 0, 0});
		Vec f = Facing(yaw), left = LeftOf(f);
		assert(Near(forward.x, f.x) && Near(forward.y, f.y));
		assert(Near(right.x, -left.x) && Near(right.y, -left.y));
	}
	//an unturned seat faces +x and its body's right hand is -y, so +y is the ride's left
	Vec right = ZRotate(1.5707963268f, {1, 0, 0});
	assert(Near(right.x, 0) && Near(right.y, -1));
	assert(Near(Bearing(0, {0, 1, 0}), 90) && Near(Bearing(0, {0, -1, 0}), -90) && Near(Bearing(0, {1, 0, 0}), 0));
	assert(Near(Elevation({1, 0, 1}), 45) && Near(Elevation({1, 0, -1}), -45));
	assert(Side(36) == 1 && Side(-36) == -1 && Side(0) == 0 && Side(kCentreBand) == 0);
}

static Vec Dir(float bearing, float elevation = 0)
{
	float b = bearing * kRadians, e = elevation * kRadians;
	return {std::cos(e) * std::cos(b), std::cos(e) * std::sin(b), std::sin(e)};
}

static void Arcs()
{
	//a left seat covers what its body can twist to: a little inboard of ahead round to its reach on its left
	for (float bearing : {0.0f, 45.0f, 90.0f, kAimReach - 1, -kInboardReach + 1})
		assert(InArc(36, 0, Dir(bearing)) == Arc::Inside);
	for (float bearing : {-kInboardReach - 1, -90.0f, kAimReach + 1, 135.0f, 180.0f, -165.0f})
		assert(InArc(36, 0, Dir(bearing)) == Arc::Inboard);
	//the right seat is its mirror
	for (float bearing : {0.0f, -45.0f, -90.0f, -kAimReach + 1, kInboardReach - 1})
		assert(InArc(-36, 0, Dir(bearing)) == Arc::Inside);
	for (float bearing : {kInboardReach + 1, 90.0f, -kAimReach - 1, -135.0f, 180.0f})
		assert(InArc(-36, 0, Dir(bearing)) == Arc::Inboard);
	//a central seat sees ahead only, nothing aft
	for (float bearing : {0.0f, 45.0f, -45.0f})
		assert(InArc(0, 0, Dir(bearing)) == Arc::Inside);
	for (float bearing : {60.0f, 90.0f, -90.0f, 120.0f, 180.0f, 140.0f, -140.0f})
		assert(InArc(0, 0, Dir(bearing)) == Arc::Inboard);
	//a seat facing aft measures from its own facing, its own side of the ride is its body's left
	assert(ViewSide(-36, 180) == 1 && ViewSide(36, 180) == -1 && ViewSide(36, 0) == 1 && ViewSide(0, 0) == 0);
	assert(InArc(-36, 180, Dir(180)) == Arc::Inside && InArc(-36, 180, Dir(-90)) == Arc::Inside);
	assert(InArc(-36, 180, Dir(90)) == Arc::Inboard && InArc(-36, 180, Dir(0)) == Arc::Inboard);
	assert(Near(Outboard(-36, 180, Dir(-90)), 90, 1e-3f) && Near(Outboard(36, 0, Dir(90)), 90, 1e-3f));
	//never steeply up or down out of the cab
	assert(InArc(36, 0, Dir(90, 65)) == Arc::High && InArc(36, 0, Dir(90, -40)) == Arc::Low);
	assert(InArc(36, 0, Dir(90, 55)) == Arc::Inside && InArc(36, 0, Dir(90, -30)) == Arc::Inside);
	assert(InArc(36, 0, {0, 0, 1}) == Arc::High && InArc(36, 0, {0, 0, -1}) == Arc::Low);
	assert(InArc(36, 0, {NAN, 0, 0}) == Arc::Inboard);
	//a seat turned to face its own side keeps its own side: the arc turns with the seat's yaw, not with a table
	assert(InArc(36, -90, Dir(90)) == Arc::Inside && InArc(36, -90, Dir(-90)) == Arc::Inboard);
}

static void FriendlyFire()
{
	//DrvJeepArmy: driver seat (-50.2, 36.0, 35.0), passenger 1 beside it, 2 and 3 on the rear bench
	const Vec driver{-50.248f, 35.962f, 34.957f};
	const Vec p1{-50.248f, 35.962f - 71.92f, 34.957f};
	const Vec p2{-109.248f, 35.962f - 15.46f, 34.957f};
	const Vec p3{-109.248f, 35.962f - 56.46f, 34.957f};
	auto shoulder = [](const Vec& seat) {
		return Vec{seat.x, seat.y, seat.z + kShoulderHeight};
	};
	//rear right firing ahead and to the right meets the front passenger
	Vec others3[] = {driver, p1, p2};
	Vec aheadRight{1000, -300, 100};
	assert(Crossed(shoulder(p3), aheadRight, others3, 3) == 1);
	//straight out to the right is clear of everyone
	assert(Crossed(shoulder(p3), Vec{-109, -1500, 100}, others3, 3) == -1);
	//rear left firing ahead on the left meets the driver
	Vec others2[] = {driver, p1, p3};
	assert(Crossed(shoulder(p2), Vec{1500, 120, 100}, others2, 3) == 0);
	assert(Crossed(shoulder(p2), Vec{-109, 1500, 100}, others2, 3) == -1);
	//the front passenger firing behind on its own side meets the rear right seat
	Vec others1[] = {driver, p2, p3};
	assert(Crossed(shoulder(p1), Vec{-1500, -60, 100}, others1, 3) == 2);
	assert(Crossed(shoulder(p1), Vec{1000, -800, 100}, others1, 3) == -1);
	//a line passing well over a seated head is clear, one at chest height is not
	Vec only[] = {Vec{0, 0, 0}};
	assert(Crossed({-100, 0, 200}, {100, 0, 200}, only, 1) == -1);
	assert(Crossed({-100, 0, 60}, {100, 0, 60}, only, 1) == 0);
	assert(Crossed({-100, 30, 60}, {100, 30, 60}, only, 1) == -1);
	//segment gaps
	assert(Near(SegmentGap({0, 0, 0}, {10, 0, 0}, {5, 5, -1}, {5, 5, 1}), 5));
	assert(Near(SegmentGap({0, 0, 0}, {10, 0, 0}, {20, 0, 0}, {30, 0, 0}), 10));
	assert(Near(SegmentGap({0, 0, 0}, {0, 0, 0}, {3, 4, 0}, {3, 4, 0}), 5));
	assert(Near(SegmentGap({0, 0, 0}, {10, 0, 0}, {0, 3, 0}, {10, 3, 0}), 3));
	//what the sight ray struck decides the refusal
	assert(Sight(Struck::Nothing) == Refusal::None && Sight(Struck::Target) == Refusal::None);
	assert(Sight(Struck::Hostile) == Refusal::None && Sight(Struck::HostileRide) == Refusal::None);
	assert(Sight(Struck::Crew) == Refusal::CrewInLine);
	assert(Sight(Struck::Friendly) == Refusal::AllyInLine && Sight(Struck::FriendlyRide) == Refusal::AllyInLine);
	assert(Sight(Struck::Solid) == Refusal::NoSight);
	assert(!strcmp(Name(Refusal::CrewInLine), "crewmate in line") && !strcmp(Name(Refusal::AllyInLine), "ally in line"));
	assert(!strcmp(Name(Refusal::OutOfArc), "out of arc") && !strcmp(Name(Refusal::NoGun), "no usable gun"));
	assert(!strcmp(Name(Refusal::NoSight), "no sight") && !strcmp(Name(Refusal::OutOfRange), "out of range"));
}

static void Targets()
{
	//an attacker of the ride before a bystander however near, then the nearer
	assert(Before({1, true, 3000}, {2, false, 200}) && !Before({2, false, 200}, {1, true, 3000}));
	assert(Before({1, false, 200}, {2, false, 300}) && Before({1, true, 200}, {2, true, 300}));
	assert(!Before({1, true, 300}, {2, true, 300}));
	//a held bystander gives way to an attacker, a held attacker to nobody
	assert(GivesWay(false, true) && !GivesWay(true, true) && !GivesWay(true, false) && !GivesWay(false, false));
	//a gun reaches its ai range, its projectile's range, never past the cap, unauthored values are ignored
	assert(Near(Reach(2000, 10000), 2000) && Near(Reach(0, 3000), 3000) && Near(Reach(0, 0), kMaxReach));
	assert(Near(Reach(90000, 0), kMaxReach) && Near(Reach(NAN, -1), kMaxReach));
}

static void Rhythms()
{
	//single shots wait out the gun's own ai delay, else the fallback, never less than the floor
	Gun rifle{false, 0, 0.5f, 0.9f};
	Rhythm r;
	assert(Near(Fired(rifle, r, 0), 0.5f) && Near(Fired(rifle, r, 1), 0.9f) && Near(Fired(rifle, r, 0.5f), 0.7f));
	Gun bare{false, 0, 0, 0};
	assert(Near(Fired(bare, r, 0), kSingleMin) && Near(Fired(bare, r, 1), kSingleMax));
	Gun twitchy{false, 0, 0.05f, 0.1f};
	assert(Near(Fired(twitchy, r, 0), kSingleFloor));
	Gun backwards{false, 0, 0.9f, 0.5f};
	assert(Near(Fired(backwards, r, 0), kSingleMin));
	//an automatic gun fires bursts at its cadence, then pauses
	Gun smg{true, 10, 0, 0};
	for (float roll : {0.0f, 0.3f, 0.7f, 1.0f}) {
		Rhythm burst;
		Open(smg, burst, roll);
		uint32_t rounds = burst.burstLeft;
		assert(rounds >= kBurstMin && rounds <= kBurstMax);
		float pause = 0;
		for (uint32_t i = 0; i < rounds; i++) {
			Open(smg, burst, roll);
			float wait = Fired(smg, burst, 0.5f);
			if (i + 1 < rounds) assert(Near(wait, 0.1f));
			else pause = wait;
		}
		assert(burst.burstLeft == 0 && pause >= kBurstPauseMin && pause <= kBurstPauseMax);
	}
	Rhythm low, high;
	Open(smg, low, 0);
	Open(smg, high, 1);
	assert(low.burstLeft == kBurstMin && high.burstLeft == kBurstMax);
	//a gun with no cadence fires at the fastest allowed
	Gun unknown{true, 0, 0, 0};
	Rhythm u;
	Open(unknown, u, 1);
	assert(Near(Fired(unknown, u, 0), kFastestRound));
	//an open burst is not reopened before it runs out, a semi-auto gun never opens one
	Rhythm held;
	held.burstLeft = 2;
	Open(smg, held, 1);
	assert(held.burstLeft == 2);
	Rhythm single;
	Open(rifle, single, 1);
	assert(single.burstLeft == 0);
	assert(AimDelay(0) == kAimMin && AimDelay(1) == kAimMax && AimDelay(NAN) == Lerp(kAimMin, kAimMax, 0.5f));
}

static void Arming()
{
	//out while there is something to shoot and for the quiet time after, never without a gun
	assert(WantsArms(true, true, 100) && WantsArms(true, false, kQuietSeconds - 0.1f));
	assert(!WantsArms(true, false, kQuietSeconds) && !WantsArms(false, true, 0));
	assert(Read(true, true) == Arms::Ready && Read(true, false) == Arms::Drawing);
	assert(Read(false, true) == Arms::Stowing && Read(false, false) == Arms::Away);
	//only a settled gun holds the body out of the fight and plays the seat clip, only a ready one fires
	assert(Settled(Arms::Away) && Settled(Arms::Ready) && !Settled(Arms::Drawing) && !Settled(Arms::Stowing));
	assert(MayFire(Arms::Ready) && !MayFire(Arms::Drawing) && !MayFire(Arms::Away) && !MayFire(Arms::Stowing));
	assert(!GivesUp(Arms::Drawing, kArmsTimeout - 0.01f) && GivesUp(Arms::Drawing, kArmsTimeout));
	assert(GivesUp(Arms::Stowing, kArmsTimeout) && !GivesUp(Arms::Ready, 100) && !GivesUp(Arms::Away, 100));
	//a drawn gun with a target gone goes away after the quiet time, step by step as the runtime reads it
	float quiet = 0;
	bool out = true;
	int frames = 0;
	while (WantsArms(true, false, quiet) && frames < 10000) {
		quiet += 1.0f / 60;
		frames++;
	}
	assert(frames >= (int)(kQuietSeconds * 60) - 1 && frames <= (int)(kQuietSeconds * 60) + 1);
	assert(Read(false, out) == Arms::Stowing);
}

static void Corpses()
{
	//dying waits for the ragdoll, a limp body that can be held is held, the rest are left beside the ride
	assert(CorpseStep(false, false, true, 0.1f) == Corpse::Wait);
	assert(CorpseStep(false, true, true, 0.1f) == Corpse::Hold);
	assert(CorpseStep(false, true, false, 0.1f) == Corpse::Leave);
	assert(CorpseStep(false, false, false, kLimpWait) == Corpse::Leave);
	assert(CorpseStep(true, false, false, 100) == Corpse::Hold);
	//the chest slumps forward and down along the seat, whatever way the ride is turned
	Vec s = Slump({1, 0, 0}, {0, 0, 1});
	assert(Near(s.x, kSlumpForward) && Near(s.y, 0) && Near(s.z, -kSlumpDrop));
	Vec tilted = Slump({0, -1, 0}, {0, 0.6f, 0.8f});
	assert(Near(tilted.y, -kSlumpForward - 0.6f * kSlumpDrop) && Near(tilted.z, -0.8f * kSlumpDrop));
	assert(kHoldAcceleration > 0 && kSlumpDrop > 0 && kLimpWait > 0);
}

static void Windows()
{
	//nothing of the ride on the line: clear, an open cab is the same rule with no pane in the way
	Shell open;
	assert(Through(open, 900, true) == Window::Clear && Through(open, 900, false) == Window::Clear);
	//body, a seat back or a pillar before the target refuses whatever glass stands nearer
	Shell door;
	door.solid = 30;
	door.pane = 20;
	assert(Through(door, 900, true) == Window::Body);
	//the ride's own mesh beyond the target is no matter
	Shell past;
	past.solid = 950;
	assert(Through(past, 900, true) == Window::Clear);
	//its own pane within reach is smashed by the first round, only where glass can break
	Shell own;
	own.pane = 28;
	own.paneBit = 2;
	assert(Through(own, 900, true) == Window::Smash && Through(own, 900, false) == Window::FixedGlass);
	//a pane across the cab is not its own, nor is a line that crosses its own pane and then another
	Shell across = own;
	across.pane = kOwnPaneReach + 1;
	assert(Through(across, 900, true) == Window::FarPane);
	Shell both = own;
	both.otherPane = 140;
	assert(Through(both, 900, true) == Window::FarPane && Through(both, 100, true) == Window::Smash);
	//no range is no line
	assert(Through(open, 0, true) == Window::Body && Through(open, NAN, true) == Window::Body);
	assert(Blocked(Window::Clear) == Refusal::None && Blocked(Window::Smash) == Refusal::None);
	assert(Blocked(Window::Body) == Refusal::RideInLine && Blocked(Window::FarPane) == Refusal::FarPane);
	assert(Blocked(Window::FixedGlass) == Refusal::FixedGlass);
	assert(!strcmp(Name(Refusal::RideInLine), "its own ride in the way"));
	//a survey is reused only while the line barely turns and the eye barely moves
	Vec eye{0, 30, 90}, dir{0, 1, 0};
	assert(Reuse(eye, dir, eye, dir));
	Vec turned = Dir(90 - kSurveyTurn * 2);
	assert(!Reuse(eye, turned, eye, dir) && Reuse(eye, Dir(90 - kSurveyTurn * 0.5f), eye, dir));
	assert(!Reuse({0, 30 + kSurveyShift * 2, 90}, dir, eye, dir));
	//the neck in the seat pivot's frame lands where MakeZRotation(90 + yaw) carries it, a body facing +y faces Facing(yaw)
	for (float yaw : {0.0f, 35.0f, -90.0f, 180.0f}) {
		Vec ahead = SeatToRide({0, 0, 0}, yaw, {0, 10, 0}, 1);
		Vec f = Facing(yaw);
		assert(Near(ahead.x, f.x * 10, 1e-3f) && Near(ahead.y, f.y * 10, 1e-3f));
		Vec carried = SeatToRide({0, 0, 0}, yaw, {3, 5, 0}, 1);
		Vec rotated = ZRotate(1.5707963268f + yaw * kRadians, {3, 5, 0});
		assert(Near(carried.x, rotated.x, 1e-3f) && Near(carried.y, rotated.y, 1e-3f));
	}
	Vec neck = SeatToRide({-50, 36, 35}, 0, {0, 4, 60}, 2);
	assert(Near(neck.x, -48) && Near(neck.y, 36) && Near(neck.z, 65));
	//a round leaves on the seen line at the point nearest the muzzle, never behind the eye nor far along it
	assert(Near(Along({0, 0, 0}, {1, 0, 0}, {30, 12, 0}, 1000), 30));
	assert(Near(Along({0, 0, 0}, {1, 0, 0}, {-30, 0, 0}, 1000), 0));
	assert(Near(Along({0, 0, 0}, {1, 0, 0}, {900, 0, 0}, 1000), kMuzzleLeash));
	assert(Near(Along({0, 0, 0}, {1, 0, 0}, {90, 0, 0}, 100), 50));
	assert(Near(Along({0, 0, 0}, {1, 0, 0}, {NAN, 0, 0}, 100), 0));
}

int main()
{
	Frame();
	Arcs();
	FriendlyFire();
	Targets();
	Rhythms();
	Arming();
	Corpses();
	Windows();
	puts("seat fire rules: seat frame, arcs, crew volumes, sight refusals, target order, reach, rhythm, arms, corpses, windows passed");
	return 0;
}

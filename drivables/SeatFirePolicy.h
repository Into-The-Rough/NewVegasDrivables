#pragma once
#include <cmath>
#include <cstdint>

//a passenger fires its own gun from its seat: what the seat can see, what of its own ride a round may pass, whom no round
//may pass, which hostile it takes, how often it fires, when its gun comes out and goes away and how a body killed in its
//seat is held. the rules are pure over the ride's frame as the caller reads it: x forward, y to the left, z up
namespace Drivables::SeatFirePolicy {
	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	constexpr float kRadians = 0.01745329252f;

	//degrees past straight ahead a side seat may turn inboard across the cab, and round toward its own side its body
	//can twist to aim
	constexpr float kInboardReach = 20.0f, kAimReach = 100.0f;
	//units either side of the centreline a seat counts as central
	constexpr float kCentreBand = 8.0f;
	//degrees either side of its facing a seat with no side covers
	constexpr float kCentreHalfArc = 50.0f;
	//a side seat turned further than this off the ride's axis (its cosine) faces its own side and covers it as a central
	//seat covers ahead
	constexpr float kSideFacing = 0.5f;
	//degrees above and below the seat's horizon a round may leave at
	constexpr float kMaxElevation = 60.0f, kMaxDepression = 35.0f;
	//an occupant's volume, a capsule standing on its seat point, units
	constexpr float kOccupantBase = 15.0f, kOccupantTop = 105.0f, kOccupantRadius = 22.0f;
	//units above its seat point a round leaves from when the gun has no projectile node
	constexpr float kShoulderHeight = 85.0f;
	//units a projectile node may stray from that shoulder before it is not trusted as the muzzle
	constexpr float kMuzzleLeash = 120.0f;
	//units above an actor's feet a round is aimed at, scaled with the actor, and above a ride's origin
	constexpr float kChestHeight = 72.0f, kRideAimHeight = 60.0f;
	//units an engagement reaches whatever the gun, and the share past its reach a held target is kept to
	constexpr float kMaxReach = 6000.0f, kHoldSlack = 1.15f;
	//units past a travelling round's spawn a target must stand
	constexpr float kTravellingClearance = 150.0f;
	//s between one seat's looks for a target and the stagger between seats, looks every frame across every ride
	constexpr float kLookInterval = 0.6f, kLookStagger = 0.2f;
	constexpr uint32_t kLooksPerFrame = 2;
	//the nearest candidates a look asks the engine about and the sight rays it may cast
	constexpr uint32_t kCandidates = 4, kSightRays = 2;
	//refused sights in a row before a target is dropped
	constexpr uint32_t kSightMisses = 3;
	//s from taking a target to the first aimed round
	constexpr float kAimMin = 0.35f, kAimMax = 0.75f;
	//an automatic gun's burst in rounds, the pause between bursts in s, its fastest cadence in s between rounds
	constexpr uint32_t kBurstMin = 3, kBurstMax = 6;
	constexpr float kBurstPauseMin = 0.6f, kBurstPauseMax = 1.3f;
	constexpr float kFastestRound = 0.06f;
	//s between single shots when the gun authors no ai delay, and the least any single shot waits
	constexpr float kSingleMin = 0.8f, kSingleMax = 1.4f, kSingleFloor = 0.25f;
	//s with nothing to shoot before the gun goes away
	constexpr float kQuietSeconds = 8.0f;
	//s a draw or a holster may take before it is given up
	constexpr float kArmsTimeout = 3.0f;
	//s between two logs of one seat's same refusal, s before a seat with no usable gun is asked again
	constexpr float kRefusalLogGap = 3.0f, kNoGunRetry = 5.0f;
	//s a refused shot waits before the seat tries the line again, a ray every frame is never cast
	constexpr float kHoldRetry = 0.25f;
	//a body killed in its seat: its chest let down forward into a slump, units, and s it may take to go limp
	constexpr float kSlumpForward = 8.0f, kSlumpDrop = 14.0f;
	constexpr float kLimpWait = 2.0f;
	//havok units/s2 each spring may pull a held bone with, a jeep's hardest swerve is a small share of it
	constexpr float kHoldAcceleration = 2500.0f;
	//units from a seat's eye its own pane may stand, the pane its first round smashes
	constexpr float kOwnPaneReach = 60.0f;
	//a survey of the ride's own mesh is reused while the line turns less than these degrees and the eye moves less than
	//these units, with the ride's glass and doors as they were
	constexpr float kSurveyTurn = 1.5f, kSurveyShift = 4.0f;
	//triangle picks of a ride's own mesh across every seat in one frame
	constexpr uint32_t kSurveysPerFrame = 2;

	inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline Vec Sub(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Vec Add(const Vec& a, const Vec& b, float scale = 1.0f) { return {a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale}; }

	inline float Length(const Vec& a) { return std::sqrt(Dot(a, a)); }

	//the way a seated body faces: its seat turns it by MakeZRotation(90 + yaw), which carries the body's +y onto this
	inline Vec Facing(float yawDegrees) { return {std::cos(yawDegrees * kRadians), -std::sin(yawDegrees * kRadians), 0}; }

	inline Vec LeftOf(const Vec& facing) { return {-facing.y, facing.x, 0}; }

	//+1 a seat left of the centreline, -1 right of it, 0 central
	inline int Side(float lateral)
	{
		if (lateral > kCentreBand) return 1;
		return lateral < -kCentreBand ? -1 : 0;
	}

	//degrees from the seat's facing, positive to its left
	inline float Bearing(float yawDegrees, const Vec& dir)
	{
		Vec f = Facing(yawDegrees);
		return std::atan2(Dot(dir, LeftOf(f)), Dot(dir, f)) / kRadians;
	}

	inline float Elevation(const Vec& dir) { return std::atan2(dir.z, std::sqrt(dir.x * dir.x + dir.y * dir.y)) / kRadians; }

	enum class Arc : uint8_t {
		Inside,
		Inboard, //across the cab, the seat's own side does not face it
		High,
		Low
	};

	//+1 when the seat's own side of the ride lies to its body's left, -1 to its right, 0 when it has no side in view:
	//a central seat, or a side seat turned to face its own side
	inline int ViewSide(float lateral, float yawDegrees)
	{
		int side = Side(lateral);
		float across = side * std::cos(yawDegrees * kRadians);
		if (!side || !(std::fabs(across) >= kSideFacing)) return 0;
		return across > 0 ? 1 : -1;
	}

	//degrees from the seat's facing, positive toward its own side, or to its left with no side in view
	inline float Outboard(float lateral, float yawDegrees, const Vec& dir)
	{
		int view = ViewSide(lateral, yawDegrees);
		return Bearing(yawDegrees, dir) * (view ? view : 1);
	}

	//what the seat's body can twist to aim at: a side seat from a little inboard of its facing round to its reach on
	//its own side, a seat with no side either side of its facing
	inline Arc InArc(float lateral, float yawDegrees, const Vec& dir)
	{
		float flat = std::sqrt(dir.x * dir.x + dir.y * dir.y);
		if (!std::isfinite(flat) || !std::isfinite(dir.z)) return Arc::Inboard;
		float elevation = std::atan2(dir.z, flat) / kRadians;
		if (elevation > kMaxElevation) return Arc::High;
		if (elevation < -kMaxDepression) return Arc::Low;
		float out = Outboard(lateral, yawDegrees, dir);
		if (!ViewSide(lateral, yawDegrees)) return std::fabs(out) <= kCentreHalfArc ? Arc::Inside : Arc::Inboard;
		return out >= -kInboardReach && out <= kAimReach ? Arc::Inside : Arc::Inboard;
	}

	//a point in the seat pivot's frame carried into the ride's, the seat turns its body by MakeZRotation(90 + yaw)
	inline Vec SeatToRide(const Vec& seat, float yawDegrees, const Vec& p, float rideScale)
	{
		float a = (90.0f + yawDegrees) * kRadians, c = std::cos(a), s = std::sin(a);
		float k = std::isfinite(rideScale) && rideScale > 0.001f ? 1.0f / rideScale : 1.0f;
		return {seat.x + (c * p.x + s * p.y) * k, seat.y + (-s * p.x + c * p.y) * k, seat.z + p.z * k};
	}

	//the least distance between two segments
	inline float SegmentGap(const Vec& p0, const Vec& p1, const Vec& q0, const Vec& q1)
	{
		Vec d1 = Sub(p1, p0), d2 = Sub(q1, q0), r = Sub(p0, q0);
		float a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
		float s = 0, t = 0;
		if (a <= 1e-6f && e <= 1e-6f) return Length(r);
		if (a <= 1e-6f) t = std::fmin(1.0f, std::fmax(0.0f, f / e));
		else {
			float c = Dot(d1, r);
			if (e <= 1e-6f) s = std::fmin(1.0f, std::fmax(0.0f, -c / a));
			else {
				float b = Dot(d1, d2), denom = a * e - b * b;
				s = denom > 1e-6f ? std::fmin(1.0f, std::fmax(0.0f, (b * f - c * e) / denom)) : 0;
				t = (b * s + f) / e;
				if (t < 0) {
					t = 0;
					s = std::fmin(1.0f, std::fmax(0.0f, -c / a));
				} else if (t > 1) {
					t = 1;
					s = std::fmin(1.0f, std::fmax(0.0f, (b - c) / a));
				}
			}
		}
		return Length(Sub(Add(p0, d1, s), Add(q0, d2, t)));
	}

	//the first occupied seat, driver's included, whose occupant a round from muzzle to aim would pass through, -1 for
	//none. seats are seat points in the ride's frame
	inline int Crossed(const Vec& muzzle, const Vec& aim, const Vec* seats, uint32_t count)
	{
		for (uint32_t i = 0; i < count; i++) {
			Vec base = {seats[i].x, seats[i].y, seats[i].z + kOccupantBase};
			Vec top = {seats[i].x, seats[i].y, seats[i].z + kOccupantTop};
			if (SegmentGap(muzzle, aim, base, top) < kOccupantRadius) return (int)i;
		}
		return -1;
	}

	enum class Refusal : uint8_t {
		None,
		OutOfArc,
		AllyInLine,
		CrewInLine,
		NoSight,
		OutOfRange,
		NoGun,
		TooClose,
		RideInLine,
		FarPane,
		FixedGlass
	};

	inline const char* Name(Refusal refusal)
	{
		switch (refusal) {
			case Refusal::OutOfArc: return "out of arc";
			case Refusal::AllyInLine: return "ally in line";
			case Refusal::CrewInLine: return "crewmate in line";
			case Refusal::NoSight: return "no sight";
			case Refusal::OutOfRange: return "out of range";
			case Refusal::NoGun: return "no usable gun";
			case Refusal::TooClose: return "too close for a travelling round";
			case Refusal::RideInLine: return "its own ride in the way";
			case Refusal::FarPane: return "a pane out of its reach in the way";
			case Refusal::FixedGlass: return "glass that cannot break in the way";
			default: return "clear";
		}
	}

	//what a sight ray from the muzzle struck first, short of its aim point
	enum class Struck : uint8_t {
		Nothing,
		Target, //the target or the ride it sits in
		Crew, //the shooter's own ride's driver or a crewmate
		Hostile, //another actor the shooter would fight
		Friendly, //an actor the shooter would not fight
		HostileRide,
		FriendlyRide, //a ride with a rider the shooter would not fight
		Solid //the world, an empty ride or anything that is not an actor
	};

	inline Refusal Sight(Struck struck)
	{
		switch (struck) {
			case Struck::Crew: return Refusal::CrewInLine;
			case Struck::Friendly:
			case Struck::FriendlyRide: return Refusal::AllyInLine;
			case Struck::Solid: return Refusal::NoSight;
			default: return Refusal::None;
		}
	}

	//what the line from a seat's eye meets of its own shown ride, units along it
	struct Shell {
		float solid = INFINITY; //the nearest part that is not glass
		float pane = INFINITY; //the nearest whole pane
		float otherPane = INFINITY; //the nearest whole pane that is not the first one
		uint8_t paneBit = 0;
	};

	enum class Window : uint8_t {
		Clear,
		Smash, //its own pane stands in the way, the first round breaks it
		Body,
		FarPane,
		FixedGlass
	};

	//a round leaves only where nothing of its ride stands before the target but the seat's own pane, an open cab falls
	//out of the same rule
	inline Window Through(const Shell& shell, float range, bool glassBreaks)
	{
		if (!(range > 0) || shell.solid < range) return Window::Body;
		if (!(shell.pane < range)) return Window::Clear;
		if (!glassBreaks) return Window::FixedGlass;
		if (shell.pane > kOwnPaneReach || shell.otherPane < range) return Window::FarPane;
		return Window::Smash;
	}

	inline Refusal Blocked(Window window)
	{
		switch (window) {
			case Window::Body: return Refusal::RideInLine;
			case Window::FarPane: return Refusal::FarPane;
			case Window::FixedGlass: return Refusal::FixedGlass;
			default: return Refusal::None;
		}
	}

	inline const char* Name(Window window)
	{
		switch (window) {
			case Window::Clear: return "clear";
			case Window::Smash: return "its own pane";
			case Window::FarPane: return "a far pane";
			case Window::FixedGlass: return "fixed glass";
			default: return "its own ride";
		}
	}

	//directions of unit length
	inline bool Reuse(const Vec& eye, const Vec& dir, const Vec& surveyedEye, const Vec& surveyedDir)
	{
		return Dot(dir, surveyedDir) >= std::cos(kSurveyTurn * kRadians) && Length(Sub(eye, surveyedEye)) < kSurveyShift;
	}

	//how far along the line the seat sees through a round starts, the point on it nearest the gun's muzzle
	inline float Along(const Vec& eye, const Vec& dir, const Vec& muzzle, float range)
	{
		float t = Dot(Sub(muzzle, eye), dir);
		float limit = std::fmin(kMuzzleLeash, range * 0.5f);
		return std::isfinite(t) && limit > 0 ? std::fmin(limit, std::fmax(0.0f, t)) : 0.0f;
	}

	//units a gun engages to: its ai max range when it authors one, its projectile's range, never past the cap
	inline float Reach(float aiMaxRange, float projectileRange)
	{
		float reach = kMaxReach;
		if (std::isfinite(aiMaxRange) && aiMaxRange > 0) reach = std::fmin(reach, aiMaxRange);
		if (std::isfinite(projectileRange) && projectileRange > 0) reach = std::fmin(reach, projectileRange);
		return reach;
	}

	struct Candidate {
		uint32_t id = 0;
		bool attacker = false; //it fights the ride, its driver or its crew, or the ride hunts it
		float range = 0;
	};

	//an attacker of the ride before a bystander hostile, then the nearer
	inline bool Before(const Candidate& a, const Candidate& b)
	{
		if (a.attacker != b.attacker) return a.attacker;
		return a.range < b.range;
	}

	//a held target gives way only when it is a bystander and the challenger attacks the ride
	inline bool GivesWay(bool heldAttacker, bool challengerAttacker) { return !heldAttacker && challengerAttacker; }

	inline float Lerp(float lo, float hi, float roll)
	{
		float t = std::isfinite(roll) ? std::fmin(1.0f, std::fmax(0.0f, roll)) : 0.5f;
		return lo + (hi - lo) * t;
	}

	struct Gun {
		bool automatic = false;
		float fireRate = 0; //rounds a second, an automatic gun's cadence
		float singleMin = 0, singleMax = 0; //the gun's semi-auto ai delays, s
	};

	struct Rhythm {
		uint32_t burstLeft = 0;
	};

	inline float AimDelay(float roll) { return Lerp(kAimMin, kAimMax, roll); }

	//an automatic gun opens a burst before its first round
	inline void Open(const Gun& gun, Rhythm& rhythm, float roll)
	{
		if (!gun.automatic || rhythm.burstLeft) return;
		rhythm.burstLeft = kBurstMin + (uint32_t)Lerp(0, (float)(kBurstMax - kBurstMin) + 0.999f, roll);
		if (rhythm.burstLeft > kBurstMax) rhythm.burstLeft = kBurstMax;
	}

	//s to the next round once one is fired, a burst's last round waits out the pause
	inline float Fired(const Gun& gun, Rhythm& rhythm, float roll)
	{
		if (!gun.automatic) {
			bool authored = std::isfinite(gun.singleMin) && std::isfinite(gun.singleMax) && gun.singleMin > 0
				&& gun.singleMax >= gun.singleMin;
			float lo = authored ? gun.singleMin : kSingleMin, hi = authored ? gun.singleMax : kSingleMax;
			return std::fmax(kSingleFloor, Lerp(lo, hi, roll));
		}
		if (rhythm.burstLeft) --rhythm.burstLeft;
		if (rhythm.burstLeft) {
			float cadence = std::isfinite(gun.fireRate) && gun.fireRate > 0 ? 1.0f / gun.fireRate : kFastestRound;
			return std::fmax(kFastestRound, cadence);
		}
		return Lerp(kBurstPauseMin, kBurstPauseMax, roll);
	}

	enum class Arms : uint8_t {
		Away,
		Drawing,
		Ready,
		Stowing
	};

	//the gun is wanted out while there is something to shoot and for a quiet time after
	inline bool WantsArms(bool usable, bool target, float quietSeconds) { return usable && (target || quietSeconds < kQuietSeconds); }

	inline Arms Read(bool wanted, bool out)
	{
		if (wanted) return out ? Arms::Ready : Arms::Drawing;
		return out ? Arms::Stowing : Arms::Away;
	}

	//a settled gun lets the seat clip play and the body be held out of the engine's fight, only a ready one fires
	inline bool Settled(Arms arms) { return arms == Arms::Away || arms == Arms::Ready; }

	inline bool MayFire(Arms arms) { return arms == Arms::Ready; }

	//a draw or holster that runs past its time is given up, the gun stays as it is
	inline bool GivesUp(Arms arms, float seconds) { return !Settled(arms) && seconds >= kArmsTimeout; }

	inline const char* Name(Arms arms)
	{
		switch (arms) {
			case Arms::Drawing: return "drawing";
			case Arms::Ready: return "ready";
			case Arms::Stowing: return "stowing";
			default: return "away";
		}
	}

	enum class Corpse : uint8_t {
		Wait, //dying, its ragdoll not yet loose
		Hold, //held in its seat
		Leave //left beside the ride
	};

	//a body killed in its seat is held once its ragdoll goes limp and the hold takes, else it is left beside the ride
	inline Corpse CorpseStep(bool held, bool limp, bool holdable, float seconds)
	{
		if (held) return Corpse::Hold;
		if (limp && holdable) return Corpse::Hold;
		return seconds >= kLimpWait || (limp && !holdable) ? Corpse::Leave : Corpse::Wait;
	}

	//how far a held chest is let down from where it died, along the seat's facing and its up, the pelvis and shins are
	//held where they died
	inline Vec Slump(const Vec& facing, const Vec& up)
	{
		return {facing.x * kSlumpForward - up.x * kSlumpDrop, facing.y * kSlumpForward - up.y * kSlumpDrop,
			facing.z * kSlumpForward - up.z * kSlumpDrop};
	}
}

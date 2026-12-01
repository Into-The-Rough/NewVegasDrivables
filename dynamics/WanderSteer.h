#pragma once

#include "ReinLaw.h"
#include <cmath>
#include <cstdint>

//road wandering and point seeking steering for driverless ai vehicles, engine free
//like AiSteering so it runs under the offline harness. the caller does the raycasts
//and feeds the results in as probes, the module never touches the engine. game units
//for distance, m/s for speed, fnv heading convention forward=(sin h, cos h)
namespace WanderSteer
{
	//obstacleFrac is the clear fraction of a forward feeler, 1 = unobstructed,
	//ground probes use groundZ and roadLike instead and ignore obstacleFrac
	constexpr float kMaxClimbRise = 150.0f;	//ground rise over the far probe distance that reads as a wall
	constexpr float kMaxStepRise = 50.0f;	//rise at the near probes that reads as an undrivable ledge
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kDefaultBrakeDecel = 5.0f;	//m/s2 planned when the caller names none
	constexpr float kHurriedStandoff = 40.0f, kHurriedReactionTime = .3f;
	constexpr float kReactionTime = 0.6f;		//seconds of travel the feeler sees beyond the braking distance
	constexpr float kObstacleStandoff = 100.0f;	//units short of an obstacle the planned stop ends
	constexpr float kFeelerRangeMin = 200.0f;
	constexpr float kFeelerRangeMax = 4500.0f;
	constexpr float kObstacleCreep = 1.5f;		//m/s a rider may still close on an obstacle outside the standoff
	constexpr float kObstacleBrakeGain = 0.8f;	//brake per m/s over the stoppable speed
	constexpr float kBackOffDistance = 220.0f;	//units a stuck rider reverses before driving on
	constexpr float kBackOffMax = 2.5f;		//seconds of reversing when the ride barely moves back
	constexpr float kEscapeTurn = 1.3f;		//radians off the stuck heading the escape aims for
	constexpr float kEscapeCommit = 2.5f;	//seconds the escape heading holds after backing off
	constexpr float kEscapeProgress = 500.0f;	//units from the first stuck point that count as free
	constexpr int kMaxStrikes = 6;			//escapes that never got clear before the ride gives up
	constexpr float kPersonPatience = 1.5f;	//seconds a ride waits on a person in its way before going round
	constexpr float kNobodyBehind = 1.0e9f;
	//the road fan: one ground probe a tick sweeps these heading offsets for road surface
	constexpr int kRoadFan = 9;
	constexpr float kRoadFanStale = 0.5f;		//seconds a fan sample still counts
	constexpr float kRoadMemory = 30.0f;		//seconds a lost road is still sought
	constexpr float kRoadRejoinRange = 2500.0f;	//units from the last road point it is still sought
	constexpr float kJunctionTurnChance = 0.35f;	//chance a fresh junction takes a branch other than the straightest
	constexpr float kJunctionClear = 600.0f; //units from where a branch was chosen before another junction may roll again
	constexpr float kBranchSame = 0.35f; //radians within which a lone road is the held branch itself
	constexpr float kRoadDestMin = 1500.0f;	//units out a destination ride still follows a road
	constexpr float kRoadDestCone = 0.7f;		//radians a road may run off the destination bearing and still be taken
	//a heading a ride got stuck on stays refused near that spot, targets inside the arc ride its edge
	constexpr float kRefusedHalf = 0.5f;		//radians either side of a refused heading
	constexpr float kRefusedHalfMax = 2.6f;	//widest the arc grows over repeated refusals
	constexpr float kRefusedRadius = 1500.0f;	//units from the refusal the arc holds
	constexpr float kRefusedPass = 400.0f;	//units past the refusal along its heading that clear it

	struct Probe
	{
		bool valid = false;
		float obstacleFrac = 1.0f;
		bool roadLike = false;
		float groundZ = 0;
	};

	//one road fan probe, slot as RoadFanSlot named it, bearing absolute
	struct RoadSample
	{
		bool valid = false;
		int slot = -1;
		float bearing = 0;
		bool roadLike = false;
	};

	struct Inputs
	{
		float x = 0, y = 0, z = 0, heading = 0;
		float speedMS = 0, dt = 0, cruise = 0;
		Probe feelerLeft, feelerCentre, feelerRight;
		Probe groundLeft, groundCentre, groundRight;
		//short-baseline row just past the nose, a kerb-height step only shows here
		Probe nearLeft, nearCentre, nearRight;
		bool destValid = false;
		float destX = 0, destY = 0, arriveRadius = 0;
		//heading error that saturates the steer, wider for a single track that
		//cannot pull away from full lock
		float steerBand = 0.35f;
		ReinLaw::Turn turn;
		//units the forward feelers reached and the deceleration the stop is planned at,
		//zero means FeelerRange of the faster of speed and cruise at kDefaultBrakeDecel
		float feelerRange = 0;
		float brakeDecel = 0;
		//a seat or action lock holds the ride still, standing then is no stall
		bool held = false;
		bool hurried = false;
		//people on foot in the ride's lane: the clear fraction of the feeler range to the nearest
		//ahead of the nose and the units from the tail to the nearest behind it
		float personAheadFrac = 1.0f;
		float personBehind = kNobodyBehind;
		RoadSample roadSample;
		//the ground beneath the ride is road surface
		bool onRoad = false;
		bool roadReturnChecked = false, roadReturnClear = false;
		float roadNormalX = 0, roadNormalY = 0;
		//units a wander with no destination strays from where it began before it turns back, zero roams unbounded
		float homeRange = 0;
	};

	//while reverse is set, throttle carries the reverse drive strength. pace is the m/s
	//the governor holds the ride to, zero while it stops or backs
	struct Command { float throttle = 0, brake = 0, steer = 0; bool reverse = false; float pace = 0; };

	enum Phase { kDriving, kDone, kAborted };

	struct State
	{
		Phase phase = kDriving;
		float wanderHeading = 0;
		bool wanderSeeded = false;
		float stuckTime = 0;
		float reverseTime = 0;
		float strikeCool = 0;
		float lastSteer = 0;
		int strikes = 0;
		float escapeSide = 0;
		float escapeHeading = 0;
		float escapeTime = 0;
		float backX = 0, backY = 0;
		float anchorX = 0, anchorY = 0;
		float personWait = 0;
		float passTime = 0, passHeading = 0, passSide = 0;
		int goRounds = 0;
		struct FanSlot { float bearing = 0; float age = 1.0e9f; bool road = false; };
		FanSlot fan[kRoadFan];
		int fanCursor = 0;
		//the last point the ride stood on road and the road's direction there
		bool roadKnown = false;
		float roadX = 0, roadY = 0, roadHeading = 0, roadAge = 0;
		//a junction's branch is chosen once, where it was chosen, and tracked until the rider has left that spot
		bool junction = false;
		float junctionHeading = 0, junctionX = 0, junctionY = 0;
		int roadBands = 0;
		bool rejoining = false;
		float roadReturnTimer = 0, roadNormalX = 0, roadNormalY = 0, roadWallSide = 0;
		bool roadReturnClear = true;
		//refused arc around the heading the ride last got stuck on, and the edge it is riding
		bool refused = false;
		float refusedX = 0, refusedY = 0, refusedCentre = 0, refusedHalf = 0, refusedSide = 0;
		//where a ranged wander began, and whether it is past its range and heading back
		bool homeSeeded = false, homing = false;
		float homeX = 0, homeY = 0;
		std::uint32_t rng = 0x9E3779B9u;
		const char* abortReason = "";
	};

	inline float WrapPi(float a)
	{
		while (a > 3.14159265f) a -= 6.28318531f;
		while (a < -3.14159265f) a += 6.28318531f;
		return a;
	}

	inline float Clamp(float v, float lo, float hi)
	{
		return v < lo ? lo : v > hi ? hi : v;
	}

	inline bool Finite(float v) { return std::isfinite(v); }

	inline bool FiniteProbe(const Probe& p)
	{
		return !p.valid || (Finite(p.obstacleFrac) && Finite(p.groundZ));
	}

	//the steer that turns the ride through a heading error, a living mount's rein asks for a rate of turn
	inline float Steer(const Inputs& in, float error)
	{
		return ReinLaw::Reined(in.turn) ? ReinLaw::Steer(in.turn, error) : Clamp(error / in.steerBand, -1.0f, 1.0f);
	}

	inline float Noise(std::uint32_t& rng)
	{
		rng = rng * 1664525u + 1013904223u;
		return (float)((rng >> 8) & 0xFFFFu) / 32767.5f - 1.0f;
	}

	inline float RoadFanOffset(int slot)
	{
		static const float kOffsets[kRoadFan] = { -1.2f, -0.8f, -0.45f, -0.2f, 0.0f, 0.2f, 0.45f, 0.8f, 1.2f };
		return slot >= 0 && slot < kRoadFan ? kOffsets[slot] : 0.0f;
	}

	//the slot the caller probes this tick, at RoadFanBearing and RoadFanDistance
	inline int RoadFanSlot(const State& s) { return s.fanCursor; }
	inline float RoadFanBearing(const State& s, float heading)
	{
		return WrapPi(heading + RoadFanOffset(s.fanCursor));
	}
	inline float RoadFanDistance(float speedMS)
	{
		float v = std::fabs(speedMS);
		return Clamp(250.0f + (Finite(v) ? v : 0) * kUnitsPerMetre, 250.0f, 700.0f);
	}

	inline void TakeRoadSample(State& s, const Inputs& in)
	{
		for (State::FanSlot& f : s.fan) f.age += in.dt;
		const RoadSample& r = in.roadSample;
		if (!r.valid || r.slot < 0 || r.slot >= kRoadFan || !Finite(r.bearing)) return;
		s.fan[r.slot] = { r.bearing, 0, r.roadLike };
		s.fanCursor = (r.slot + 1) % kRoadFan;
	}

	//runs of neighbouring fan slots reading road, each run's middle is a road heading.
	//several runs are a junction, its branch picked once (the straightest unless the
	//dice turn, or the one nearest a destination) and kept until the rider has left the
	//junction, a fan slot flickering in and out never rolls the branch again
	inline bool PickRoad(State& s, const Inputs& in, float destBearing, float* out)
	{
		if (s.junction && std::hypot(in.x - s.junctionX, in.y - s.junctionY) > kJunctionClear) s.junction = false;
		float centres[kRoadFan];
		int bands = 0, run = 0;
		float sum = 0;
		for (int i = 0; i <= kRoadFan; i++) {
			bool road = i < kRoadFan && s.fan[i].road && s.fan[i].age < kRoadFanStale;
			if (road) {
				sum += WrapPi(s.fan[i].bearing - in.heading);
				run++;
			}
			else if (run) {
				centres[bands++] = WrapPi(in.heading + sum / (float)run);
				run = 0;
				sum = 0;
			}
		}
		s.roadBands = bands;
		if (!bands) return false;
		auto nearest = [&](float want) {
			int best = 0;
			for (int i = 1; i < bands; i++)
				if (std::fabs(WrapPi(centres[i] - want)) < std::fabs(WrapPi(centres[best] - want)))
					best = i;
			return best;
		};
		int pick;
		//a held branch the fan lost for a tick is still where it was, a lone road well off it is the other branch
		if (bands == 1 && s.junction && std::fabs(WrapPi(centres[0] - s.junctionHeading)) > kBranchSame) {
			*out = s.junctionHeading;
			return true;
		}
		if (bands == 1) pick = 0;
		else if (in.destValid) pick = nearest(destBearing);
		else if (s.junction) pick = nearest(s.junctionHeading);
		else {
			pick = nearest(in.heading);
			if ((Noise(s.rng) + 1.0f) * 0.5f < kJunctionTurnChance) {
				int other = (int)(((Noise(s.rng) + 1.0f) * 0.5f) * (float)(bands - 1));
				if (other >= bands - 1) other = bands - 2;
				pick = other >= pick ? other + 1 : other;
			}
			s.junction = true;
			s.junctionX = in.x;
			s.junctionY = in.y;
		}
		if (s.junction) s.junctionHeading = centres[pick];
		*out = centres[pick];
		return true;
	}

	//reaction travel plus braking distance plus the standoff. callers size it for the
	//faster of speed and cruise, so a sighted obstacle stays in range while the rider slows
	inline float FeelerRange(float speedMS, float brakeDecel)
	{
		float v = std::fabs(speedMS);
		if (!Finite(v) || !Finite(brakeDecel) || !(brakeDecel > 0)) return kFeelerRangeMin;
		float metres = v * kReactionTime + v * v / (2.0f * brakeDecel);
		return Clamp(metres * kUnitsPerMetre + kObstacleStandoff, kFeelerRangeMin, kFeelerRangeMax);
	}

	//highest speed that still stops short of the standoff with an obstacle this far
	//ahead, the inverse of FeelerRange
	inline float StoppableSpeed(float obstacleUnits, float brakeDecel, bool hurried = false)
	{
		float gap = (obstacleUnits - (hurried ? kHurriedStandoff : kObstacleStandoff)) / kUnitsPerMetre;
		if (!(gap > 0)) return 0;
		float reach = brakeDecel * (hurried ? kHurriedReactionTime : kReactionTime);
		return std::sqrt(reach * reach + 2.0f * brakeDecel * gap) - reach;
	}

	constexpr float kPersonRadius = 25.0f;		//units a standing person takes up either side of their centre
	constexpr float kPersonClearance = 30.0f;	//units a ride keeps between its flank and a person it passes

	//a person in the ride's lane: ahead of the nose they bound the pace and lean the ride away
	//through the feeler on their side, alongside the body they only lean it away, behind the tail
	//they bound a back off. along and across run from the ride's centre, across to the right
	inline void FoldPerson(Inputs& in, float along, float across, float nose, float tail, float halfWidth)
	{
		float range = in.feelerRange;
		if (!Finite(along) || !Finite(across) || !Finite(nose) || !Finite(tail) || !Finite(halfWidth)
			|| !(range > 0)) return;
		if (std::fabs(across) > halfWidth + kPersonRadius + kPersonClearance) return;
		Probe& side = across < 0 ? in.feelerLeft : in.feelerRight;
		float ahead = along - nose - kPersonRadius;
		float frac = 0;
		if (ahead > 0) {
			if (ahead > range) return;
			frac = ahead / range;
			if (frac < in.personAheadFrac) in.personAheadFrac = frac;
		}
		else if (along < -tail - kPersonRadius) {
			float behind = -along - tail - kPersonRadius;
			if (behind < in.personBehind) in.personBehind = behind;
			return;
		}
		side.valid = true;
		if (frac < side.obstacleFrac) side.obstacleFrac = frac;
	}

	inline bool NearRefusal(const State& s, const Inputs& in)
	{
		float rx = in.x - s.refusedX, ry = in.y - s.refusedY;
		return s.refused && rx * rx + ry * ry <= kRefusedRadius * kRefusedRadius;
	}

	//the clearer side, then the side whose ground rises less, a coin toss when neither is
	inline float ClearerSide(State& s, const Inputs& in, float clearL, float clearR)
	{
		if (clearR > clearL + 0.05f) return 1.0f;
		if (clearL > clearR + 0.05f) return -1.0f;
		if (in.groundLeft.valid && in.groundRight.valid) {
			float riseL = in.groundLeft.groundZ - in.z, riseR = in.groundRight.groundZ - in.z;
			if (riseL > riseR + 20.0f) return 1.0f;
			if (riseR > riseL + 20.0f) return -1.0f;
		}
		return Noise(s.rng) >= 0 ? 1.0f : -1.0f;
	}

	//stuck riding a refusal's edge keeps going round that way, stuck again where it was tries the other side
	inline float StuckSide(State& s, const Inputs& in, float clearL, float clearR)
	{
		if (NearRefusal(s, in) && s.refusedSide != 0
			&& WrapPi(in.heading - s.refusedCentre) * s.refusedSide > 0.5f * s.refusedHalf)
			return s.refusedSide;
		if (s.strikes > 1 && s.escapeSide != 0) return -s.escapeSide;
		return ClearerSide(s, in, clearL, clearR);
	}

	//a stuck heading joins the refused arc when it is near the last refusal, else starts a new one
	inline void Refuse(State& s, const Inputs& in, float side)
	{
		s.refusedSide = side;
		if (!NearRefusal(s, in)) {
			s.refused = true;
			s.refusedX = in.x;
			s.refusedY = in.y;
			s.refusedCentre = in.heading;
			s.refusedHalf = kRefusedHalf;
			return;
		}
		float d = WrapPi(in.heading - s.refusedCentre);
		float lo = std::fmin(-s.refusedHalf, d - kRefusedHalf);
		float hi = std::fmax(s.refusedHalf, d + kRefusedHalf);
		s.refusedCentre = WrapPi(s.refusedCentre + 0.5f * (lo + hi));
		s.refusedHalf = std::fmin(0.5f * (hi - lo), kRefusedHalfMax);
	}

	//a target inside the refused arc rides its edge on the refusal's side, until the ride is past or far from it
	inline float RideRefusal(State& s, const Inputs& in, float target)
	{
		if (!s.refused) return target;
		float rx = in.x - s.refusedX, ry = in.y - s.refusedY;
		float past = rx * std::sin(s.refusedCentre) + ry * std::cos(s.refusedCentre);
		if (past > kRefusedPass || !NearRefusal(s, in)) {
			s.refused = false;
			return target;
		}
		float off = WrapPi(target - s.refusedCentre);
		if (std::fabs(off) >= s.refusedHalf) return target;
		float side = s.refusedSide != 0 ? s.refusedSide : off >= 0 ? 1.0f : -1.0f;
		return WrapPi(s.refusedCentre + side * s.refusedHalf);
	}

	//turn off the blocked heading, backing off first unless a person stands in the way behind
	inline void Escape(State& s, const Inputs& in, float side)
	{
		s.escapeSide = side;
		s.escapeHeading = WrapPi(in.heading + s.escapeSide * (kEscapeTurn + 0.25f * Noise(s.rng)));
		if (!in.destValid) s.wanderHeading = s.escapeHeading;
		s.stuckTime = 0;
		if (in.personBehind > kObstacleStandoff) {
			s.reverseTime = kBackOffMax;
			s.backX = in.x;
			s.backY = in.y;
		}
		else s.escapeTime = kEscapeCommit;
	}

	inline Command Step(State& s, const Inputs& in)
	{
		Command c;
		if (s.phase != kDriving) return c;
		if (!Finite(in.x) || !Finite(in.y) || !Finite(in.z) || !Finite(in.heading)
			|| !Finite(in.speedMS) || !Finite(in.cruise)
			|| !Finite(in.feelerRange) || !Finite(in.brakeDecel)) return c;
		if (!(in.dt > 0) || in.dt > 0.2f) return c;
		if (!FiniteProbe(in.feelerLeft) || !FiniteProbe(in.feelerCentre)
			|| !FiniteProbe(in.feelerRight) || !FiniteProbe(in.groundLeft)
			|| !FiniteProbe(in.groundCentre) || !FiniteProbe(in.groundRight)
			|| !FiniteProbe(in.nearLeft) || !FiniteProbe(in.nearCentre)
			|| !FiniteProbe(in.nearRight)) return c;
		if (in.destValid && (!Finite(in.destX) || !Finite(in.destY)
			|| !Finite(in.arriveRadius))) return c;
		if (!Finite(in.homeRange) || !ReinLaw::Valid(in.turn)) return c;
		TakeRoadSample(s, in);
		s.roadReturnTimer -= in.dt;
		if (in.roadReturnChecked) {
			s.roadReturnTimer = .1f;
			s.roadReturnClear = in.roadReturnClear;
			s.roadNormalX = in.roadNormalX;
			s.roadNormalY = in.roadNormalY;
			if (in.roadReturnClear) s.roadWallSide = 0;
		}
		float destDist = 0;
		if (in.destValid) {
			float dx = in.destX - in.x, dy = in.destY - in.y;
			destDist = std::sqrt(dx * dx + dy * dy);
			if (destDist < in.arriveRadius) {
				if (in.speedMS < 0.6f) {
					s.phase = kDone;
					return c;
				}
				c.brake = 1.0f;
				return c;
			}
		}
		if (s.reverseTime > 0) {
			//a person behind ends the back off a standoff short of them
			if (in.personBehind > kObstacleStandoff) {
				s.reverseTime -= in.dt;
				c.reverse = true;
				c.throttle = 0.8f;
				//backing with the wheel turned away swings the nose toward the escape side
				c.steer = -s.escapeSide;
				float bx = in.x - s.backX, by = in.y - s.backY;
				if (bx * bx + by * by >= kBackOffDistance * kBackOffDistance) s.reverseTime = 0;
			}
			else {
				s.reverseTime = 0;
				c.brake = 1.0f;
			}
			if (s.reverseTime <= 0) {
				s.reverseTime = 0;
				s.stuckTime = 0;
				s.escapeTime = kEscapeCommit;
			}
			return c;
		}
		bool roadL = in.groundLeft.valid && in.groundLeft.roadLike;
		bool roadC = in.groundCentre.valid && in.groundCentre.roadLike;
		bool roadR = in.groundRight.valid && in.groundRight.roadLike;
		bool anyGround = in.groundLeft.valid || in.groundCentre.valid || in.groundRight.valid;
		bool anyInfo = anyGround || in.nearLeft.valid || in.nearCentre.valid
			|| in.nearRight.valid;
		//the near row is the safety floor: level ground just past the nose
		bool nearOkL = in.nearLeft.valid && in.nearLeft.groundZ - in.z <= kMaxStepRise
			&& in.z - in.nearLeft.groundZ <= 250.0f;
		bool nearOkC = in.nearCentre.valid && in.nearCentre.groundZ - in.z <= kMaxStepRise
			&& in.z - in.nearCentre.groundZ <= 250.0f;
		bool nearOkR = in.nearRight.valid && in.nearRight.groundZ - in.z <= kMaxStepRise
			&& in.z - in.nearRight.groundZ <= 250.0f;
		//a blind far probe over a crest or bridge deck is caution, not an edge,
		//while the near row still reads good ground
		bool blindL = !in.groundLeft.valid && nearOkL;
		bool blindC = !in.groundCentre.valid && nearOkC;
		bool blindR = !in.groundRight.valid && nearOkR;
		//both edges are relative to the vehicle's own height: ground far below is a
		//drop, ground far above is an unclimbable slope, an unconfirmed void is an edge
		bool cliffL = anyInfo && ((!in.groundLeft.valid && !nearOkL)
			|| (in.groundLeft.valid && (in.z - in.groundLeft.groundZ > 250.0f
			|| in.groundLeft.groundZ - in.z > kMaxClimbRise)));
		bool cliffC = anyInfo && ((!in.groundCentre.valid && !nearOkC)
			|| (in.groundCentre.valid && (in.z - in.groundCentre.groundZ > 250.0f
			|| in.groundCentre.groundZ - in.z > kMaxClimbRise)));
		bool cliffR = anyInfo && ((!in.groundRight.valid && !nearOkR)
			|| (in.groundRight.valid && (in.z - in.groundRight.groundZ > 250.0f
			|| in.groundRight.groundZ - in.z > kMaxClimbRise)));
		//an invalid near probe stays neutral, the far row already covers voids
		if (in.nearLeft.valid && (in.nearLeft.groundZ - in.z > kMaxStepRise
			|| in.z - in.nearLeft.groundZ > 250.0f)) cliffL = true;
		if (in.nearCentre.valid && (in.nearCentre.groundZ - in.z > kMaxStepRise
			|| in.z - in.nearCentre.groundZ > 250.0f)) cliffC = true;
		if (in.nearRight.valid && (in.nearRight.groundZ - in.z > kMaxStepRise
			|| in.z - in.nearRight.groundZ > 250.0f)) cliffR = true;
		float target;
		float destBearing = in.destValid ? std::atan2(in.destX - in.x, in.destY - in.y) : 0;
		float roadHeading = 0;
		bool haveRoad = PickRoad(s, in, destBearing, &roadHeading);
		if (in.onRoad) {
			s.roadReturnTimer = 0;
			s.roadReturnClear = true;
			s.roadWallSide = 0;
			s.roadKnown = true;
			s.roadX = in.x;
			s.roadY = in.y;
			s.roadHeading = haveRoad ? roadHeading : in.heading;
			s.roadAge = 0;
		}
		else s.roadAge += in.dt;
		//off the road it last stood on, seek that known point
		float rejoinHeading = 0;
		s.rejoining = false;
		if (!haveRoad && !in.onRoad && s.roadKnown && s.roadAge < kRoadMemory) {
			float rx = in.x - s.roadX, ry = in.y - s.roadY;
			if (rx * rx + ry * ry < kRoadRejoinRange * kRoadRejoinRange) {
				//return to road actually visited; projecting it forward can put the target behind a fence
				rejoinHeading = std::atan2(-rx, -ry);
				float normal2=s.roadNormalX*s.roadNormalX+s.roadNormalY*s.roadNormalY;
				if (!s.roadReturnClear && normal2>.5f && normal2<1.5f) {
					//follow the obstruction until the whole route back to the road opens
					float tx=-s.roadNormalY, ty=s.roadNormalX;
					if (!s.roadWallSide) s.roadWallSide=(-rx*tx-ry*ty)>=0 ? 1.f : -1.f;
					rejoinHeading=std::atan2(tx*s.roadWallSide+.2f*s.roadNormalX,
						ty*s.roadWallSide+.2f*s.roadNormalY);
				}
				s.rejoining = true;
			}
		}
		bool roadSteered = false;
		s.homing = false;
		if (in.homeRange > 0 && !in.destValid) {
			if (!s.homeSeeded) {
				s.homeX = in.x;
				s.homeY = in.y;
				s.homeSeeded = true;
			}
			float hx = s.homeX - in.x, hy = s.homeY - in.y;
			s.homing = hx * hx + hy * hy > in.homeRange * in.homeRange;
		}
		if (s.escapeTime > 0) {
			s.escapeTime -= in.dt;
			target = s.escapeHeading;
		}
		else if (in.destValid) {
			target = destBearing;
			float dx = in.destX - in.x, dy = in.destY - in.y;
			if (haveRoad && dx * dx + dy * dy > kRoadDestMin * kRoadDestMin
				&& std::fabs(WrapPi(roadHeading - destBearing)) < kRoadDestCone) {
				target = roadHeading;
				roadSteered = true;
			}
		} else if (s.homing) {
			//past its range it turns for home, and the roam carries on from that heading once back inside
			target = std::atan2(s.homeX - in.x, s.homeY - in.y);
			s.wanderHeading = target;
			s.wanderSeeded = true;
		} else if (haveRoad || s.rejoining) {
			target = haveRoad ? roadHeading : rejoinHeading;
			s.wanderHeading = target;
			s.wanderSeeded = true;
			roadSteered = true;
		} else {
			if (!s.wanderSeeded) {
				s.wanderHeading = in.heading;
				s.wanderSeeded = true;
			}
			s.wanderHeading = WrapPi(s.wanderHeading + Noise(s.rng) * 0.4f * in.dt);
			if (roadC)
				//already on the road, stop the drift pulling us off it
				s.wanderHeading = WrapPi(s.wanderHeading
					+ WrapPi(in.heading - s.wanderHeading) * Clamp(1.5f * in.dt, 0, 1.0f));
			else if (roadL != roadR)
				s.wanderHeading = WrapPi(s.wanderHeading
					+ WrapPi(in.heading + (roadR ? 0.45f : -0.45f) - s.wanderHeading)
					* Clamp(2.0f * in.dt, 0, 1.0f));
			target = s.wanderHeading;
		}
		if (s.escapeTime <= 0) target = RideRefusal(s, in, target);
		c.steer = Steer(in, WrapPi(target - in.heading));
		//off road with road to one side, lean onto it, softly enough that no road means no fuss
		if (!in.destValid && !roadSteered && !s.homing && !roadC && roadL != roadR)
			c.steer = Clamp(c.steer + (roadR ? 0.35f : -0.35f), -1.0f, 1.0f);
		float clearL = in.feelerLeft.valid ? Clamp(in.feelerLeft.obstacleFrac, 0, 1.0f) : 1.0f;
		float clearC = in.feelerCentre.valid ? Clamp(in.feelerCentre.obstacleFrac, 0, 1.0f) : 1.0f;
		float clearR = in.feelerRight.valid ? Clamp(in.feelerRight.obstacleFrac, 0, 1.0f) : 1.0f;
		if (cliffL) clearL = 0;
		else if (blindL && clearL > 0.6f) clearL = 0.6f;
		if (cliffC) clearC = 0;
		if (cliffR) clearR = 0;
		else if (blindR && clearR > 0.6f) clearR = 0.6f;
		float clearPerson = Finite(in.personAheadFrac) ? Clamp(in.personAheadFrac, 0, 1.0f) : 1.0f;
		bool personNearest = clearPerson < clearC;
		if (personNearest) clearC = clearPerson;
		float range = in.feelerRange > 0 ? in.feelerRange
			: FeelerRange(std::fmax(std::fabs(in.speedMS), in.cruise),
				in.brakeDecel > 0 ? in.brakeDecel : kDefaultBrakeDecel);
		if (s.passTime > 0) s.passTime -= in.dt;
		if (!in.held && personNearest && clearPerson*range < 800 && s.escapeTime <= 0) {
			float side = s.passTime > 0 ? s.passSide : ClearerSide(s,in,clearL,clearR);
			float room = side < 0 ? clearL : clearR;
			if (room*range > 600) {
				if (s.passTime <= 0) {
					s.passSide = side;
					s.passHeading = WrapPi(in.heading + side*.55f);
					++s.goRounds;
				}
				s.passTime = .8f;
			}
		}
		if (s.passTime > 0) {
			float room = s.passSide < 0 ? clearL : clearR;
			if (room*range > 250 && !in.held && s.escapeTime <= 0)
				c.steer = Steer(in, WrapPi(s.passHeading - in.heading));
			else s.passTime = 0;
		}
		float bias = 1.2f * (clearR - clearL) * (1.0f - clearC);
		bool boxed = clearL < 0.3f && clearC < 0.3f && clearR < 0.3f;
		float vT = in.cruise * (1.0f - 0.5f * std::fabs(c.steer));
		if (vT < 3.0f) vT = 3.0f;
		//creep on the near row's authority while the planner is blind
		if (blindC && vT > 5.0f) vT = 5.0f;
		if (in.destValid && destDist < 350.0f) {
			float arrive = destDist / 350.0f * 8.0f;
			if (arrive < 2.0f) arrive = 2.0f;
			if (vT > arrive) vT = arrive;
		}
		float decel = in.brakeDecel > 0 ? in.brakeDecel : kDefaultBrakeDecel;
		//never faster than the longest feeler can still stop from
		float sightLimit = StoppableSpeed(kFeelerRangeMax, decel, in.hurried);
		if (vT > sightLimit) vT = sightLimit;
		//the stuck clock watches what the cruise governor asked for, not the avoidance overrides
		float demand = in.speedMS < vT ? Clamp((vT - in.speedMS) * 0.6f, 0, 1.0f) : 0;
		//a centre hit caps the speed at what still stops short of it, braking from the
		//tick it is seen, a stop inside the standoff leaves the stuck clock to reverse out
		bool obstacleBound = false;
		float stopGap = 0;
		if (clearC < 1.0f) {
			float range = in.feelerRange > 0 ? in.feelerRange
				: FeelerRange(std::fmax(std::fabs(in.speedMS), in.cruise), decel);
			float ahead = clearC * range;
			stopGap = (ahead - (in.hurried ? kHurriedStandoff : kObstacleStandoff)) / kUnitsPerMetre;
			float vStop = StoppableSpeed(ahead, decel, in.hurried);
			if (ahead > kObstacleStandoff && vStop < kObstacleCreep) vStop = kObstacleCreep;
			if (vStop < vT || in.speedMS > vStop) {
				if (vStop < vT) vT = vStop;
				obstacleBound = true;
			}
		}
		if (in.speedMS < vT) c.throttle = Clamp((vT - in.speedMS) * 0.6f, 0, 1.0f);
		else if (obstacleBound) {
			//the deceleration that ends the stop at the standoff, as a share of the planned one
			float needed = stopGap > 0 ? in.speedMS * in.speedMS / (2.0f * stopGap) / decel : 1.0f;
			c.brake = Clamp(std::fmax(needed, (in.speedMS - vT) * kObstacleBrakeGain), 0, 1.0f);
		}
		else if (in.speedMS > vT + 1.2f) c.brake = Clamp((in.speedMS - vT) * 0.3f, 0, 1.0f);
		//keep a chosen escape turn even when all forward feelers are blocked
		if (boxed && !s.refused && !s.rejoining && s.escapeTime <= 0 && s.passTime <= 0)
			c.steer = Clamp(bias, -1.0f, 1.0f);
		else c.steer = Clamp(c.steer + bias, -1.0f, 1.0f);
		if (cliffC) {
			//never drive over the edge, demand keeps the stuck clock running so we reverse out
			c.brake = 1.0f;
			c.throttle = 0;
		}
		else c.pace = vT;
		s.lastSteer = c.steer;
		//sustained healthy driving forgives old strikes, a long ride must not die
		//of accumulated hiccups
		if (in.speedMS > 2.5f) {
			s.strikeCool += in.dt;
			if (s.strikeCool > 10.0f) {
				s.strikes = 0;
				s.strikeCool = 0;
			}
		}
		else s.strikeCool = 0;
		//a person holding the ride up is waited for, never counted as a wedge
		bool personHolds = personNearest && obstacleBound && !cliffC;
		if (in.held) {
			s.stuckTime = 0;
			s.personWait = 0;
		}
		else if (personHolds && in.speedMS < 1.0f) {
			s.stuckTime = 0;
			s.personWait += in.dt;
			if (s.personWait > kPersonPatience) {
				s.personWait = 0;
				s.goRounds++;
				Escape(s, in, ClearerSide(s, in, clearL, clearR));
			}
		}
		else if (demand > 0.3f && in.speedMS < 1.0f) {
			s.personWait = 0;
			s.stuckTime += in.dt;
			if (s.stuckTime > 2.2f) {
				//strikes count escapes from one spot, getting clear of it starts afresh
				float ax = in.x - s.anchorX, ay = in.y - s.anchorY;
				if (s.strikes > 0 && ax * ax + ay * ay > kEscapeProgress * kEscapeProgress)
					s.strikes = 0;
				if (s.strikes == 0) {
					s.anchorX = in.x;
					s.anchorY = in.y;
				}
				s.strikes++;
				if (s.strikes > kMaxStrikes) {
					s.phase = kAborted;
					s.abortReason = "wedged";
					return c;
				}
				float side = s.rejoining && !s.roadReturnClear && std::fabs(c.steer)>.1f
					? (c.steer>0 ? 1.f : -1.f) : StuckSide(s, in, clearL, clearR);
				Refuse(s, in, side);
				Escape(s, in, side);
			}
		}
		else {
			s.personWait = 0;
			if (s.stuckTime > 0) s.stuckTime -= in.dt;
		}
		return c;
	}
}

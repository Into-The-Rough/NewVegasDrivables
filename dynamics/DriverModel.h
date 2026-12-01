#pragma once
#include "RecoveryLadder.h"
#include "RoadSections.h"
#include "src/LaneDrive.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

//the driver: every frame each ride reads the corridor ahead of it, picks what it follows, holds a lateral decision taken
//at kDecisionHz with hysteresis (its lane, a nudge inside its half, a borrow across the centre, a yield short of what it
//cannot pass yet, a hold short of a stretch another way has), and sets its speed by the following model
namespace Lanes {
	constexpr float kDecisionEvery = .5f; //s between lateral decisions
	constexpr float kModeHold = 2.0f; //s a nudge or borrow is kept before it is given up for a yield
	constexpr float kHorizonMin = 1500.0f, kHorizonMax = 10500.0f;
	constexpr float kDecideReach = 3000.0f; //an obstacle this far ahead is judged for the lateral decision, so a yield is laid in time
	constexpr uint32_t kMaxSamples = 212;
	constexpr float kIdmS0 = 140.0f; //standing gap
	constexpr float kArcOffsetMax = 600.0f; //across a body is at most taken to run at when its distance along a bend is judged
	constexpr float kArcMinShare = .25f; //a bend shortens the distance to a point ahead to no less than this share of the centreline's
	constexpr float kComfortBrake = 2.0f, kPlanAhead = .5f, kInteraction = .1f;
	constexpr float kBorrowSpeed = 5.0f; //m/s at most across the centre line
	constexpr uint32_t kBorrowChecks = 3, kReturnChecks = 2;
	constexpr float kShiftJerk = 1.0f; //m/s³ a shift line is laid at when there is the room, else at the lock's least
	constexpr float kShiftMinLengths = 1.3f; //a shift is never shorter than this many body lengths
	constexpr float kLockRadius = 600.0f; //the tightest circle a ride turns, a car at full lock
	constexpr float kHorseShiftMinLengths = .5f, kHorseLockRadius = 120.0f; //a horse steps aside nearly in place
	constexpr float kShiftLockFactor = 2.2f; //a shift of dl across needs this times sqrt(kLockRadius dl) along at full lock
	constexpr float kShiftEndLengths = 1.0f; //a shift into a tight gap is complete this many lengths before it, scaled by the shift's size in half widths, so the pursuit's lag
	constexpr float kShiftEndRoomy = .5f; //on the line has died away. into a roomy one only this many, the body may still be straightening
	constexpr float kTrackLagLengths = 1.0f, kHorseTrackLagLengths = .3f; //the body trails the line it steers to by this along, so a line is judged where the body will be
	//where the body is against its line: the pursuit starts a shift early and finishes it late, so the body's across at an along is
	//the line's taken over a spread of alongs round it, in lengths, the spread growing with speed. measured on the simulator's
	//pursuit as the alongs at which a step in the line is a tenth, a quarter, half, three quarters and nine tenths done
	constexpr float kTrackKernel[5] = {-.8f, -.4f, .1f, .65f, 1.2f}, kHorseTrackKernel[5] = {-1.2f, -.9f, -.35f, .6f, 1.9f};
	constexpr float kTrackKernelAtRest = .8f, kTrackKernelPerSpeed = .04f; //the spread's scale at a crawl and its growth per m/s
	constexpr float kYieldLengths = .5f; //a yield stops this much further back than the shift needs, so stopping late still leaves the room
	constexpr float kConverge = 150.0f; //along over which a path closes on its line from where the body stands
	constexpr float kTrackSlack = 20.0f; //what the pursuit may miss a line by at speed, kept beside what is passed where there is room
	constexpr float kFitSlop = .5f; //a body fits a band it misses by less than this, so a line laid along a band's edge holds
	constexpr float kReturnKeep = 50.0f; //a return under way landing this near the lane is kept, following closes the rest
	constexpr float kCreep = 1.5f; //m/s through a gap with no room for that miss
	constexpr float kPassSlack = 6.0f; //units of lateral room a body passing another keeps for every m/s it does, the tracking miss at speed
	constexpr float kReverseSwing = 60.0f; //across a backing body's tail may swing as it steers, kept from bodies beside and behind it
	constexpr float kLateralAccel = .35f * 9.81f, kCurveChord = 200.0f;
	constexpr float kBendGrip = .75f; //of the lateral grip a bend is taken at, the lock the steering limiter leaves in hand to hold the line
	constexpr float kWheelbaseOfLength = .85f; //a ride that reports no wheelbase has this much of its length between its axles
	constexpr float kCutKept = 60.0f; //the most of the pursuit's inside cut the body is predicted off its line by, more is a kink and single file
	constexpr float kClearanceEvery = 1.0f; //s held by the sweep on a known blocker per brush more kept from statics
	constexpr float kClearanceMax = 2 * kMargin; //the most kept from statics beyond their margin
	constexpr float kArrival = 45.0f, kArrivedSpeed = .3f;
	constexpr float kLeaderReach = 6000.0f;
	constexpr float kAskReach = 1500.0f; //a way round comes back onto the lane no further than this past where it was asked, what one search reaches
	constexpr float kOncomingFactor = 1.5f; //an oncoming ride must be this many times my pass time away
	constexpr float kPathSlope = .7f, kHorsePathSlope = 1.5f; //across per unit along the path may change at most
	constexpr float kPi = 3.14159265358979f;

	//a ride whose lateral decisions are written to stderr, for the simulator
	inline uint32_t gDebugRide = 0;

	inline float Clamp(float v, float lo, float hi) { return (std::max)(lo, (std::min)(hi, v)); }

	inline float Smooth(float t)
	{
		t = Clamp(t, 0, 1);
		return t * t * (3 - 2 * t);
	}

	//the least along a shift of across units can take at full lock, never under the length floor, which a shift smaller than
	//a body's half width needs only in proportion
	inline float ShiftRunMin(float across, float length, Kind kind, float halfWidth)
	{
		const bool horse = kind == Kind::Horse;
		const float floor = (horse ? kHorseShiftMinLengths : kShiftMinLengths) * length * (std::min)(1.0f, std::fabs(across) / (std::max)(1.0f, halfWidth));
		return (std::max)(floor, kShiftLockFactor * std::sqrt((horse ? kHorseLockRadius : kLockRadius) * std::fabs(across)));
	}

	inline RideState* Slot(State& state, uint32_t id)
	{
		RideState* free = nullptr;
		for (auto& s : state.rides) {
			if (s.id == id) return &s;
			if (!free && !s.id) free = &s;
		}
		if (free) {
			*free = {};
			free->id = id;
		}
		return free;
	}

	inline float Idm(float gap, float speed, float lead, float s0, float v0, float accel, float braking)
	{
		float v = (std::max)(0.0f, speed), a = (std::max)(.1f, accel), b = (std::max)(.1f, (std::min)(kComfortBrake, braking * .5f));
		float metres = (std::max)(gap, 1.0f) / kUnitsPerMetre;
		float headway = 1.2f;
		float wanted = s0 / kUnitsPerMetre + (std::max)(0.0f, v * headway + v * (v - lead) / (2 * std::sqrt(a * b)));
		float ratio = v0 > .1f ? v / v0 : 1.0f;
		return a * (1 - ratio * ratio * ratio * ratio - (wanted / metres) * (wanted / metres));
	}

	//what a ride may follow: a body, a blocker, a hold point short of a stretch, or the road's end
	struct Thing {
		enum What : uint8_t {
			None,
			Body_,
			Blocker_,
			Hold_,
			End_
		} what = None;

		float gap = kFar; //own along from my nose to its near edge, as the following model is to read it
		float distance = kFar; //the along itself
		float lead = 0; //m/s along my way
		uint32_t id = 0;
		const Body* body = nullptr;
		bool oncoming = false;
	};

	struct Sample {
		float ownS = 0, along = 0;
		Bands bands; //own frame, verge included
		float lane = 0, kerb = 0, opposite = 0, heading = 0, limit = 20;
		float divider = 0; //own across of the line the ways keep either side of
	};

	//another body as this ride sees it
	struct Other {
		const Body* body = nullptr;
		float s0 = 0, s1 = 0, l = 0, w = 0, speed = 0;
		bool oncoming = false;
		bool backing = false; //it is reversing for room, which is not mine to take
	};

	inline void PlanRide(State& state, const Input& input, const std::vector<std::vector<Body>>& bodies, const Ride& ride, RideState& rs, float dt, Plan& plan,
		const std::vector<float>& divider)
	{
		const Road& road = input.roads[ride.road];
		const std::vector<Blocker>* blockers = input.blockers ? &input.blockers[ride.road] : nullptr;
		const uint8_t d = ride.direction;
		const float s = Own(road, d, ride.along), l = OwnAcross(d, ride.across), w = ride.halfWidth, v = ride.speed;
		const float braking = (std::max)(.5f, ride.braking), length = ride.front + ride.rear;
		const float stopping = v > 0 ? v * v / (2 * braking) * kUnitsPerMetre : 0.0f;
		const float horizon = Clamp(stopping + kStandoff, kHorizonMin, kHorizonMax);
		const uint32_t samples = (std::min)(kMaxSamples, uint32_t((std::max)(horizon, kDecideReach) / kCorridorSample) + 1);
		const float step = kCorridorSample;
		plan.id = ride.id;

		//held, a ride gives up more of the margin it keeps from statics the longer it has been held, so a gap its body fits but its
		//margins do not is taken once it has waited long enough
		const Clearances relief = Relief(rs.frustration);
		static thread_local std::vector<Sample> sm;
		sm.resize(samples);
		for (uint32_t k = 0; k < samples; ++k) {
			Sample& x = sm[k];
			x.ownS = (std::min)(road.length, s + k * step);
			x.along = Forward(road, d, x.ownS);
			OwnFreeBands(road, blockers, x.along, d, kVergeRoom, x.bands, (std::max)(ride.front, ride.rear) + kBodyGap, relief.shrink);
			x.lane = KeepRight(road, x.along, d, w, ride.kind);
			x.divider = DividerAt(divider, x.along, d);
			Edges(road, x.along, d, x.kerb, x.opposite);
			Station st = At(road, x.along);
			x.heading = st.heading;
			x.limit = st.speedLimit;
		}
		//the lane eases where the road's reach jumps: drawn toward the centre before a narrowing and let out again after it no
		//faster than kLaneSlope, so the lane is a line a body can hold rather than a step it swerves for
		for (uint32_t k = samples - 1; k-- > 0;) sm[k].lane = (std::min)(sm[k].lane, sm[k + 1].lane + kLaneSlope * step);
		for (uint32_t k = 1; k < samples; ++k) sm[k].lane = (std::min)(sm[k].lane, sm[k - 1].lane + kLaneSlope * step);
		//the pursuit cuts the inside of a bend by the sagitta of the chord it aims along, so the body runs that far off its
		//line toward the inside there: positive toward its own kerb on a right hand bend
		const float wheelbase = ride.wheelbase > 0 ? ride.wheelbase : kWheelbaseOfLength * length;
		auto headingAt = [&](float ownS) {
			const float k = Clamp((ownS - s) / step, 0, float(samples - 1));
			const uint32_t i = (std::min)(uint32_t(k), samples - 1), j = (std::min)(i + 1, samples - 1);
			return sm[i].heading + std::remainder(sm[j].heading - sm[i].heading, 2 * kPi) * (k - float(i));
		};
		auto cutAtSpeed = [&](float ownS, float speed) {
			const float look0 = PursuitLook(speed, wheelbase);
			const float look = PursuitBendLook(look0, wheelbase, std::fabs(std::remainder(headingAt(ownS + look0) - headingAt(ownS), 2 * kPi)));
			return Clamp(PursuitCut(look, std::remainder(headingAt(ownS + look) - headingAt(ownS), 2 * kPi)), -kCutKept, kCutKept);
		};
		auto cutAt = [&](float ownS) {
			return cutAtSpeed(ownS, v);
		};
		//a line laid past things is taken beside them at the pass's pace, so that is the cut it is laid for and judged by whatever
		//the body is doing now. the lane is judged at the speed the body is doing
		const float passPace = Clamp(ride.cruise, kCreep, kBorrowSpeed);
		auto lineCut = [&](float ownS) {
			return rs.shiftLaid ? cutAtSpeed(ownS, passPace) : cutAt(ownS);
		};
		//the other way's widest body hugs a narrow half over the centre, and cuts inside a bend turning toward the centre, as
		//my own does where I turn toward it: the lane keeps my body clear of both, the floor eased behind and ahead at the
		//lane's slope so it is a line the body can hold, never past my kerb
		static thread_local std::vector<float> floorLane;
		floorLane.assign(samples, 0.0f);
		for (uint32_t k = 0; k < samples; ++k) {
			const float wo = road.trafficHalfWidth;
			const float otherInner = KeepRight(road, sm[k].along, uint8_t(1 - d), wo, Kind::Car) - wo;
			const float c = cutAt(sm[k].ownS);
			const float intrude = (std::max)(0.0f, (std::max)(0.0f, c) - otherInner);
			if (intrude > 0) floorLane[k] = intrude + kBodyGap + w;
			if (c < 0) floorLane[k] = (std::max)(floorLane[k], w + kCentreKeep - c);
		}
		for (uint32_t k = 1; k < samples; ++k) floorLane[k] = (std::max)(floorLane[k], floorLane[k - 1] - kLaneSlope * step);
		for (uint32_t k = samples - 1; k-- > 0;) floorLane[k] = (std::max)(floorLane[k], floorLane[k + 1] - kLaneSlope * step);
		for (uint32_t k = 0; k < samples; ++k) sm[k].lane = (std::min)((std::max)(sm[k].lane, floorLane[k]), sm[k].kerb - kEdgeKeep - w);
		//a divider standing off the centre into my side keeps my lane right of it, onto the verge where it must
		for (uint32_t k = 0; k < samples; ++k)
			if (sm[k].divider > 0) sm[k].lane = (std::max)(sm[k].lane, sm[k].divider + w + kCentreKeep);
		auto laneAt = [&](float ownS) {
			float k = Clamp((ownS - s) / step, 0, float(samples - 1));
			uint32_t i = (std::min)(uint32_t(k), samples - 1), j = (std::min)(i + 1, samples - 1);
			return sm[i].lane + (sm[j].lane - sm[i].lane) * (k - float(i));
		};

		//the others on my road in my frame
		static thread_local std::vector<Other> others;
		others.clear();
		for (const Body& b : bodies[ride.road]) {
			if (b.ride == &ride || b.ride->id == ride.id) continue;
			Other o;
			o.body = &b;
			float a = Own(road, d, b.s0), c = Own(road, d, b.s1);
			o.s0 = (std::min)(a, c);
			o.s1 = (std::max)(a, c);
			o.l = OwnAcross(d, b.across);
			o.w = b.halfWidth;
			o.oncoming = b.direction != d;
			o.speed = b.forwardSpeed * (d ? -1.0f : 1.0f);
			o.backing = b.state->recovery == Recovery::Reverse;
			others.push_back(o);
		}
		//backed off a wedge: the other goes first, given kYieldToStart to see the room and go, then only while it comes on
		//toward me, until it is past or gone or the patience for it is spent. one under way along my way is a leader to follow
		const Other* yieldOn = nullptr;
		if (rs.yieldTo) {
			for (const Other& o : others)
				if (o.body->ride->id == rs.yieldTo && o.s1 > s - ride.rear && rs.yieldFor > 0 && (Standing(*o.body) ? rs.yieldFor > kYieldToFor - kYieldToStart : o.oncoming))
					yieldOn = &o;
			if (!yieldOn) rs.yieldTo = 0;
		}

		//blockers in my frame
		struct Block {
			const Blocker* b = nullptr;
			float s0 = 0, s1 = 0, lo = 0, hi = 0;
		};

		static thread_local std::vector<Block> blocks;
		blocks.clear();
		if (blockers)
			for (const Blocker& b : *blockers) {
				Block x;
				x.b = &b;
				float a = Own(road, d, b.begin), c = Own(road, d, b.end);
				x.s0 = (std::min)(a, c);
				x.s1 = (std::max)(a, c);
				x.lo = (d ? -b.high : b.low) + relief.shrink;
				x.hi = (d ? -b.low : b.high) - relief.shrink;
				blocks.push_back(x);
			}
		const float nose = s + ride.front;
		//held by the sweep on a blocker the lanes know: the line was laid closer than the body tracks, so more is kept from
		//statics, a brush more for every kClearanceEvery held, until that blocker is behind
		{
			bool known = false, behind = true;
			for (const Block& x : blocks) {
				if (x.b->ref == ride.blockedOn) known = true;
				if (x.b->ref == rs.clearanceOn && x.s1 >= s - ride.rear) behind = false;
			}
			if (ride.id == gDebugRide && ride.blockedAhead && rs.decisionIn <= 0)
				std::fprintf(stderr, "  held t %.2f on %u known %d clearance %.0f heldFor %.1f\n", state.clock, ride.blockedOn, known ? 1 : 0, rs.clearance, rs.heldFor);
			if (ride.blockedAhead && ride.blockedOn && known) {
				if (rs.clearanceOn != ride.blockedOn) {
					rs.clearance = 0;
					rs.heldFor = kClearanceEvery;
				}
				rs.clearanceOn = ride.blockedOn;
				rs.heldFor += dt;
				if (rs.heldFor >= kClearanceEvery) {
					rs.heldFor = 0;
					rs.clearance = (std::min)(rs.clearance + kBrush, kClearanceMax);
				}
			} else rs.heldFor = 0;
			if (rs.clearanceOn && behind) {
				rs.clearanceOn = 0;
				rs.clearance = 0;
			}
		}
		//the half width kept from statics, the extra included
		const float ws = w + rs.clearance;

		//the ride has turned round since last seen: its way, clocks and line start afresh, the turn asked for is done
		if (rs.direction != d) {
			rs.direction = d;
			rs.anchor = s;
			rs.stuck = 0;
			rs.spent = 0;
			rs.reverses = 0;
			rs.shiftLaid = false;
			rs.segments = 0;
			rs.mode = Mode::Follow;
			if (rs.recovery == Recovery::TurnBack) rs.recovery = Recovery::None;
		}
		//shifts complete behind the body fold into where the line begins
		while (rs.segments > 1 && s >= rs.segFrom[0] + rs.segRun[0]) {
			rs.shiftStart = rs.segTo[0];
			rs.shiftFromLane = false;
			for (uint8_t i = 1; i < rs.segments; ++i) {
				rs.segFrom[i - 1] = rs.segFrom[i];
				rs.segRun[i - 1] = rs.segRun[i];
				rs.segTo[i - 1] = rs.segTo[i];
				rs.segTight[i - 1] = rs.segTight[i];
			}
			--rs.segments;
		}
		//the tightness under the body: the first shift not yet a body length behind, else the last
		auto activeTight = [&] {
			if (!rs.shiftLaid || !rs.segments) return;
			uint8_t a = rs.segments - 1;
			for (uint8_t i = 0; i < rs.segments; ++i)
				if (rs.segFrom[i] + rs.segRun[i] + length > s) {
					a = i;
					break;
				}
			rs.tight = rs.segTight[a];
		};
		activeTight();
		//the line I am on: the line laid, whatever the mode is doing on it, else my lane
		auto shifting = [&] {
			return rs.shiftLaid;
		};
		const bool onShift = shifting();
		auto lineAt = [&](float ownS) {
			if (!rs.shiftLaid) return laneAt(ownS);
			//up to a first shift laid ahead the line is the lane, a shift laid from where the body stood begins at that across
			if (!rs.segments || ownS < rs.segFrom[0]) return rs.shiftFromLane ? laneAt(ownS) : rs.shiftStart;
			float at = rs.shiftStart;
			for (uint8_t i = 0; i < rs.segments; ++i) {
				if (ownS < rs.segFrom[i]) break;
				float prev = i ? rs.segTo[i - 1] : rs.shiftFromLane ? laneAt(rs.segFrom[0])
																	: rs.shiftStart;
				at = prev + (rs.segTo[i] - prev) * Smooth((ownS - rs.segFrom[i]) / (std::max)(1.0f, rs.segRun[i]));
			}
			return at;
		};
		auto lineEnd = [&] {
			return rs.segments ? rs.segFrom[rs.segments - 1] + rs.segRun[rs.segments - 1] : s;
		};
		auto finalL = [&] {
			return rs.segments ? rs.segTo[rs.segments - 1] : rs.shiftStart;
		};
		//whether an along falls inside a shift laid, which a new shift may not cut
		auto insideShift = [&](float at) {
			for (uint8_t i = 0; i < rs.segments; ++i)
				if (at > rs.segFrom[i] + .5f && at < rs.segFrom[i] + rs.segRun[i] - .5f) return true;
			return false;
		};

		//the first thing stood on my line ahead: a blocker, or a ride stood still that is not a queue
		float obS0 = kFar, obS1 = kFar, obLo = 0, obHi = 0;
		uint32_t obRef = 0;
		const Other* obBody = nullptr;
		const float decideReach = (std::max)(horizon, kDecideReach);
		if (ride.id == gDebugRide && rs.decisionIn - dt <= 0) {
			std::fprintf(stderr, "  blocks t %.2f s %.0f l %.0f nose %.0f mode %s laid %d start %.0f segs", state.clock, s, l, nose, Name(rs.mode), rs.shiftLaid ? 1 : 0, rs.shiftStart);
			for (uint8_t i = 0; i < rs.segments; ++i) std::fprintf(stderr, " {%.0f +%.0f -> %.0f%s}", rs.segFrom[i], rs.segRun[i], rs.segTo[i], rs.segTight[i] ? " tight" : "");
			std::fprintf(stderr, " |");
			for (const Block& x : blocks)
				if (x.s1 >= nose && x.s0 <= s + decideReach) std::fprintf(stderr, " [%u %.0f..%.0f %.0f..%.0f line %.0f]", x.b->ref, x.s0, x.s1, x.lo, x.hi, lineAt(x.s0));
			std::fprintf(stderr, "\n");
		}
		//judged where the body's centre runs while any of it is beside the thing, as the following model judges it
		for (const Block& x : blocks) {
			if (x.s1 < nose || x.s0 > s + decideReach || x.s0 >= obS0) continue;
			bool meets = false;
			for (float at = (std::max)(x.s0 - ride.front, s); at <= x.s1 + ride.rear && !meets; at += step) {
				const float line = lineAt(at) + lineCut(at);
				meets = x.lo < line + ws - kBrush && x.hi > line - ws + kBrush;
			}
			if (meets) {
				obS0 = x.s0;
				obS1 = x.s1;
				obLo = x.lo;
				obHi = x.hi;
				obRef = x.b->ref;
				obBody = nullptr;
			}
		}
		//inside a stretch, a body stood at or beyond the other way's hold point waits for me to come through: my line returns
		//to my half before it, so it is no obstacle to yield to, or the two of us would wait on each other for ever
		float holdOther = kFar;
		if (const Section* within = SectionAhead(state, ride.road, Forward(road, d, s - ride.rear), Forward(road, d, s + ride.front))) {
			const float begin = Own(road, d, d ? within->end : within->begin), end = Own(road, d, d ? within->begin : within->end);
			if (s > begin && s < end) holdOther = Own(road, d, within->hold[1 - d]) - kHoldZone;
		}
		for (const Other& o : others) {
			if (!Standing(*o.body) || o.s1 < nose || o.s0 > s + decideReach || o.s0 >= obS0) continue;
			if (o.oncoming && o.s0 >= holdOther) continue;
			bool meets = false;
			for (float at = (std::max)(o.s0 - ride.front, s); at <= o.s1 + ride.rear && !meets; at += step) meets = Beside(lineAt(at) + lineCut(at), w, o.l, o.w, kBodyGap);
			if (!meets) continue;
			//a queue, not a blocker: something else stands close ahead of it, or it waits its turn. a queue stood past twice the
			//stuck patience is a jam, and what heads it is a blocker to go round. an oncoming body is never my queue
			bool queue = !o.oncoming && rs.stuck < 2 * kStuckAfter && (o.body->state->mode == Mode::Hold || o.body->state->mode == Mode::Yield);
			if (!o.oncoming && rs.stuck < 2 * kStuckAfter) {
				for (const Other& p : others)
					if (&p != &o && p.s0 > o.s1 && p.s0 - o.s1 < kQueueReach && Beside(o.l, o.w, p.l, p.w, kBodyGap)) queue = true;
				for (const Block& x : blocks)
					if (x.s0 > o.s1 && x.s0 - o.s1 < kQueueReach && x.lo < o.l + o.w + kBodyGap && x.hi > o.l - o.w - kBodyGap) queue = true;
			}
			if (queue) continue;
			obS0 = o.s0;
			obS1 = o.s1;
			obLo = o.l - o.w;
			obHi = o.l + o.w;
			obRef = o.body->ride->id;
			obBody = &o;
		}
		const bool obstacle = obS0 < kFar;
		//a line laid past something the lane itself still runs into is kept until the lane is clear of it, dropped it would steer
		//the body back into the thing with no room left to lay the line again
		auto laneMeets = [&](float upTo) {
			bool meets = false;
			for (const Block& x : blocks) {
				if (meets || x.s1 < nose || x.s0 > upTo) continue;
				for (float at = (std::max)(x.s0 - ride.front, s); at <= x.s1 + ride.rear && !meets; at += step) {
					const float line = laneAt(at) + cutAt(at);
					meets = x.lo < line + ws - kBrush && x.hi > line - ws + kBrush;
				}
			}
			for (const Other& o : others) {
				if (meets || !Standing(*o.body) || o.s1 < nose || o.s0 > upTo) continue;
				for (float at = (std::max)(o.s0 - ride.front, s); at <= o.s1 + ride.rear && !meets; at += step)
					meets = Beside(laneAt(at) + cutAt(at), w, o.l, o.w, kBodyGap);
			}
			return meets;
		};
		const bool laneBlocked = !obstacle && rs.shiftLaid && rs.decisionIn <= 0 && laneMeets(s + decideReach);

		//the stretch ahead another way may hold, and my hold point short of it, on my road and on any road sharing its tarmac
		//the stretch my body is in or runs into, looked for from my tail so one I am leaving still counts while I overlap it
		const Section* section = SectionAhead(state, ride.road, Forward(road, d, s - ride.rear), Forward(road, d, s + horizon));
		float holdAt = kFar;
		bool insideSection = false, mayEnter = true;
		uint8_t sectionWay = d;
		if (section) {
			float h = Own(road, d, section->hold[d]);
			float sBegin = Own(road, d, d ? section->end : section->begin);
			//inside by the centre, as the leases count it, so a body the stretch counts inside is never told to hold outside it
			insideSection = s > sBegin;
			mayEnter = MayEnter(*section, d, Swings(*section, ride));
			if (!insideSection && !mayEnter) holdAt = h;
		}
		for (uint32_t r = 0; r < input.roadCount; ++r) {
			if (r == ride.road) continue;
			for (const Body& b : bodies[r]) {
				if (b.ride != &ride) continue;
				const Road& there = input.roads[r];
				float aS = Own(there, b.direction, b.along), aNose = aS + ride.front;
				const Section* sec = SectionAhead(state, r, Forward(there, b.direction, aS - ride.rear), Forward(there, b.direction, aS + horizon));
				if (!sec) continue;
				float h = Own(there, b.direction, sec->hold[b.direction]);
				float sBegin = Own(there, b.direction, b.direction ? sec->end : sec->begin);
				bool inside = aS > sBegin;
				bool may = MayEnter(*sec, b.direction, Swings(*sec, ride));
				//the hold point as far ahead of me as it is ahead of my body there
				float at = nose + (h - aNose);
				if (!inside && !may && at < holdAt) {
					holdAt = at;
					section = sec;
					sectionWay = b.direction;
					insideSection = false;
					mayEnter = false;
				} else if (inside && !section) {
					section = sec;
					sectionWay = b.direction;
					insideSection = true;
				}
			}
		}
		(void)sectionWay;

		//the lateral decision, judged every kDecisionEvery
		rs.decisionIn -= dt;
		const bool decide = rs.decisionIn <= 0;
		if (decide) rs.decisionIn = kDecisionEvery;
		auto spanSamples = [&](uint32_t& k0, uint32_t& k1) {
			k0 = uint32_t(Clamp((obS0 - ride.rear - kBodyGap - s) / step, 0, float(samples - 1)));
			k1 = uint32_t(Clamp((obS1 + ride.front + kBodyGap - s) / step, 0, float(samples - 1)));
		};
		//bands at a sample with the rides stood within a body's reach of it taken out, as the statics are
		const float reach = (std::max)(ride.front, ride.rear) + kBodyGap;
		static thread_local std::vector<Bands> bk;
		bk.resize(samples);
		for (uint32_t k = 0; k < samples; ++k) {
			Bands b = sm[k].bands;
			for (const Other& o : others)
				if (Standing(*o.body) && o.s0 < sm[k].ownS + reach && o.s1 > sm[k].ownS - reach) b.Subtract(o.l - o.w - kBodyGap, o.l + o.w + kBodyGap);
			bk[k] = b;
		}
		//the statics' bands with all the margin a held ride ever gives up, what the line frustration will open is judged by
		static thread_local std::vector<Bands> bkFull;
		const std::vector<Bands>* bandSet = &bk;
		auto bandsAt = [&](uint32_t k) {
			return (*bandSet)[k];
		};
		//the across the body's path holds before a new shift laid from an along: the line laid up to that along and held
		//from it, since the shifts from there on are replaced, the lane when following, else where the body is
		auto baseAt = [&](float ownS, float start) {
			if (shifting()) return lineAt((std::min)(ownS, start));
			return start > s + .5f ? laneAt((std::min)(ownS, start)) : l;
		};
		//across per unit along a path bends at most, and the along the body trails the line by as it steers to it
		const float slope = ride.kind == Kind::Horse ? kHorsePathSlope : kPathSlope;
		const float lag = (ride.kind == Kind::Horse ? kHorseTrackLagLengths : kTrackLagLengths) * length;
		const float* kernel = ride.kind == Kind::Horse ? kHorseTrackKernel : kTrackKernel;
		const float kernelScale = (kTrackKernelAtRest + kTrackKernelPerSpeed * std::fabs(ride.speed)) * length;
		//the along a shift of dl across takes from an along: laid at the jerk the speed allows, never under the lock's least,
		//complete before the obstacle, a length before a tight gap
		auto comfortRun = [&](float dl, float from, bool tight) {
			const float least = ShiftRunMin(dl, length, ride.kind, w);
			float run = (std::max)(least, 4 * std::cbrt(.5f * std::fabs(dl) / kUnitsPerMetre / kShiftJerk) * (std::max)(v, 1.0f) * kUnitsPerMetre);
			if (obstacle) run = (std::max)(least, (std::min)(run, obS0 - lag - ride.front - (tight ? kShiftEndLengths : kShiftEndRoomy) * length - from));
			return run;
		};
		//the runs a shift is tried at: the comfortable one, then the lock's least when that is shorter
		auto runsFor = [&](float dl, float from, bool tight, float out[2]) {
			out[0] = comfortRun(dl, from, tight);
			out[1] = ShiftRunMin(dl, length, ride.kind, w);
			return out[1] < out[0] - 1.0f ? 2u : 1u;
		};
		//lays a shift to an across from an along: from here, over the whole line, or behind the shifts laid before that
		//along, replacing those from it on, a shift under way there completing first. the same end again is left as laid
		auto lay = [&](float target, float start, bool tight, float run, bool cut = false) {
			if (rs.shiftLaid && std::fabs(target - finalL()) < 1.0f) return;
			//the shift under way to this very across goes on as laid, whatever was queued behind it
			if (rs.shiftLaid && rs.segments && start <= s + .5f && std::fabs(target - rs.segTo[0]) < 1.0f && s < rs.segFrom[0] + rs.segRun[0] + .5f) return;
			if (!rs.shiftLaid || start <= s + .5f) {
				rs.shiftStart = l;
				rs.shiftFromLane = start > s + .5f;
				rs.segments = 0;
				rs.shiftLaid = true;
			} else {
				while (rs.segments && rs.segFrom[rs.segments - 1] >= start - .5f) --rs.segments;
				if (rs.segments) {
					const uint8_t last = rs.segments - 1;
					const float end = rs.segFrom[last] + rs.segRun[last];
					//a shift under way there completes first, unless the new line has to cut it: it then ends where the cut falls
					if (cut && start < end - .5f) {
						const float at = lineAt(start);
						rs.segRun[last] = start - rs.segFrom[last];
						rs.segTo[last] = at;
					} else start = (std::max)(start, end);
				}
			}
			if (rs.segments == kShiftSegments) return;
			const float from = (std::max)(s, start);
			const float base = rs.segments ? rs.segTo[rs.segments - 1] : rs.shiftFromLane ? laneAt(from)
																						  : rs.shiftStart;
			const uint8_t i = rs.segments++;
			rs.segFrom[i] = from;
			rs.segTo[i] = target;
			rs.segTight[i] = tight;
			rs.segRun[i] = run > 0 ? run : comfortRun(target - base, from, tight);
			activeTight();
		};
		//the across a line holds at each sample beside the obstacle and on past it for as far as a return to the lane takes:
		//in the band nearest its target at every sample, within what each sample must keep to reach the next bending no more
		//than a path does, so a kerb closing ahead pulls the line in before it rather than breaking it. the target is drawn
		//into what the first sample allows. a gap that pinches shut is no line
		static thread_local std::vector<float> span, spanLo, spanHi;
		span.resize(samples);
		spanLo.resize(samples);
		spanHi.resize(samples);
		//the body trails the line by lag, so the line at a sample is fitted to the bands lag further on, where the body is when
		//it steers to it. span is indexed by the line's sample, the body at sample k is on span[k - lagSamples]
		const uint32_t lagSamples = uint32_t(lag / step + .5f);
		uint32_t kSpanEnd = 0;
		auto followSpan = [&](float& target, bool ownHalf, float margin, uint32_t kFirst, uint32_t k1) {
			kSpanEnd = (std::min)(samples - 1, k1 + uint32_t((ShiftRunMin(laneAt(sm[k1].ownS) - target, length, ride.kind, w) + length) / step));
			const uint32_t jFirst = kFirst > lagSamples ? kFirst - lagSamples : 0, jEnd = kSpanEnd > lagSamples ? kSpanEnd - lagSamples : 0;
			if (jEnd < jFirst) return true;
			float c = target;
			for (uint32_t j = jFirst; j <= jEnd; ++j) {
				Bands b = bandsAt(j + lagSamples);
				if (ownHalf && j + lagSamples <= k1) b.Subtract(-kFar, sm[j + lagSamples].divider + kCentreKeep);
				float fitted = c;
				const Band* f = b.Fit(c, margin - kFitSlop, fitted);
				//the centre keeps a brush of slack inside the band where the band allows, a slop at least, so the body's tracking
				//does not put it in the way and the check does not hang on float equality at the edge
				if (f) {
					const float slack = f->hi - f->lo >= 2 * (margin + kBrush) ? kBrush : 0.0f;
					fitted = f->hi - f->lo >= 2 * margin ? Clamp(fitted, f->lo + margin + slack, f->hi - margin - slack) : (f->lo + f->hi) * .5f;
				}
				if (!f) {
					if (ride.id == gDebugRide) {
						std::fprintf(stderr, "    span to %.0f has no band at k %u ownS %.0f near %.0f bands:", target, j + lagSamples, sm[j + lagSamples].ownS, c);
						for (uint32_t q = 0; q < b.count; ++q) std::fprintf(stderr, " [%.0f %.0f]", b.at[q].lo, b.at[q].hi);
						std::fprintf(stderr, "\n");
					}
					return false;
				}
				spanLo[j] = f->lo + margin - kFitSlop;
				spanHi[j] = f->hi - margin + kFitSlop;
				c = fitted;
			}
			for (uint32_t j = jEnd; j > jFirst; --j) {
				spanLo[j - 1] = (std::max)(spanLo[j - 1], spanLo[j] - slope * step);
				spanHi[j - 1] = (std::min)(spanHi[j - 1], spanHi[j] + slope * step);
				if (spanLo[j - 1] > spanHi[j - 1]) {
					if (ride.id == gDebugRide) std::fprintf(stderr, "    span to %.0f pinches at k %u ownS %.0f\n", target, j - 1 + lagSamples, sm[j - 1 + lagSamples].ownS);
					return false;
				}
			}
			target = Clamp(target, spanLo[jFirst], spanHi[jFirst]);
			c = target;
			for (uint32_t j = jFirst; j <= jEnd; ++j) {
				c = Clamp(c, spanLo[j], spanHi[j]);
				span[j] = c;
			}
			return true;
		};

		if (decide) {
			Mode was = rs.mode;
			if (!obstacle) rs.shutOn = 0;
			rs.noLine = false;
			if (!obstacle && laneBlocked) {
				//the line under way passes what the lane runs into, it stands as laid
			} else if (!obstacle) {
				//nothing on my line: on my lane I follow it, off it the way back to the lane is a line like any other, laid from
				//the earliest along the shift is free of what stands beside the way, so a wreck I am passing is cleared first
				const float laneHere = laneAt(s);
				const bool onLane = std::fabs(l - laneHere) <= kTrackSlack && (!onShift || std::fabs(rs.lTarget - laneHere) <= kTrackSlack);
				if (rs.mode == Mode::Recover) {
				} else if (onLane) {
					rs.mode = Mode::Follow;
					rs.clear = 0;
					rs.safe = 0;
				} else if (++rs.clear >= kReturnChecks) {
					//a return under way is kept while its line is free, else a new one is laid
					bool laid = false;
					if (onShift && std::fabs(rs.lTarget - laneAt(lineEnd())) <= kReturnKeep) {
						const float margin = ws + (rs.tight ? 0.0f : kTrackSlack);
						laid = true;
						for (uint32_t k = 1; k < samples && laid; ++k) {
							const float want = lineAt(sm[k].ownS);
							laid = bandsAt(k).Holding(want - margin + kFitSlop, want + margin - kFitSlop) != nullptr;
						}
					}
					for (int pass = 0; pass < 2 && !laid; ++pass) {
						const float margin = ws + (pass ? 0.0f : kTrackSlack);
						uint32_t bestK = 0;
						float bestStart = 0, bestWant = 0;
						for (float start = s; start <= s + kDecideReach && !laid; start += step) {
							//a deferred start waits for the shift under way to complete, its line is not cut mid way
							if (onShift && start > s + .5f && insideShift(start)) continue;
							const float base0 = baseAt(start, start);
							//the lane where the shift completes is the target, found once over
							float target = laneAt(start + ShiftRunMin(laneAt(start) - base0, length, ride.kind, w));
							float runs[2];
							const uint32_t tries = runsFor(target - base0, start, pass == 1, runs);
							target = laneAt(start + runs[0]);
							for (uint32_t r = 0; r < tries && !laid; ++r) {
								const float run = runs[r];
								//laid only once its whole run is in view, what lies past the last sample is unjudged
								if (start + run > sm[samples - 1].ownS) continue;
								bool free = true;
								for (uint32_t k = 1; k < samples && free; ++k) {
									//judged wherever the body may be against the line: trailing it by its lag, or already on its way by the
									//pursuit's lead, from where the body is now on: where it stands it stands
									{
										//the body here: the line taken over the kernel's spread, only where that reaches into the shift
										float want = 0;
										bool shifting = false;
										for (int i = 0; i < 5; ++i) {
											const float u = kernel[i];
											const float at = sm[k].ownS + u * kernelScale;
											const float base = baseAt(at, start);
											want += at < start ? base : base + (target - base) * Smooth((at - start) / run);
											shifting = shifting || at >= start;
										}
										want *= .2f;
										if (!shifting) continue;
										const float m = margin;
										free = bandsAt(k).Holding(want - m + kFitSlop, want + m - kFitSlop) != nullptr;
										if (!free && k >= bestK) {
											bestK = k;
											bestStart = start;
											bestWant = want;
										}
										if (!free && ride.id == gDebugRide && start + step > s + kDecideReach && r + 1 == tries) {
											Bands b = bandsAt(bestK);
											std::fprintf(stderr, "  return t %.2f pass %d to %.0f furthest start %.0f fails at k %u ownS %.0f want %.0f bands:", state.clock, pass, target, bestStart, bestK, sm[bestK].ownS, bestWant);
											for (uint32_t q = 0; q < b.count; ++q) std::fprintf(stderr, " [%.0f %.0f]", b.at[q].lo, b.at[q].hi);
											std::fprintf(stderr, "\n");
										}
									}
								}
								if (!free) continue;
								if (ride.id == gDebugRide) std::fprintf(stderr, "  return t %.2f s %.0f l %.0f to %.0f from %.0f run %.0f pass %d\n", state.clock, s, l, target, start, run, pass);
								//the mode names the line under way, a return queued behind a borrow is a borrow till it begins
								if (!onShift) rs.mode = Mode::Nudge;
								rs.lTarget = target;
								lay(target, start, pass == 1, run);
								rs.safe = 0;
								laid = true;
							}
						}
					}
				}
			} else {
				rs.clear = 0;
				//a shift laid before the obstacle was in view that runs into it is dropped with those behind it, the line
				//holding its earlier across until a line past the obstacle is laid
				for (uint8_t i = 0; i < rs.segments; ++i) {
					const float from = rs.segFrom[i], to = from + rs.segRun[i];
					if (to <= obS0 - ride.front || from >= obS1 + ride.rear) continue;
					bool clear = true;
					for (float at = (std::max)(from, obS0 - ride.front); at <= (std::min)(to, obS1 + ride.rear) + step && clear; at += step) {
						const float line = lineAt(at) + lineCut(at);
						clear = obBody ? !Beside(line, w, OwnAcross(d, obBody->body->across), obBody->body->halfWidth, kBodyGap) : !(obLo < line + ws - kBrush && obHi > line - ws + kBrush);
					}
					if (clear) continue;
					rs.segments = i;
					break;
				}
				uint32_t k0, k1;
				spanSamples(k0, k1);
				//a borrow begins when its checks are done, the ride this much further on by then
				const float ahead = (std::max)(0.0f, v) * kUnitsPerMetre * kDecisionEvery * (kBorrowChecks - (std::min)(rs.safe, kBorrowChecks - 1));
				//a line past the obstacle: a band beside it the body fits at every sample across it, inside my own half when asked,
				//tried from the bands at the first sample nearest the line under way first, else nearest my lane. the line's
				//across is a value in the band's fitting range over the whole span, so a wreck stood askew narrows the range
				//rather than breaking it and the body never jumps bands mid pass: the value nearest my lane, else the least shift
				//from where I am. with room for the pursuit's miss where the bands allow, else the bare gap taken at a creep. the
				//shift to it is laid from the earliest along it is free of what stands on the way at every sample through the
				//span and complete before the obstacle, so a wreck on the other side first is passed on the line under way and
				//the shift begins behind it. of the lines that hold, the first with such a start is taken, else the first, for
				//the yield
				auto line = [&](bool ownHalf, float& to, bool& tight, bool& room, float& when, float& runOut, bool& cut) {
					uint32_t kFirst = k0;
					while (kFirst < k1 && sm[kFirst].ownS < obS0 - ride.rear) ++kFirst;
					const float lane = laneAt(obS0);
					const float prefer = onShift ? rs.lTarget : lane;
					bool found = false;
					room = false;
					for (int pass = 0; pass < 2; ++pass) {
						const float margin = ws + (pass ? 0.0f : kTrackSlack);
						const float end = (pass ? kShiftEndLengths : kShiftEndRoomy) * length;
						Bands first = bandsAt(kFirst);
						if (ownHalf) first.Subtract(-kFar, sm[kFirst].divider + kCentreKeep);
						//the body runs inside the line by the pursuit's cut beside the obstacle, so the line is laid clear of the
						//band's edges by the least and the most the cut comes to over the span, at the speed the pass is taken
						float cutLo = kFar, cutHi = -kFar;
						for (uint32_t k = kFirst; k <= k1; ++k) {
							const float c = cutAtSpeed(sm[k].ownS, passPace);
							cutLo = (std::min)(cutLo, c);
							cutHi = (std::max)(cutHi, c);
						}
						struct Cand {
							float lo, hi, c;
						};
						Cand cands[kMaxBands];
						uint32_t n = 0;
						for (uint32_t i = 0; i < first.count; ++i) {
							if (first.at[i].hi - first.at[i].lo < 2 * margin + (cutHi - cutLo)) continue;
							Cand x{first.at[i].lo + margin - cutLo, first.at[i].hi - margin - cutHi, 0};
							x.c = Clamp(prefer, x.lo, x.hi);
							uint32_t j = n++;
							while (j && std::fabs(cands[j - 1].c - prefer) > std::fabs(x.c - prefer)) {
								cands[j] = cands[j - 1];
								--j;
							}
							cands[j] = x;
						}
						for (uint32_t i = 0; i < n; ++i) {
							const float tLo = cands[i].lo, tHi = cands[i].hi;
							//the line under way, when it runs in this band, is tried as laid first, then the band's across nearest my
							//lane, the least shift from where I am, and the band's middle
							const bool inBand = onShift && rs.lTarget >= tLo - kTrackSlack && rs.lTarget <= tHi + kTrackSlack;
							const float tries[3] = {inBand ? Clamp(rs.lTarget, tLo, tHi) : Clamp(lane, tLo, tHi), Clamp(l, tLo, tHi), (tLo + tHi) * .5f};
							for (uint32_t t = 0; t < 3; ++t) {
								bool dup = false;
								for (uint32_t u = 0; u < t; ++u) dup = dup || std::fabs(tries[u] - tries[t]) < 1.0f;
								if (dup) continue;
								float target = tries[t];
								if (!followSpan(target, ownHalf, margin, kFirst, k1)) continue;
								//the line under way to this gap goes on as laid, a body on the line or beside the obstacle shifts from
								//here, else the shift is laid from the earliest along it is free from, a borrow no sooner than its
								//checks are done, and complete end before the obstacle
								const bool same = inBand && t == 0 && std::fabs(target - rs.lTarget) < 1.0f;
								float from = s, latest = s;
								if (same) from = latest = s;
								else if (!(std::fabs(target - l) <= kTrackSlack || obS0 <= nose)) {
									from = !ownHalf && rs.mode != Mode::Borrow ? s + ahead : s;
									//a tight gap is entered straight, so its shift is complete end before it. a roomy one is judged sample by sample
									latest = obS0 - lag - ride.front - end * (std::min)(1.0f, std::fabs(target - l) / w) - (pass ? ShiftRunMin(target - l, length, ride.kind, w) : 0.0f);
								}
								float start = from, run = 0;
								bool free = false, cutting = false;
								if (ride.id == gDebugRide) std::fprintf(stderr, "    cand %s pass %d target %.0f from %.0f latest %.0f same %d onShift %d\n", ownHalf ? "half" : "full", pass, target, from, latest, same ? 1 : 0, onShift ? 1 : 0);
								//a deferred start waits for the shift under way to complete, its line is not cut mid way, unless no start past
								//it is in time: the line then cuts the shift where it must begin
								for (int attempt = 0; attempt < 2 && !free; ++attempt) {
									cutting = attempt == 1;
									if (cutting && !(onShift && !same)) break;
									for (start = from; start <= latest + .5f && !free; start += step) {
										if (!cutting && !same && onShift && start > s + .5f && insideShift(start)) continue;
										float runs[2] = {0, 0};
										const uint32_t tries = same ? 1u : runsFor(target - baseAt(start, start), start, pass == 1, runs);
										if (ride.id == gDebugRide && start == from) std::fprintf(stderr, "      start %.0f tries %u runs %.0f %.0f\n", start, tries, runs[0], runs[1]);
										for (uint32_t r = 0; r < tries && !free; ++r) {
											run = runs[r];
											free = true;
											for (uint32_t k = 1; k <= kSpanEnd && free; ++k) {
												//the body here: the line taken over the kernel's spread, the span's band following carried with it,
												//judged only where that spread reaches into the shift, the line held till then was judged when laid
												float want = 0;
												bool shifting = same;
												const uint32_t jLo = kFirst > lagSamples ? kFirst - lagSamples : 0, jHi = kSpanEnd > lagSamples ? kSpanEnd - lagSamples : 0;
												for (int i = 0; i < 5; ++i) {
													const float u = kernel[i];
													const float at = sm[k].ownS + u * kernelScale;
													const float base = baseAt(at, same ? kFar : start);
													float wi = same || at < start ? base : base + (target - base) * Smooth((at - start) / (std::max)(1.0f, run));
													shifting = shifting || at >= start;
													if (k >= kFirst && kSpanEnd > lagSamples) {
														const float j = Clamp(float(k) + u * kernelScale / step, float(jLo), float(jHi));
														wi += span[uint32_t(j + .5f)] - target;
													}
													want += wi;
												}
												want *= .2f;
												want += cutAtSpeed(sm[k].ownS, passPace);
												if (!shifting) continue;
												Bands b = bandsAt(k);
												//keeping right on the way there is the path's own business, beside the obstacle it is the line's
												if (ownHalf && k >= kFirst && k <= k1) b.Subtract(-kFar, sm[k].divider + kCentreKeep);
												const float m = margin;
												if (b.Holding(want - m + kFitSlop, want + m - kFitSlop)) continue;
												free = false;
												if (ride.id == gDebugRide && (start + step > latest + .5f || start == from) && r + 1 == tries) {
													std::fprintf(stderr, "    line %s pass %d to %.0f from %.0f (latest %.0f) fails at k %u ownS %.0f want %.0f bands:", ownHalf ? "half" : "full", pass, target, start, latest, k, sm[k].ownS, want);
													for (uint32_t q = 0; q < b.count; ++q) std::fprintf(stderr, " [%.0f %.0f]", b.at[q].lo, b.at[q].hi);
													std::fprintf(stderr, "\n");
												}
											}
										}
										if (free) break;
									}
								}
								//a line with no start yet: the yield keeps room for the one needing the least shift
								if (!free) {
									if (!found || std::fabs(target - l) < std::fabs(to - l)) {
										to = target;
										tight = pass == 1;
										found = true;
									}
									continue;
								}
								if (ride.id == gDebugRide) std::fprintf(stderr, "    line %s pass %d to %.0f ok from %.0f run %.0f%s (cand %u of %u try %u, kFirst %u)\n", ownHalf ? "half" : "full", pass, target, start, run, cutting ? " cutting" : "", i, n, t, kFirst);
								to = target;
								tight = pass == 1;
								room = true;
								when = start;
								runOut = run;
								cut = cutting;
								return true;
							}
						}
					}
					return found;
				};
				float nudgeTo = 0, borrowTo = 0, nudgeWhen = s, borrowWhen = s, nudgeRun = 0, borrowRun = 0;
				bool nudgeTight = false, borrowTight = false, nudgeRoom = false, borrowRoom = false, nudgeCut = false, borrowCut = false;
				bool nudge = line(true, nudgeTo, nudgeTight, nudgeRoom, nudgeWhen, nudgeRun, nudgeCut);
				//across the centre: a band anywhere the body fits, the way clear of oncoming traffic or the stretch mine to enter
				bool fits = line(false, borrowTo, borrowTight, borrowRoom, borrowWhen, borrowRun, borrowCut);
				//the line the ride would take, whether or not it has the room for it yet, is what a yield keeps room for
				const bool anyLine = nudge || fits;
				//none past a static is laid at this relief: the line the statics leave at full relief is the one frustration opens, so a
				//yield with no line yet keeps room for that one. with no such line, or one no start is free for from the room it asks,
				//the road is shut to this body unless a way is plotted round
				float fullTo = 0;
				bool fullTight = false, fullLine = false, fullRoom = false, fullJudged = false;
				if (!(nudge && nudgeRoom) && !(fits && borrowRoom) && !obBody && blockers) {
					const float shrink = Relief(1).shrink;
					bkFull.resize(samples);
					for (uint32_t k = 0; k < samples; ++k) OwnFreeBands(road, blockers, sm[k].along, d, kVergeRoom, bkFull[k], reach, shrink);
					bandSet = &bkFull;
					float when = s, run = 0, to = 0;
					bool tight = false, cut = false;
					for (int half = 1; half >= 0 && !fullRoom; --half) {
						if (!line(half == 1, to, tight, fullRoom, when, run, cut) || (fullLine && !fullRoom)) continue;
						fullLine = true;
						fullTo = to;
						fullTight = tight;
					}
					bandSet = &bk;
					fullJudged = true;
				}
				const bool lineNudge = nudge && (nudgeRoom || !borrowRoom);
				const float lineTo = !anyLine ? fullTo : lineNudge ? nudgeTo
					: fits                                         ? borrowTo
																   : nudgeTo;
				const bool lineTight = !anyLine ? fullTight : lineNudge ? nudgeTight
					: fits                                              ? borrowTight
																		: nudgeTight;
				nudge = nudge && nudgeRoom;
				fits = fits && borrowRoom;
				//the room is wanted for the line it would take, a line no start reaches yet included: standing short of it the ride backs.
				//it is the room that line's latest start asks for, the body trailing the line by its lag. with no line at all there is none
				//the room is kept where it was first judged while the same thing is yielded to: a stop point that crept forward with the
				//body's drift would walk it up to the thing at walking pace until no line could be laid
				const float yieldRoom = anyLine || fullLine ? lag + ShiftRunMin(lineTo - l, length, ride.kind, w) + (!lineTight ? kShiftEndRoomy : kShiftEndLengths) * length * (std::min)(1.0f, std::fabs(lineTo - l) / w) : 0.0f;
				rs.yieldRoom = rs.mode == Mode::Yield && rs.blockerRef == obRef ? (std::max)(rs.yieldRoom, yieldRoom) : yieldRoom;
				//with the room its line asks for every start of the line is judged, none free is a line the body cannot take. without that
				//room the line is unjudged
				const bool roomy = obS0 - ride.front - s >= rs.yieldRoom - kBrush;
				const bool undrivable = fullJudged && (!fullLine || (!fullRoom && roomy));
				const bool unjudged = fullJudged && fullLine && !fullRoom && !roomy;
				//the way across the centre is clear when the stretch is mine to enter, else when every oncoming ride is further away
				//in time than my pass by the safety factor
				auto oncomingClear = [&]() {
					if (section && !insideSection) return mayEnter;
					bool clear = true;
					float passLength = (obS1 - s) + length + kStandoff;
					float passTime = passLength / kUnitsPerMetre / (std::max)(1.0f, (std::min)(v, kBorrowSpeed));
					for (const Other& o : others) {
						if (!o.oncoming || o.s0 < nose) continue;
						float closing = (std::max)(0.5f, -o.speed);
						float arrival = (o.s0 - (obS1 + length)) / kUnitsPerMetre / closing;
						if (arrival < kOncomingFactor * passTime) clear = false;
					}
					return clear;
				};
				bool clearWay = true;
				if (fits && !nudge) clearWay = oncomingClear();
				//no single across holds from a start in time: a way is plotted through the free space, bending as it must past
				//everything ahead, stood rides included, and laid as the shifts it takes
				bool planned = false, oncomingHolds = false;
				uint32_t shutOn = 0;
				if (!nudge && !fits) {
					static thread_local std::vector<Blocker> plotBlockers;
					plotBlockers.clear();
					if (blockers) plotBlockers = *blockers;
					for (const Other& o : others) {
						if (!Standing(*o.body) || o.s1 < s - ride.rear || o.s0 > s + decideReach) continue;
						Blocker b;
						const float a = Forward(road, d, o.s0), c = Forward(road, d, o.s1);
						b.begin = (std::min)(a, c) - kBodyGap;
						b.end = (std::max)(a, c) + kBodyGap;
						const float lo = o.l - o.w - kBodyGap, hi = o.l + o.w + kBodyGap;
						b.low = d ? -hi : lo;
						b.high = d ? -lo : hi;
						b.ref = o.body->ride->id;
						b.kind = BlockerKind::Vehicle;
						plotBlockers.push_back(b);
					}
					//the way plotted is the line steered to, the body kept clear running off it by the pursuit's cut at the pass's pace,
					//the cut every check of the line adds. where nothing is in the way it holds my lane
					Path way;
					const float toOwn = (std::min)(road.length, s + decideReach);
					static thread_local std::vector<float> plotCut, plotLane;
					const uint32_t guided = uint32_t((toOwn - (s - ride.rear)) / step) + 2;
					plotCut.resize(guided);
					plotLane.resize(guided);
					for (uint32_t k = 0; k < guided; ++k) {
						plotCut[k] = OwnAcross(d, cutAtSpeed(s - ride.rear + k * step, passPace));
						plotLane[k] = OwnAcross(d, laneAt(s - ride.rear + k * step));
					}
					const Guide guide{s - ride.rear, step, plotCut.data(), plotLane.data(), guided};
					Plot(road, plotBlockers, d, ws, ride.front, ride.rear, s - ride.rear, toOwn, s, way, nullptr, rs.frustration, ride.across, &guide);
					auto wayAt = [&](float own) {
						return OwnAcross(d, Lateral(road, d, ws, way, own));
					};
					const bool open = !way.lateral.empty() && way.closed >= obS1 + length;
					bool borrows = false;
					for (const Span& b : way.borrowed) {
						const float b0 = Own(road, d, b.begin), b1 = Own(road, d, b.end);
						if ((std::max)(b0, b1) >= s && (std::min)(b0, b1) <= obS1 + length) borrows = true;
					}
					const bool wayClear = !borrows || oncomingClear();
					oncomingHolds = open && !wayClear;
					if (open && wayClear) {
						//the way laid as the shifts it takes: each stretch it moves one way across, from where it leaves the across it held
						//to where it comes to the next, up to where it is back on my lane for good
						const float wayEnd = (std::min)(toOwn, way.from + float(way.lateral.size() - 1) * way.step);
						float returnAt = s;
						for (float o = wayEnd; o > s; o -= step)
							if (std::fabs(wayAt(o) - laneAt(o)) >= kTrackSlack) {
								returnAt = (std::min)(wayEnd, o + step);
								break;
							}
						float knotFrom[kShiftSegments] = {}, knotRun[kShiftSegments] = {}, knotTo[kShiftSegments] = {};
						uint32_t knots = 0;
						float base = l, leave = s, ext = l, reach = s, held = s;
						int sense = 0;
						auto knot = [&] {
							if (knots == kShiftSegments || std::fabs(ext - base) < kBrush) return;
							knotFrom[knots] = leave;
							knotRun[knots] = (std::max)(step, reach - leave);
							knotTo[knots++] = ext;
						};
						for (float o = s + step; o < returnAt + step * .5f; o += step) {
							const float at = (std::min)(o, returnAt), x = wayAt(at);
							if (!sense) {
								if (std::fabs(x - base) < kBrush) leave = at;
								else {
									sense = x > base ? 1 : -1;
									ext = x;
									reach = held = at;
								}
							} else if ((x - ext) * float(sense) > 0) {
								if ((x - ext) * float(sense) >= 1) reach = at;
								ext = x;
								held = at;
							} else if ((ext - x) * float(sense) < kBrush) held = at;
							else {
								knot();
								base = ext;
								leave = held;
								sense = -sense;
								ext = x;
								reach = held = at;
							}
						}
						if (sense) knot();
						//the body trails its line by the lag, so each shift is laid as much as a lag before the way's, no sooner than the
						//shift before it ends, as far as the line laid stays clear of everything stood on the way
						auto knotLine = [&](float at) {
							float at0 = l;
							for (uint32_t i = 0; i < knots; ++i) {
								if (at < knotFrom[i]) break;
								const float prev = i ? knotTo[i - 1] : l;
								at0 = prev + (knotTo[i] - prev) * Smooth((at - knotFrom[i]) / knotRun[i]);
							}
							return at0;
						};
						auto knotClear = [&](float from, float to) {
							for (float at = (std::max)(s, from); at <= to; at += step) {
								const float line = knotLine(at) + cutAtSpeed(at, passPace);
								for (const Block& x : blocks)
									if (at >= x.s0 - ride.front && at <= x.s1 + ride.rear && x.lo < line + ws - kBrush && x.hi > line - ws + kBrush) return false;
								for (const Other& o : others)
									if (Standing(*o.body) && at >= o.s0 - ride.front && at <= o.s1 + ride.rear && Beside(line, w, o.l, o.w, kBodyGap)) return false;
							}
							return true;
						};
						for (uint32_t i = 0; i < knots; ++i) {
							const float laid = knotFrom[i], earliest = (std::max)(s, i ? knotFrom[i - 1] + knotRun[i - 1] : s);
							for (float early = (std::min)(lag, laid - earliest); early >= step * .5f; early -= step) {
								knotFrom[i] = laid - early;
								if (knotClear(knotFrom[i] - ride.rear, laid + knotRun[i] + ride.front)) break;
								knotFrom[i] = laid;
							}
						}
						const float mid = (obS0 + obS1) * .5f;
						Bands bk1 = bandsAt(uint32_t(Clamp((mid - s) / step, 0, float(samples - 1))));
						float fitted = wayAt(mid) + cutAtSpeed(mid, passPace);
						const Band* f = bk1.Fit(fitted, ws, fitted);
						const bool tight = !f || f->hi - f->lo < 2 * (ws + kTrackSlack);
						//a way the lock cannot follow in the along it has is no way: its first shift from where the body stands no steeper
						//than the way's own slope, which the plot widens only for a body too near what it must go round. that run is the room
						//the yield keeps and the ladder backs for
						const float firstRun = knots ? std::fabs(knotTo[0] - l) / kSlope : 0.0f;
						const bool feasible = knots && !(knotFrom[0] <= s + step * .5f && knotRun[0] + step < firstRun);
						if (feasible) {
							rs.shiftLaid = true;
							rs.shiftStart = l;
							rs.shiftFromLane = false;
							rs.segments = 0;
							for (uint32_t i = 0; i < knots; ++i) lay(knotTo[i], knotFrom[i], tight && std::fabs(knotTo[i] - laneAt(knotFrom[i] + knotRun[i])) >= kTrackSlack, knotRun[i]);
							rs.lTarget = rs.segments ? rs.segTo[rs.segments - 1] : l;
							rs.mode = borrows ? Mode::Borrow : Mode::Nudge;
							rs.safe = 0;
							planned = true;
						} else if (knots) rs.yieldRoom = firstRun;
						else {
							//a way that keeps to my lane throughout: the lane is the line past it
							rs.shiftLaid = false;
							rs.mode = Mode::Follow;
							planned = true;
						}
						if (ride.id == gDebugRide) {
							std::fprintf(stderr, "  planned t %.2f s %.0f l %.0f back on the lane at %.0f borrows %d tight %d feasible %d closed %.0f knots", state.clock, s, l, returnAt, borrows ? 1 : 0, tight ? 1 : 0, feasible ? 1 : 0, way.closed);
							for (uint32_t i = 0; i < knots; ++i) std::fprintf(stderr, " {%.0f +%.0f -> %.0f}", knotFrom[i], knotRun[i], knotTo[i]);
							std::fprintf(stderr, "\n");
						}
					} else if (ride.id == gDebugRide)
						std::fprintf(stderr, "  planned t %.2f s %.0f no way: open %d borrows %d closed %.0f ref %u\n", state.clock, s, open ? 1 : 0, borrows ? 1 : 0, way.closed, way.closedRef);
					//with no line it can take even at full relief, the statics alone plotted round at full relief from any across, as
					//backing for room would leave it: no way there either and nothing that will move or wait opens the road to this body.
					//a line unjudged for want of room stays shut while that plot still finds no way, a road grown since opens it
					if (!planned && (undrivable || (unjudged && rs.shutOn == obRef))) {
						Path whole;
						Plot(road, *blockers, d, ws, ride.front, ride.rear, s - ride.rear, toOwn, s, whole, nullptr, 1.0f, kFar, &guide);
						if (whole.lateral.empty() || whole.closed < obS1 + length) shutOn = obRef;
					}
				}
				rs.shutOn = shutOn;
				if (ride.id == gDebugRide) {
					std::fprintf(stderr, "  decide t %.2f s %.0f l %.0f obstacle %u own %.0f..%.0f across %.0f..%.0f samples %u..%u nudge %d to %.0f tight %d fits %d to %.0f tight %d clear %d v %.1f section %u enter %d\n",
						state.clock, s, l, obRef, obS0, obS1, obLo, obHi, k0, k1, nudge ? 1 : 0, nudgeTo, nudgeTight ? 1 : 0, fits ? 1 : 0, borrowTo, borrowTight ? 1 : 0, clearWay ? 1 : 0, v, section ? section->id : 0, mayEnter ? 1 : 0);
					for (uint32_t k = k0; k <= k1 && k < k0 + 4; ++k) {
						Bands b = bandsAt(k);
						std::fprintf(stderr, "    k %u ownS %.0f lane %.0f bands:", k, sm[k].ownS, sm[k].lane);
						for (uint32_t i = 0; i < b.count; ++i) std::fprintf(stderr, " [%.0f %.0f]", b.at[i].lo, b.at[i].hi);
						std::fprintf(stderr, "\n");
					}
				}
				//a line under way is kept while a line holds from it, the other side is not swerved to for being nearer my lane.
				//the mode names the side the line is on
				//the nudge and the full line into the same gap are one line, the nudge's start is the sooner
				const bool sameGap = nudge && fits && std::fabs(nudgeTo - borrowTo) < 2 * w;
				const float obDivider = sm[uint32_t(Clamp((obS0 - s) / step, 0, float(samples - 1)))].divider;
				//keeping right: a borrow under way gives way to a line on my own half as soon as one holds
				const bool keepLine = onShift && fits && clearWay && !sameGap && !(nudge && borrowTo - w < obDivider + kCentreKeep);
				//a line under way past the obstacle that still holds over the span is kept as laid: judged afresh from where the
				//body stands mid shift it would lose to the other side and be laid again the decision after, and the body never moves
				bool keepLaid = false;
				if (onShift && rs.segments && (rs.mode == Mode::Nudge || rs.mode == Mode::Borrow) && !(nudge && rs.mode == Mode::Borrow && !sameGap)) {
					keepLaid = true;
					const float margin = ws + (rs.tight ? 0.0f : kTrackSlack);
					for (uint32_t k = k0; k <= k1 && keepLaid; ++k) {
						const float want = lineAt(sm[k].ownS) + lineCut(sm[k].ownS);
						keepLaid = bandsAt(k).Holding(want - margin + kFitSlop, want + margin - kFitSlop) != nullptr;
					}
					//a body on the line within the span, moving or stood, ends it: the bands hold only those stood a while
					for (const Other& o : others) {
						if (!keepLaid || o.s1 < s || o.s0 > obS1 + length) continue;
						for (float at = (std::max)(o.s0, s); at <= o.s1 + step && keepLaid; at += step) keepLaid = !Beside(lineAt(at) + lineCut(at), w, o.l, o.w, kBodyGap);
					}
					if (keepLaid && rs.mode == Mode::Borrow && !oncomingClear()) keepLaid = false;
				}
				if (planned || keepLaid) {
				} else if (nudge && !keepLine) {
					rs.mode = Mode::Nudge;
					rs.lTarget = nudgeTo;
					lay(nudgeTo, nudgeWhen, nudgeTight, nudgeRun, nudgeCut);
					rs.safe = 0;
				} else if (keepLine || (fits && clearWay && v <= kBorrowSpeed + .5f)) {
					if (++rs.safe >= kBorrowChecks || keepLine || rs.mode == Mode::Borrow) {
						rs.mode = borrowTo - w < obDivider + kCentreKeep ? Mode::Borrow : Mode::Nudge;
						rs.lTarget = borrowTo;
						lay(borrowTo, borrowWhen, borrowTight, borrowRun, borrowCut);
					} else if (!onShift) rs.mode = Mode::Yield;
				} else {
					rs.safe = 0;
					//a nudge or borrow under way is kept a moment before it is dropped
					if (!((rs.mode == Mode::Nudge || rs.mode == Mode::Borrow) && state.clock - rs.modeSince < kModeHold)) rs.mode = Mode::Yield;
				}
				rs.noLine = !obBody && !nudge && !fits && !planned && !keepLaid && !oncomingHolds;
				rs.blockerRef = obRef;
			}
			if (holdAt < kFar && rs.mode == Mode::Follow) rs.mode = Mode::Hold;
			if (holdAt == kFar && rs.mode == Mode::Hold) rs.mode = Mode::Follow;
			if (rs.mode != was) rs.modeSince = state.clock;
		}
		rs.section = section ? section->id : 0;

		//the retreat: both ways inside the stretch and I am the one to back out to my hold point. one stood past its hold point
		//and short of the stretch waits where it stands, the road there is two wide and the other way passes it
		bool retreating = false;
		if (rs.recovery == Recovery::None && section) {
			//one under way runs on to its hold point, the stretch's edge under the nose does not re judge it every frame
			if (rs.retreatTo < kFar) retreating = nose > rs.retreatTo;
			else if (insideSection && section->conflict && section->retreat == ride.id && section->road == ride.road) {
				rs.retreatTo = Own(road, d, section->hold[d]);
				retreating = nose > rs.retreatTo;
				rs.retreatFor = 0;
				rs.retreatFrom = s;
			}
			//one that has not moved the body in its time has something unseen behind it, the other body backs instead
			if (retreating) {
				if (rs.retreatFrom - s >= kReverseRan) {
					rs.retreatFrom = s;
					rs.retreatFor = 0;
				}
				rs.retreatFor += dt;
				if (rs.retreatFor >= kReverseStall) {
					retreating = false;
					rs.retreatFailed = true;
				}
			}
		}
		if (!retreating) rs.retreatTo = kFar;
		//a failed retreat is forgotten once the stretch is no longer in conflict
		if (rs.retreatFailed && !(section && section->conflict)) rs.retreatFailed = false;

		//the path: a shift line from where the mode's across was taken to where the shift is complete, laid once at the jerk the
		//speed then allowed so the pursuit has a line to close on, never steeper than the slope a ride steers, and inside the
		//free bands at every sample. following, the line is the lane itself
		const bool shiftMode = rs.mode == Mode::Nudge || rs.mode == Mode::Borrow;
		//a line stood on mid shift is laid again from here, at the run standing allows. a shift passing something the lane runs
		//into keeps the shifts queued behind it, any other collapses to the line's end, so a body stood in a queue comes back
		//to its lane rather than standing in the other way's
		if (rs.shiftLaid && rs.segments && std::fabs(v) < kStillSpeed && s > rs.segFrom[0] + 1 && s < rs.segFrom[0] + rs.segRun[0] && rs.segTo[0] != rs.shiftStart) {
			const bool passing = laneMeets(rs.segFrom[0] + rs.segRun[0] + ride.front);
			const uint8_t rest = passing ? rs.segments - 1 : 0;
			const float first = passing ? rs.segTo[0] : rs.lTarget;
			const bool firstTight = passing ? rs.segTight[0] : rs.tight;
			float from[kShiftSegments], run[kShiftSegments], to[kShiftSegments];
			bool tight[kShiftSegments];
			for (uint8_t i = 0; i < rest; ++i) {
				from[i] = rs.segFrom[i + 1];
				run[i] = rs.segRun[i + 1];
				to[i] = rs.segTo[i + 1];
				tight[i] = rs.segTight[i + 1];
			}
			rs.shiftLaid = false;
			lay(first, s, firstTight, 0);
			for (uint8_t i = 0; i < rest; ++i) lay(to[i], from[i], tight[i], run[i]);
		}
		if (shiftMode && !rs.shiftLaid) lay(rs.lTarget, s, rs.tight, 0);
		//following is the lane itself, the line laid is done with. a yield or a hold keeps its line and stands on it
		if (rs.mode == Mode::Follow || rs.mode == Mode::Recover) rs.shiftLaid = false;
		static thread_local std::vector<float> path;
		path.resize(samples);
		for (uint32_t k = 0; k < samples; ++k) {
			//the line: the shift laid, the lane when following, else where the body stands
			float want = rs.shiftLaid ? lineAt(sm[k].ownS) : rs.mode == Mode::Follow ? sm[k].lane
																					 : l;
			//from where the body stands the path closes on its line over kConverge, so a lag is corrected without a kink
			float startOfLine = rs.shiftLaid ? lineAt(s) : rs.mode == Mode::Follow ? laneAt(s)
																				   : l;
			want += (l - startOfLine) * (1 - Smooth(k * step / (std::max)(kConverge, std::fabs(v) * kUnitsPerMetre)));
			Bands b = bandsAt(k);
			//keeping right shapes a path whose line is in my half, a line across the centre is a borrow whatever the mode calls it
			if (rs.mode != Mode::Borrow && want - w >= sm[k].divider + kCentreKeep) b.Subtract(-kFar, sm[k].divider + kCentreKeep);
			if (rs.mode != Mode::Borrow && rs.mode != Mode::Nudge) b.Subtract((std::max)(sm[k].kerb - kEdgeKeep, sm[k].lane + w), kFar);
			float c = want;
			if (!b.Fit(want, ws, c)) c = want;
			//the path starts where the body is and bends from there, never steeper than a ride steers
			if (k) c = Clamp(c, path[k - 1] - slope * step, path[k - 1] + slope * step);
			else c = l;
			path[k] = c;
		}
		auto pathAt = [&](float ownS) {
			float k = Clamp((ownS - s) / step, 0, float(samples - 1));
			uint32_t i = (std::min)(uint32_t(k), samples - 1), j = (std::min)(i + 1, samples - 1);
			return path[i] + (path[j] - path[i]) * (k - float(i));
		};
		//own along is centreline distance, the body runs at an offset, so what it covers to a point ahead is shorter inside a
		//bend and longer outside it by the offset times the turn: the distance the brakes and gaps are judged by
		static thread_local std::vector<float> arcLen;
		arcLen.resize(samples);
		arcLen[0] = 0;
		for (uint32_t k = 1; k < samples; ++k) {
			const float turn = std::remainder(sm[k].heading - sm[k - 1].heading, 2 * kPi);
			const float lat = Clamp((path[k - 1] + path[k]) * .5f, -kArcOffsetMax, kArcOffsetMax);
			arcLen[k] = arcLen[k - 1] + (std::max)(kArcMinShare * step, step - lat * turn);
		}
		auto arc = [&](float ownS) {
			const float span = (samples - 1) * step;
			const float k = Clamp((ownS - s) / step, 0, float(samples - 1));
			const uint32_t i = (std::min)(uint32_t(k), samples - 1), j = (std::min)(i + 1, samples - 1);
			const float base = arcLen[i] + (arcLen[j] - arcLen[i]) * (k - float(i));
			return ownS - s > span ? base + (ownS - s - span) : base;
		};
		auto ahead = [&](float ownS) {
			return arc((std::max)(ownS, nose)) - arc(nose);
		};
		plan.line = lineAt(s);
		plan.profileStep = 100;
		for (uint32_t k = 0; k < kProfile; ++k) plan.lateral[k] = pathAt(s + k * plan.profileStep) * (d ? -1.0f : 1.0f);
		plan.borrowing = false;
		for (uint32_t k = 0; k < samples && !plan.borrowing; ++k) plan.borrowing = path[k] - w < sm[k].divider;

		//what I follow: the nearest thing on my path ahead
		Thing lead;
		auto consider = [&](Thing t) {
			if (t.gap < lead.gap) lead = t;
		};
		for (const Other& o : others) {
			if (o.s1 < nose - length || o.s0 - nose > kLeaderReach) continue;
			if (o.s0 < s) continue; //beside or behind me
			bool meets = false;
			for (float at = (std::max)(o.s0, nose); at <= o.s1 + step && !meets; at += step) meets = Beside(pathAt(at - ride.front), w, o.l, o.w, kBodyGap);
			if (!meets) continue;
			Thing t;
			t.what = Thing::Body_;
			//a leader backing for room keeps the room it makes: I stand where I am
			t.distance = ahead(o.s0);
			//a leader backing for room keeps the room it makes: within its reverse's reach I stand where I am
			t.gap = o.backing && t.distance < kRoomBehind + kReverseShort ? 0.0f : t.distance;
			t.lead = o.speed;
			t.id = o.body->ride->id;
			t.body = o.body;
			t.oncoming = o.oncoming;
			consider(t);
		}
		bool offLine = false;
		for (const Block& x : blocks) {
			if (x.s1 < nose || x.s0 - nose > kLeaderReach) continue;
			//a piece the nose is already past the start of cannot be stopped short of: it binds only where the line ahead
			//still meets it. the body off its line toward a piece the line clears is not stopped, it creeps onto the line
			//and the sweep is its net
			bool meets = false, strays = false;
			for (float at = x.s0 < nose ? nose + step : x.s0; at <= x.s1 + step && !meets; at += step) {
				const float p = pathAt(at - ride.front) + cutAt(at - ride.front), q = lineAt(at - ride.front) + lineCut(at - ride.front);
				meets = x.lo < q + ws - kBrush && x.hi > q - ws + kBrush;
				strays = strays || (x.lo < p + ws - kBrush && x.hi > p - ws + kBrush);
			}
			if (!meets) {
				offLine = offLine || strays;
				continue;
			}
			Thing t;
			t.what = Thing::Blocker_;
			t.gap = t.distance = ahead(x.s0);
			t.id = x.b->ref;
			consider(t);
		}
		if (holdAt < kFar) {
			Thing t;
			t.what = Thing::Hold_;
			t.gap = ahead(holdAt);
			t.id = section->id;
			consider(t);
		}
		{
			Thing t;
			t.what = Thing::End_;
			t.gap = ahead(road.length);
			consider(t);
		}
		//a yield stops short of the obstacle with the room to lay a shift from rest and finish it a length before it
		if (rs.mode == Mode::Yield && obstacle) {
			Thing t;
			t.what = obBody ? Thing::Body_ : Thing::Blocker_;
			//with the room already gone the yield stops within a standing gap of the obstacle, the ladder backs for the room
			const float obAhead = arc(obS0) - arc(nose);
			t.gap = (std::max)(obAhead - rs.yieldRoom - kYieldLengths * length, (std::min)(obAhead, kIdmS0));
			t.distance = obAhead;
			t.id = obRef;
			t.body = obBody ? obBody->body : nullptr;
			t.oncoming = obBody && obBody->oncoming;
			t.lead = obBody ? obBody->speed : 0.0f;
			consider(t);
		}

		//the speed I may do: cruise, the limits and bends ahead reachable at the brakes, less on a climb
		float v0 = (std::max)(0.0f, ride.cruise);
		if (offLine) v0 = (std::min)(v0, kCreep);
		const uint32_t chord = uint32_t(kCurveChord / step);
		for (uint32_t k = 1; k < samples; ++k) {
			float metres = arcLen[k] / kUnitsPerMetre;
			float cap = sm[k].limit;
			uint32_t a = k > chord / 2 ? k - chord / 2 : 0, b = (std::min)(samples - 1, k + chord / 2);
			float turn = b > a ? std::fabs(std::remainder(sm[b].heading - sm[a].heading, 2 * kPi)) : 0.0f;
			if (turn > 1e-3f) {
				const float radius = (b - a) * step / turn;
				cap = (std::min)(cap, std::sqrt(kBendGrip * (ride.lateralAccel > 0 ? ride.lateralAccel : kLateralAccel) * radius / kUnitsPerMetre));
			}
			v0 = (std::min)(v0, std::sqrt(cap * cap + 2 * braking * .5f * metres));
		}
		float grade = Grade(road, ride.along) * (d ? -1.0f : 1.0f);
		float accel = (std::max)(.3f, ride.accel - (grade > 0 ? 9.81f * std::sin(std::atan(grade)) : 0.0f));
		if (grade > 0) v0 *= (std::max)(.4f, 1 - grade);
		if (!ride.onRoad) v0 = (std::min)(v0, kRejoinPace);
		if (rs.mode == Mode::Borrow || plan.borrowing) v0 = (std::min)(v0, kBorrowSpeed);
		//a line past a static is taken at borrow pace beside it, the cut its candidates were judged at, and a tight one is crept
		//there, with the thing it passes within a length ahead or beside the body
		if (rs.shiftLaid && obstacle && obS0 - length < nose && obS1 + length > s) v0 = (std::min)(v0, rs.tight ? kCreep : kBorrowSpeed);
		//a pass beside another body keeps lateral room for the tracking miss at speed, else it is taken that much slower
		for (const Other& o : others) {
			if (o.s1 < s - ride.rear || o.s0 > s + horizon) continue;
			const float at = Clamp((o.s0 + o.s1) * .5f, s, s + horizon);
			//the body is where it stands as much as on its line until it has had the along to close on the line
			const float mine = at - s < (std::max)(lag, std::fabs(lineAt(at) - l) / kPathSlope) ? (std::min)(std::fabs(lineAt(at) + lineCut(at) - o.l), std::fabs(l - o.l)) : std::fabs(lineAt(at) + lineCut(at) - o.l);
			const float spare = mine - (w + o.w) - kBodyGap;
			if (spare < 0) continue;
			if (spare < kPassSlack * v0) v0 = (std::max)(kCreep, spare / kPassSlack);
		}
		const float able = v0;

		float freeAccel = Idm(kFar, v, v, kIdmS0, v0, accel, braking);
		float a = freeAccel;
		if (lead.what != Thing::None) {
			//behind a ride stood yielding, wedged or needing room, the room for it to back is kept
			const bool leaderNeedsRoom = lead.what == Thing::Body_ && lead.body && Standing(*lead.body)
				&& (lead.body->state->mode == Mode::Yield || lead.body->state->wedgedOn || lead.body->state->needsRoom);
			float s0 = lead.what == Thing::Body_ ? kIdmS0 + (leaderNeedsRoom ? kRoomBehind : 0.0f) : kIdmS0 * .5f;
			a = (std::min)(a, Idm(lead.gap, v, lead.what == Thing::Body_ ? lead.lead : 0.0f, s0, v0, accel, braking));
		}
		bool binding = a < freeAccel - kInteraction * accel;
		//arrived: stood within the standing gap it keeps from the road's end, and a little slack
		bool arrived = road.length - nose <= kIdmS0 * .5f + kArrival && std::fabs(v) < kArrivedSpeed;
		plan.wait = Wait::None;
		plan.blocker = 0;
		plan.gap = kFar;
		plan.stop = kFar;
		plan.section = rs.section;
		if (binding) {
			plan.gap = lead.gap;
			plan.blocker = lead.id;
			switch (lead.what) {
				case Thing::Body_: plan.wait = Wait::Leader; break;
				case Thing::Blocker_:
					plan.wait = Wait::Closed;
					plan.stop = lead.gap - kIdmS0 * .5f + kStandoff;
					break;
				case Thing::Hold_:
					plan.wait = Wait::Oncoming;
					plan.stop = lead.gap + kStandoff;
					break;
				case Thing::End_:
					plan.wait = Wait::Arrived;
					plan.stop = lead.gap + kStandoff;
					break;
				default: break;
			}
		}
		if (arrived) {
			plan.wait = Wait::Arrived;
			a = (std::min)(a, 0.0f);
		}
		const bool givingWay = ride.givingWay && !arrived;
		if (givingWay && (plan.wait == Wait::None || plan.wait == Wait::Leader)) {
			plan.wait = Wait::Person;
			plan.blocker = ride.givingWay;
		}
		if (ride.id == gDebugRide && binding && std::fabs(v) < kStillSpeed && (int(state.clock * 2) & 1) == 0 && int(state.clock * 60) % 30 == 0)
			std::fprintf(stderr, "  bound t %.2f what %d id %u gap %.0f lead %.1f path0 %.0f path1 %.0f path2 %.0f path4 %.0f l %.0f w %.0f mode %s\n", state.clock, int(lead.what), lead.id,
				lead.gap, lead.lead, path[0], path[(std::min)(1u, samples - 1)], path[(std::min)(2u, samples - 1)], path[(std::min)(4u, samples - 1)], l, w, Name(rs.mode));
		plan.mode = rs.mode;
		//the drive feeds the asked acceleration forward against what the engine can give, so on a climb it carries the
		//gravity the following model left out
		plan.accel = a + (grade > 0 ? 9.81f * std::sin(std::atan(grade)) : 0.0f);
		plan.grade = grade;
		plan.speed = arrived ? 0.0f : Clamp((std::max)(0.0f, v) + a * kPlanAhead, 0, v0);
		//a plan that says go says at least walking pace, the drive holds anything slower as a stop
		if (!arrived && a > 0 && plan.speed < kMoveSpeed) plan.speed = (std::min)(v0, kMoveSpeed);

		//patience and recovery
		Stood st;
		st.kind = ride.kind;
		st.mayTurn = ride.mayTurn;
		st.wants = able > kMoveSpeed && !arrived && !yieldOn;
		st.stoodStill = std::fabs(v) < kStillSpeed;
		st.leaderMoving = binding && lead.what == Thing::Body_ && !lead.oncoming && std::fabs(lead.lead) >= kStaticSpeed;
		rs.holding = givingWay || (binding && (lead.what == Thing::Hold_ || (lead.what == Thing::Body_ && lead.body && !lead.oncoming && Standing(*lead.body) && lead.body->state->holding)));
		st.holding = rs.holding;
		//by the static itself: a yield's stop short of the room it keeps is not the static
		st.againstStatic = ride.blockedAhead || (binding && lead.what == Thing::Blocker_ && lead.distance < kIdmS0 + kStandoff);
		st.queued = binding && lead.what == Thing::Body_ && lead.body && !lead.oncoming && Standing(*lead.body);
		//wedged only on an oncoming or undriven ride, a driven one going its way is queued behind and one yielded to is let go
		if (binding && lead.what == Thing::Body_ && lead.body && Standing(*lead.body) && (lead.oncoming || !lead.body->ride->controlled)
			&& lead.gap < kIdmS0 + length && !(yieldOn && lead.id == rs.yieldTo)) st.wedgedOn = lead.id;
		rs.wedgedOn = st.wedgedOn;
		st.roomBehind = true;
		for (const Other& o : others) {
			if (o.s0 >= s || s - ride.rear - o.s1 > kRoomBehind) continue;
			if (Beside(l, w, o.l, o.w, kBodyGap + kReverseSwing)) st.roomBehind = false;
		}
		//a static the lanes know behind it within that room stops a reverse as a body does, its margin peeled back to the box
		if (st.stoodStill && st.roomBehind && blockers)
			for (const Blocker& b : *blockers) {
				const float b0 = d ? road.length - b.end : b.begin, b1 = d ? road.length - b.begin : b.end;
				const float lo = (d ? -b.high : b.low) + kMargin, hi = (d ? -b.low : b.high) - kMargin;
				if (b1 > s - ride.rear || s - ride.rear - b1 > kRoomBehind) continue;
				if (l - w + kBrush < hi && l + w - kBrush > lo) {
					st.roomBehind = false;
					break;
				}
			}
		rs.roomBehind = st.roomBehind;
		st.intruding = l - w < sm[0].divider;
		if (obstacle) {
			//shut where no band takes the body at any sample it overlaps the obstacle along
			uint32_t k0, k1;
			spanSamples(k0, k1);
			bool shut = false;
			for (uint32_t k = k0; k <= k1 && !shut; ++k) {
				if (sm[k].ownS < obS0 - ride.rear || sm[k].ownS > obS1 + ride.front) continue;
				Bands b = bandsAt(k);
				float c;
				shut = b.Fit(laneAt(obS0), ws, c) == nullptr;
			}
			st.bothHalvesShut = shut;
			//shut by the statics alone even with all the margin a held ride ever gives up, so nothing that will move is in the way,
			//no wait opens it and the road is closed to this body: no band beside it at some along, or none that joins into a line
			//or a plotted way past it, as the last decision on this obstacle found
			if (!obBody) {
				bool closed = rs.shutOn && rs.shutOn == obRef;
				for (uint32_t k = k0; k <= k1 && !closed; ++k) {
					if (sm[k].ownS < obS0 - ride.rear || sm[k].ownS > obS1 + ride.front) continue;
					Bands most;
					OwnFreeBands(road, blockers, sm[k].along, d, kVergeRoom, most, reach, Relief(1).shrink);
					float c;
					closed = most.Fit(laneAt(obS0), ws, c) == nullptr;
				}
				st.roadShut = closed;
				st.awaitingGround = closed && ride.groundPending;
				plan.shut = closed;
				plan.shutBegin = (std::min)(Forward(road, d, obS0), Forward(road, d, obS1));
				plan.shutEnd = (std::max)(Forward(road, d, obS0), Forward(road, d, obS1));
			}
		}
		//a yield stood too close to lay its shift backs for the room, as a ride wedged on another does, never on a road shut to it
		st.wantsRoom = rs.mode == Mode::Yield && obstacle && !st.bothHalvesShut && !st.roadShut && obS0 - ride.front - s < rs.yieldRoom;
		st.roomShort = st.wantsRoom ? rs.yieldRoom - (obS0 - ride.front - s) : 0.0f;
		st.mayAsk = ride.mayAsk;
		st.staticAhead = obstacle && !obBody;
		st.lineless = st.staticAhead && rs.noLine && rs.blockerRef == obRef;
		bool heldOnKnown = false;
		for (const Block& x : blocks) heldOnKnown = heldOnKnown || (ride.blockedAhead && ride.blockedOn && x.b->ref == ride.blockedOn);
		st.staticHeld = heldOnKnown || (binding && lead.what == Thing::Blocker_ && lead.distance < kIdmS0 + kStandoff);
		//two rides wedged on each other settle it once: the one across the centre backs, else the one with room behind, else
		//the lower id, and the other waits where it is
		bool waiter = false;
		if (st.wedgedOn && lead.body->state->wedgedOn == ride.id) {
			//the one that still can back does, else the one across the centre, else the lower id
			const bool iIntrude = l - w<sm[0].divider, theyIntrude = OwnAcross(d, lead.body->across) + lead.body->halfWidth> sm[0].divider;
			const bool iCan = rs.reverses < kMaxReverses && st.roomBehind, theyCan = lead.body->state->reverses < kMaxReverses && lead.body->state->roomBehind;
			waiter = iCan != theyCan ? theyCan : iIntrude != theyIntrude ? theyIntrude
																		 : ride.id > lead.id;
			if (ride.id == gDebugRide && decide)
				std::fprintf(stderr, "  wedge t %.2f on %u theirs %u iIntrude %d theyIntrude %d myRoom %d theirRoom %d waiter %d\n", state.clock, st.wedgedOn, lead.body->state->wedgedOn,
					(l - w < 0) ? 1 : 0, (OwnAcross(d, lead.body->across) + lead.body->halfWidth > 0) ? 1 : 0, st.roomBehind ? 1 : 0, lead.body->state->roomBehind ? 1 : 0, waiter ? 1 : 0);
		} else if (ride.id == gDebugRide && decide && lead.what == Thing::Body_ && lead.body)
			std::fprintf(stderr, "  wedge t %.2f none: binding %d standing %d gap %.0f mine %u theirs %u\n", state.clock, binding ? 1 : 0, Standing(*lead.body) ? 1 : 0, lead.gap, st.wedgedOn, lead.body->state->wedgedOn);
		if (waiter) {
			st.wedgedOn = 0;
			st.wantsRoom = false;
		}
		//a leader backing for room within the room a reverse needs takes me back with it, unless it backs off me
		if (!waiter && binding && lead.what == Thing::Body_ && lead.body && lead.body->state->wedgedOn != ride.id && (lead.body->state->recovery == Recovery::Reverse || lead.body->state->needsRoom) && lead.distance < kRoomBehind)
			st.leaderBacking = lead.id;
		//a ride ahead that turned back from a closed road, coming at me or still ahead of me, closes the road for me too
		if (rs.recovery == Recovery::None && rs.roadClosed <= 0)
			for (const Other& o : others) {
				if (o.body->state->roadClosed <= 0 || o.body->state->closedWay != d || o.s0 < s || o.s0 - nose > (o.oncoming ? 3 * length : kLeaderReach)) continue;
				if (!Beside(l, w, o.l, o.w, kBodyGap)) continue;
				rs.recovery = Recovery::TurnBack;
				rs.roadClosed = kRoadClosedFor;
				rs.closedWay = d;
				rs.stuck = 0;
				break;
			}
		if (ride.turnRound && rs.recovery == Recovery::None && ride.kind != Kind::Combination) rs.recovery = Recovery::TurnBack;
		//what the ladder would back for, told to the ride behind so it backs out of the way first
		rs.needsRoom = st.stoodStill && !st.roomBehind
			&& (st.wedgedOn || (st.wantsRoom && !(st.mayAsk && st.staticAhead)) || (st.againstStatic && !(st.mayAsk && st.staticHeld)) || st.leaderBacking) && rs.recovery == Recovery::None
			&& rs.stuck >= kWedgedAfter && rs.reverses < kMaxReverses && rs.reverseTries < kMaxReverseTries;
		if (ride.id == gDebugRide && std::fabs(v) < kStillSpeed && decide)
			std::fprintf(stderr, "  stood t %.2f wants %d still %d leaderMoving %d againstStatic %d wedgedOn %u wantsRoom %d shut %d yieldRoom %.0f roomBehind %d leaderBacking %u stuck %.1f reverses %u recovery %d lead %d gap %.0f dist %.0f holding %d anchor %.0f s %.0f retreating %d leadOncoming %d leadId %u leadDir %d d %d holdAt %.0f\n", state.clock, st.wants ? 1 : 0,
				st.stoodStill ? 1 : 0, st.leaderMoving ? 1 : 0, st.againstStatic ? 1 : 0, st.wedgedOn, st.wantsRoom ? 1 : 0, st.bothHalvesShut ? 1 : 0, rs.yieldRoom, st.roomBehind ? 1 : 0, st.leaderBacking, rs.stuck, rs.reverses, int(rs.recovery), int(lead.what), lead.gap, lead.distance, st.holding ? 1 : 0, rs.anchor, s, retreating ? 1 : 0, lead.oncoming ? 1 : 0, lead.id, lead.body ? int(lead.body->direction) : -1, int(d), holdAt);
		if (retreating) {
			plan.reverse = true;
			plan.speed = 0;
			plan.recovery = Recovery::Reverse;
			plan.mode = Mode::Recover;
			plan.wait = Wait::Oncoming;
			plan.blocker = section->id;
			rs.stuck = 0;
		} else {
			const Recovery before = rs.recovery;
			StepRecovery(rs, st, s, dt, plan);
			if (ride.id == gDebugRide && before != rs.recovery)
				std::fprintf(stderr, "  recovery t %.2f %d -> %d at own %.0f backing %d from %.0f episode %.0f reverses %u tries %u stuck %.1f\n", state.clock, int(before), int(rs.recovery), s, int(rs.backing),
					rs.reverseFrom, rs.reverseEpisode, rs.reverses, rs.reverseTries, rs.stuck);
		}
		if (plan.ask) {
			plan.askOn = st.lineless ? obRef : lead.what == Thing::Blocker_ ? lead.id
																			: ride.blockedOn;
			plan.askGap = st.lineless ? obS0 - nose : lead.distance;
			//past every static on its lane from what holds it on, the way's whole body back in the lane, as far as one search reaches
			float to = st.lineless ? obS1 : nose;
			for (const Block& x : blocks)
				if (x.b->ref == plan.askOn) to = (std::max)(to, x.s1);
			to += length;
			const float reach = s + kAskReach;
			for (bool moved = true; moved && to < reach;) {
				moved = false;
				for (const Block& x : blocks) {
					if (!(x.s0 - length <= to && to < x.s1 + length) || x.s0 > reach) continue;
					const float lane = laneAt((x.s0 + x.s1) * .5f);
					if (!(x.lo < lane + ws + kBodyGap && x.hi > lane - ws - kBodyGap)) continue;
					to = x.s1 + length;
					moved = true;
				}
			}
			plan.askTo = Forward(road, d, Clamp(to, s, (std::min)(reach, road.length)));
		}
		if (yieldOn && rs.recovery == Recovery::None) {
			plan.speed = 0;
			plan.accel = -braking;
			plan.stop = 0;
			plan.wait = Wait::Oncoming;
			plan.blocker = rs.yieldTo;
			plan.gap = yieldOn->s0 - nose;
		}
		//the patience spent on this spot, waiting and backing alike, full when the ride turns back
		rs.frustration = Clamp((std::max)(rs.stuck, rs.spent) / kTurnBackAfter, 0, 1);
		plan.frustration = rs.frustration;
		if (plan.reverse) plan.speed = 0;
		if (plan.speed < kStillSpeed && st.wants && st.stoodStill && plan.recovery == Recovery::None && plan.wait == Wait::None) ++state.unexplained;
	}

	inline void Reset(State& state) { state = State{}; }

	inline const Plan* Find(const std::vector<Plan>& plans, uint32_t id)
	{
		for (const auto& p : plans)
			if (p.id == id) return &p;
		return nullptr;
	}

	inline const char* Name(Wait wait)
	{
		switch (wait) {
			case Wait::None: return "none";
			case Wait::Leader: return "leader";
			case Wait::Oncoming: return "hold";
			case Wait::Exit: return "exit";
			case Wait::Closed: return "blocker";
			case Wait::Merge: return "merge";
			case Wait::Arrived: return "arrived";
			case Wait::Person: return "person";
		}
		return "?";
	}

	inline const char* Name(Mode mode)
	{
		switch (mode) {
			case Mode::Follow: return "follow";
			case Mode::Nudge: return "nudge";
			case Mode::Borrow: return "borrow";
			case Mode::Yield: return "yield";
			case Mode::Hold: return "hold";
			case Mode::Recover: return "recover";
		}
		return "?";
	}

	inline Kind KindOf(float halfWidth, bool livingMount, bool towing)
	{
		if (towing) return Kind::Combination;
		if (livingMount) return Kind::Horse;
		if (halfWidth <= 45) return Kind::Bike;
		if (halfWidth >= 110) return Kind::Truck;
		return Kind::Car;
	}

	//every road's narrows kept with the inputs they were detected from, indexed as the roads
	struct NarrowCache {
		std::vector<RoadNarrows> roads;
	};

	inline void Step(State& state, const Input& input, NarrowCache& cache, std::vector<Plan>& out)
	{
		out.clear();
		state.unexplained = 0;
		const float dt = std::isfinite(input.dt) ? Clamp(input.dt, 0, .25f) : 0.0f;
		state.clock += dt;
		if (!input.roads || !input.rides) return;
		if (cache.roads.size() < input.roadCount) cache.roads.resize(input.roadCount);
		for (auto& s : state.rides) s.seen = false;
		static thread_local std::vector<std::vector<Body>> bodies;
		ProjectRides(input, Slot, state, bodies);
		for (uint32_t i = 0; i < input.rideCount; ++i) {
			const Ride& ride = input.rides[i];
			if (ride.road >= input.roadCount) continue;
			if (RideState* rs = Slot(state, ride.id)) {
				if (rs->direction != ride.direction) {
					//turned round: everything starts afresh but what it tells the rides it meets about the road behind it
					uint32_t turns = rs->surrenders;
					float closed = rs->roadClosed;
					uint8_t closedWay = rs->closedWay;
					*rs = {};
					rs->id = ride.id;
					rs->direction = ride.direction;
					rs->surrenders = turns;
					rs->roadClosed = closed;
					rs->closedWay = closedWay;
				}
				rs->seen = true;
				rs->parked = std::fabs(ride.speed) < kStaticSpeed ? rs->parked + dt : 0.0f;
			}
		}
		for (auto& s : state.rides)
			if (s.id && !s.seen) s = {};
		//the stretches of every ridden road for the widest body of each way on it, and who holds them
		for (uint32_t r = 0; r < input.roadCount; ++r) {
			if (!input.roads[r].ready) continue;
			if (bodies[r].empty()) {
				state.sections.erase(std::remove_if(state.sections.begin(), state.sections.end(), [r](const Section& s) { return s.road == r; }), state.sections.end());
				continue;
			}
			float widest[2] = {0, 0}, present[2] = {0, 0}, lock = 0;
			for (const Body& b : bodies[r]) {
				if (b.ride->kind != Kind::Bike) widest[b.direction] = (std::max)(widest[b.direction], b.ride->halfWidth);
				present[b.direction] = (std::max)(present[b.direction], b.ride->halfWidth);
				//the widest circle steered among the bodies bound by a lock, a horse pivots and a bike turns inside any bend
				if (b.ride->kind != Kind::Bike && b.ride->kind != Kind::Horse) lock = (std::max)(lock, b.ride->turnRadius > 0 ? b.ride->turnRadius : kTurnRadiusDefault);
			}
			//a way with only bikes on it is as wide as its bikes, a way with nobody on it as the other
			for (uint8_t d = 0; d < 2; ++d)
				if (widest[d] <= 0) widest[d] = present[d] > 0 ? present[d] : widest[1 - d] > 0 ? widest[1 - d]
																								: input.roads[r].trafficHalfWidth;
			//bend stretches judged for the fleet's widest lock stand still whoever is present, each body then single file in
			//them or passing by its own lock
			const std::vector<Narrow>& narrows = Narrows(cache.roads[r], input.roads[r], input.blockers ? &input.blockers[r] : nullptr, widest[0], widest[1],
				kLockLargest > 0 ? kLockLargest : lock);
			Divider(cache.roads[r], input.roads[r], input.blockers ? &input.blockers[r] : nullptr, present[0], present[1]);
			ReconcileSections(state, r, narrows);
			UpdateLeases(state, r, bodies[r], dt);
		}
		for (uint32_t i = 0; i < input.rideCount; ++i) {
			const Ride& ride = input.rides[i];
			if (!ride.controlled || ride.road >= input.roadCount || !input.roads[ride.road].ready) continue;
			RideState* rs = Slot(state, ride.id);
			if (!rs) continue;
			Plan plan;
			PlanRide(state, input, bodies, ride, *rs, dt, plan, cache.roads[ride.road].divider);
			out.push_back(plan);
		}
	}

	inline void Step(State& state, const Input& input, std::vector<Plan>& out)
	{
		static thread_local NarrowCache cache;
		Step(state, input, cache, out);
	}
}

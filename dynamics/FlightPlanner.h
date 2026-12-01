#pragma once

#include <cmath>
#include <cstdint>
#include "FlightShellTypes.h"
#include "LandingFootprint.h"
#include "HoverDynamics.h"
#include "HoverBikeHandling.h"

//engine-free flight planner for the rigid flight shell. consumes measured body
//state and cast results through the frozen FlightShellTypes boundary and emits
//one bounded velocity and attitude command per frame. never touches the engine

namespace FlightPlanner
{
	using FlightShell::Vec3;
	using FlightShell::CastRequest;
	using FlightShell::CastResult;
	using FlightShell::kCastSupport;
	using FlightShell::kCastSafety;
	using FlightShell::kCastRouteSegment;
	using FlightShell::kCastOccupant;
	using FlightShell::kCastOverlapVerify;
	using FlightShell::kShapeExactLive;
	using FlightShell::kShapeYawEnvelope;
	using FlightShell::kGameUnitsPerMetre;
	using FlightShell::kGameUnitsPerHavokPos;

	//provisional tuning, every value overridable through Params
	constexpr float kSupportMinNormalZ = 0.55f;
	constexpr float kDesiredHullGapGu = 32.0f;
	constexpr float kRiseStepGu = 32.0f;
	constexpr float kMaxLocalRiseGu = 320.0f;
	constexpr float kSupportCadenceHz = 30.0f;
	constexpr float kPlanExpirySeconds = 0.4f;
	constexpr float kSupportGraceSeconds = 0.25f;
	constexpr float kPlanarAccel = 7.0f;
	constexpr float kBrakeAccel = 14.0f;
	constexpr float kMaxVerticalAccel = 12.0f;
	constexpr float kHoverSpring = 40.0f;
	constexpr float kHoverDamping = 9.0f;
	constexpr float kGravityComp = 9.8f;
	constexpr float kMaxPlanarSpeed = 24.0f;
	constexpr float kMaxClimbRate = 8.0f;
	constexpr float kDescentSpeed = 2.5f;
	constexpr float kDescentGain = 4.0f;
	constexpr float kMaxPitchRad = 0.6f;
	constexpr float kMaxRollRad = 0.5f;
	constexpr float kUprightGain = 3.0f;
	constexpr float kMaxRightingRate = 2.5f;
	constexpr float kYawAccel = 6.0f;
	constexpr float kFixedOrientationEps = 0.02f;
	constexpr float kCapDecay = 6.0f;
	constexpr float kPlanHorizonSeconds = 1.0f;
	constexpr float kSafetyLookaheadSeconds = 0.12f;
	constexpr float kSafetyMarginGu = 8.0f;
	constexpr float kSupportCastDepthGu = 320.0f;
	constexpr float kNearStationarySpeed = 0.5f;
	constexpr float kRestoreRadius = 300.0f;
	constexpr float kObstructionClearGu = 60.0f;
	constexpr float kLandingCaptureRatio = 4.0f;
	constexpr float kLandingEnterSpeed = 2.0f;
	constexpr float kLandingReleaseSpeed = 3.0f;
	constexpr float kLandingRestToleranceGu = 2.0f;
	constexpr float kLandingRestSpeed = 0.2f;
	constexpr float kLandingRestSeconds = 0.25f;

	constexpr std::uint32_t kFrameCastCeiling = 16;
	constexpr std::uint32_t kMaxSessions = 9;
	constexpr std::uint32_t kMaxSegments = 4;
	constexpr std::uint32_t kMaxOccupants = 2;
	constexpr std::uint32_t kRiseLevels = 11;
	constexpr std::uint32_t kSpeedTiers = 3;
	constexpr std::uint32_t kCandidatesPerFrame = 3;
	//speed is part of the candidate space: each rise is tried at the requested
	//speed, then a lower fraction, then held to the reachability crawl, and the cast
	//arbitrates every tier. a ramp too steep for the full diagonal settles at the
	//fastest provable speed instead of the crawl. tiers 0..10, 11..21, 22..32
	constexpr std::uint32_t kCandidateCount = kRiseLevels * kSpeedTiers;

	struct Params
	{
		float supportMinNormalZ = kSupportMinNormalZ;
		float desiredHullGap = kDesiredHullGapGu;
		float minimumHullGap = 0;
		//nonzero only with gear locked down; releasing descend finishes this settle
		float landingHullGap = 0;
		bool landingFootprintRequired = false;
		float riseStep = kRiseStepGu;
		float maxLocalRise = kMaxLocalRiseGu;
		float supportCadence = kSupportCadenceHz;
		float planExpiry = kPlanExpirySeconds;
		float supportGrace = kSupportGraceSeconds;
		float planarAccel = kPlanarAccel;
		float brakeAccel = kBrakeAccel;
		float maxVerticalAccel = kMaxVerticalAccel;
		float hoverSpring = kHoverSpring;
		float hoverDamping = kHoverDamping;
		float gravityComp = kGravityComp;
		float maxPlanarSpeed = kMaxPlanarSpeed;
		float maxClimbRate = kMaxClimbRate;
		float descentSpeed = kDescentSpeed;
		float descentGain = kDescentGain;
		float maxPitch = kMaxPitchRad;
		float maxRoll = kMaxRollRad;
		float uprightGain = kUprightGain;
		float maxRightingRate = kMaxRightingRate;
		float yawAccel = kYawAccel;
		float fixedOrientationEps = kFixedOrientationEps;
		float capDecay = kCapDecay;
		float planHorizon = kPlanHorizonSeconds;
		float safetyLookahead = kSafetyLookaheadSeconds;
		float safetyMargin = kSafetyMarginGu;
		float supportCastDepth = kSupportCastDepthGu;
		std::int8_t supportChild = -1; //list shape child the support cast sweeps, -1 the whole hull
		float nearStationary = kNearStationarySpeed;
		float obstructionClearance = kObstructionClearGu;
		//traffic braking decelerates to a bounded manoeuvring speed, never a frozen
		//zero, physical contact and the veto still hold at the crawl
		float trafficCrawlCap = 2.5f;
		//an actor far below the shell is landscape, not traffic. the support cast
		//vetoes only within this distance of the shell so cruising at altitude
		//over people does not freeze planar flight, descent onto them still does
		float supportTrafficBandGu = 250.0f;
		std::uint32_t segments = kMaxSegments;
		//consecutive safety casts reporting static penetration before a verify is
		//scheduled. only a failed verify enters recovery, the safety start track is
		//a hint whose depths are unproven on non convex agents
		std::uint32_t overlapConfirmFrames = 3;
		float overlapProbeCooldown = 0.5f;
		//gated craft only fly corridors the cast ladder has proven clear, and brake
		//for traffic. an ungated craft flies by pilot authority alone, obstructions
		//are met as collisions. support casts and the altitude servo run either way
		bool clearanceGated = true;
		float intermediateSpeedFraction = 0.5f;
		//an absolute-hold craft keeps the altitude it was left at like an aircraft,
		//the ground only matters for the flare, the ceiling and the readout. off,
		//the gap servo terrain-follows like a skimmer
		bool absoluteHold = false;
		bool rotorcraft = false;
		//hoverbikeFlow requires a final native command cast before publication
		bool hoverbikeFlow = false;
		bool hoverbikeContact = false;
		float baseAcceleration = 7.5f;
		float boostRatio = 1;
	};

	enum Mode : std::uint8_t
	{
		kAwaitingBody,
		kCruise,
		kClimbing,
		kTrafficBrake,
		kHardBlocked,
		kStartOverlap,
		kUnpoweredCoast,
		kParking
	};
	enum LandingPhase : std::uint8_t { kLandingNone, kLandingSettle, kLandingRest };

	//plain identity tokens supplied by the caller each tick, any change
	//invalidates cached casts, accepted plans and the last safe pose
	struct Tokens
	{
		std::uint32_t bodyGeneration = 0;
		std::uint32_t world = 0;
		std::uint32_t filter = 0;
		std::uint32_t ownerSession = 0;
		std::uint32_t direction = 0;
	};

	inline bool SameTokens(const Tokens& a, const Tokens& b)
	{
		return a.bodyGeneration == b.bodyGeneration && a.world == b.world
			&& a.filter == b.filter && a.ownerSession == b.ownerSession
			&& a.direction == b.direction;
	}

	//one copied measurement of the live body, positions game units, speeds m/s,
	//angles radians. requestedVelocity is the AdvancePlanar output mapped to world
	struct Snapshot
	{
		bool hasBody = false;
		bool powered = true;
		bool parking = false;
		std::uint32_t proxyRefID = 0;
		Tokens tokens;
		Vec3 position;
		float pitch = 0;
		float roll = 0;
		float yaw = 0;
		Vec3 velocity;
		float yawRate = 0;
		float pitchRate = 0;
		float rollRate = 0;
		Vec3 requestedVelocity;
		float requestedYawRate = 0;
		//m/s of commanded climb (+) or dive (-), pilot vertical authority
		float verticalCommand = 0;
		float rotorSpeed = 1;
		float liftEfficiency = 1;
		float yawDisturbance = 0;
		bool rotorFlight = true;
		std::uint8_t occupantCount = 0;
		Vec3 occupantOffset[kMaxOccupants];
	};

	struct Plan
	{
		bool valid = false;
		float expiry = 0;
		float elapsed = 0;
		float speedCap = 0;
		float rise = 0;
		float gapBase = 0;
		float anchorZ = 0;	//shell altitude at acceptance, the climb profile's datum
		std::uint8_t candidate = 0;
		Tokens tokens;
		Vec3 requestedVelocity;
		float yaw = 0, requestedYawRate = 0, verticalCommand = 0;
		float maxPlanarSpeed = 0, baseAcceleration = 0, boostRatio = 1;
		std::uint8_t occupantCount = 0;
		Vec3 occupantOffset[kMaxOccupants];
	};

	struct PendingCast
	{
		std::uint8_t kind = kCastSafety;
		std::uint8_t segment = 0;
		std::uint8_t occupant = 0;
		bool routeWork = false;
		float distGu = 0;
		float lenGu = 0;
		Vec3 dir;	//unit path direction, judges brushing start contacts
	};

	struct State
	{
		Mode mode = kAwaitingBody;
		std::uint32_t proxyRefID = 0;
		Tokens tokens;
		Vec3 desiredVelocity;
		Vec3 actualVelocity;
		float desiredYawRate = 0;
		float actualYawRate = 0;
		float supportGap = 0;
		float supportAge = 1.0e6f;
		bool supportEverSeen = false;
		bool supportContactValid = false;
		Vec3 supportNormal = { 0, 0, 1 };
		LandingFootprint::Result landingSite;
		float holdZ = 0;
		bool holdValid = false;
		LandingPhase landing = kLandingNone;
		float landingRestTime = 0;
		float supportTimer = 0;
		//a lost climb holds this altitude while the ladder re-proves, sagging back
		//to the gap spring between plans starves every multi-plan climb
		float climbHoldZ = 0;
		float climbHoldTimer = 0;
		std::uint8_t nextCandidate = 0;
		std::uint32_t budgetDebt = 0;
		std::uint8_t rrCursor = 0;
		Plan plan;
		float speedCap = 0;
		bool lastSafeValid = false;
		Vec3 lastSafePos;
		float lastSafeYaw = 0;
		float lastSafePitch = 0;
		float lastSafeRoll = 0;
		Vec3 lastSafeVelocity;
		CastRequest requests[kFrameCastCeiling];
		PendingCast pending[kFrameCastCeiling];
		std::uint8_t requestCount = 0;
		std::uint8_t resultsSeen = 0;
		bool safetyIssued = false;
		bool safetyResolved = false;
		bool candidateActive = false;
		bool candidateContinuation = false;
		std::uint8_t candidatesThisFrame = 0;
		std::uint8_t candidateIndex = 0;
		std::uint8_t candidateCasts = 0;
		std::uint8_t candidateResultsSeen = 0;
		bool candidateBlocked = false;
		bool candidateTraffic = false;
		float candidateRiseGu = 0;
		float candidateCap = 0;
		float candidatePlanarGu = 0;
		bool ladderExhausted = false;
		bool trafficThisFrame = false;
		std::uint32_t trafficRefID = 0;
		//unit planar direction toward the vetoing traffic, motion along it is denied
		//while the veto holds, motion away stays free at the crawl
		Vec3 trafficDir;
		bool trafficDirValid = false;
		bool safetyBlocked = false;
		Vec3 safetyNormal;
		CastResult safetyHit;
		bool safetyOverlap = false;
		bool safetyUnproven = false;
		bool overlapVerifyClear = false;
		bool overlapVerifyPending = false;
		float firstObstructionGu = -1.0f;
		std::uint8_t recoveryStep = 0;
		std::uint8_t overlapStreak = 0;
		bool overlapProbePending = false;
		bool overlapConfirmed = false;
		float overlapCheckCooldown = 0;
		std::uint32_t faultCount = 0;
		float faultTimer = 0;
		std::uint32_t deferrals = 0;
		std::uint32_t searchDepth = 0;
		Snapshot snap;
		bool frameOpen = false;
		bool admitted = false;
	};

	//verticalAccel is the controller thrust in m/s^2 including gravity
	//compensation. linearVelocity.z already integrates it for one step and
	//assumes the engine applies gravity in the following havok step
	struct Command
	{
		Vec3 linearVelocity;
		float verticalAccel = 0;
		float yawRate = 0;
		float pitchRate = 0;
		float rollRate = 0;
		float speedCap = 0;
		Mode mode = kAwaitingBody;
		std::uint8_t recoveryStep = 0;
		std::uint32_t castsIssued = 0;
		std::uint32_t deferrals = 0;
		std::uint32_t searchDepth = 0;
		std::uint32_t faults = 0;
	};

	inline float MetresToGame(float m) { return m * kGameUnitsPerMetre; }
	inline float GameToMetres(float g) { return g / kGameUnitsPerMetre; }
	inline float GameToHavok(float g) { return g / kGameUnitsPerHavokPos; }
	inline float HavokToGame(float h) { return h * kGameUnitsPerHavokPos; }

	inline bool Finite(float v) { return std::isfinite(v); }
	inline bool Finite(const Vec3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	inline float Dot(const Vec3& a, const Vec3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	inline float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }

	inline Vec3 RotateZ(const Vec3& v, float yaw)
	{
		float c = std::cos(yaw);
		float s = std::sin(yaw);
		return { c * v.x - s * v.y, s * v.x + c * v.y, v.z };
	}

	//rotation-invariant yaw envelope derived from the shell aabb. any rotation whose
	//z axis tilts by at most phi maps a point with planar radius rho and height z to
	//a horizontal radius of at most rho cos t + |z| sin t for some t in [0, phi], so
	//the corner maximum bounds the whole convex box under every yaw
	struct YawEnvelope
	{
		bool valid = false;
		float halfXY = 0;
		float minZ = 0;
		float maxZ = 0;
	};

	inline float TiltMax(float z, float rho, float phi)
	{
		//max of z cos t + rho sin t over t in [0, phi], critical point clamped in
		float t = std::atan2(rho, z);
		if (t < 0) t = 0;
		if (t > phi) t = phi;
		float m = z * std::cos(t) + rho * std::sin(t);
		float e = z * std::cos(phi) + rho * std::sin(phi);
		if (e > m) m = e;
		return m > z ? m : z;
	}

	inline float TiltMin(float z, float rho, float phi)
	{
		//min of z cos t - rho sin t over t in [0, phi], critical point clamped in
		float t = std::atan2(-rho, z);
		if (t < 0) t = 0;
		if (t > phi) t = phi;
		float m = z * std::cos(t) - rho * std::sin(t);
		float e = z * std::cos(phi) - rho * std::sin(phi);
		if (e < m) m = e;
		return m < z ? m : z;
	}

	inline YawEnvelope ComputeYawEnvelope(const Vec3& mn, const Vec3& mx,
		float maxPitch, float maxRoll)
	{
		YawEnvelope env;
		if (!Finite(mn) || !Finite(mx) || !Finite(maxPitch) || !Finite(maxRoll)
			|| mx.x <= mn.x || mx.y <= mn.y || mx.z <= mn.z)
			return env;
		float cp = std::cos(HoverDynamics::Clamp(std::fabs(maxPitch), 0, 1.5f));
		float cr = std::cos(HoverDynamics::Clamp(std::fabs(maxRoll), 0, 1.5f));
		//combined tilt of the z axis under any pitch/roll inside the box
		float phi = std::acos(HoverDynamics::Clamp(cp * cr, -1.0f, 1.0f));
		float half = 0;
		float hi = -1.0e9f;
		float lo = 1.0e9f;
		for (int c = 0; c < 8; c++) {
			float x = (c & 1) ? mx.x : mn.x;
			float y = (c & 2) ? mx.y : mn.y;
			float z = (c & 4) ? mx.z : mn.z;
			float rho = std::sqrt(x * x + y * y);
			float r = TiltMax(rho, std::fabs(z), phi);	//max rho cos t + |z| sin t
			if (r > half) half = r;
			float top = TiltMax(z, rho, phi);
			float bot = TiltMin(z, rho, phi);
			if (top > hi) hi = top;
			if (bot < lo) lo = bot;
		}
		if (half <= 0 || hi <= lo) return env;
		env.halfXY = half;
		env.minZ = lo;
		env.maxZ = hi;
		env.valid = true;
		return env;
	}

	inline Vec3 ApproachPlanar(const Vec3& v, const Vec3& target, float step)
	{
		float dx = target.x - v.x;
		float dy = target.y - v.y;
		float len = std::sqrt(dx * dx + dy * dy);
		if (len <= step || len < 0.0001f) return { target.x, target.y, v.z };
		float k = step / len;
		return { v.x + dx * k, v.y + dy * k, v.z };
	}

	inline float PlanarStep(const Params& p, const Vec3& velocity, const Vec3& target,
		float rate, float dt)
	{
		float speed2 = velocity.x * velocity.x + velocity.y * velocity.y;
		float target2 = target.x * target.x + target.y * target.y;
		if (p.hoverbikeFlow && target2 > speed2
			&& velocity.x * target.x + velocity.y * target.y >= 0)
			return HoverBikeHandling::SpeedGain(std::sqrt(speed2), p.baseAcceleration, p.boostRatio, dt);
		return (p.hoverbikeFlow ? p.brakeAccel : rate) * dt;
	}

	inline std::uint32_t SegCount(const Params& p)
	{
		if (p.segments < 1) return 1;
		return p.segments > kMaxSegments ? kMaxSegments : p.segments;
	}

	inline float RiseTime(const Params& p, float riseGu)
	{
		float riseM = riseGu / kGameUnitsPerMetre;
		if (riseM <= 0) return 0;
		float a = p.maxVerticalAccel > 0.01f ? p.maxVerticalAccel : 0.01f;
		float r = p.maxClimbRate > 0.01f ? p.maxClimbRate : 0.01f;
		float ta = r / a;
		float da = 0.5f * a * ta * ta;
		if (riseM <= da) return std::sqrt(2.0f * riseM / a);
		return ta + (riseM - da) / r;
	}

	inline float RiseAt(const Params& p, float t, float riseGu)
	{
		float a = p.maxVerticalAccel > 0.01f ? p.maxVerticalAccel : 0.01f;
		float r = p.maxClimbRate > 0.01f ? p.maxClimbRate : 0.01f;
		float ta = r / a;
		float da = 0.5f * a * ta * ta;
		float dM = t <= ta ? 0.5f * a * t * t : da + r * (t - ta);
		float riseM = riseGu / kGameUnitsPerMetre;
		if (dM > riseM) dM = riseM;
		return dM * kGameUnitsPerMetre;
	}

	inline bool ValidSnapshot(const Snapshot& s)
	{
		if (!Finite(s.position) || !Finite(s.velocity)
			|| !Finite(s.requestedVelocity) || !Finite(s.rotorSpeed)
			|| s.rotorSpeed < 0 || s.rotorSpeed > 1
			|| !Finite(s.liftEfficiency) || s.liftEfficiency < 0 || s.liftEfficiency > 1
			|| !Finite(s.yawDisturbance)) return false;
		if (!Finite(s.pitch) || !Finite(s.roll) || !Finite(s.yaw)
			|| !Finite(s.yawRate) || !Finite(s.pitchRate) || !Finite(s.rollRate)
			|| !Finite(s.requestedYawRate)) return false;
		std::uint8_t occ = s.occupantCount;
		if (occ > kMaxOccupants) return false;
		for (std::uint8_t o = 0; o < occ; o++)
			if (!Finite(s.occupantOffset[o])) return false;
		return true;
	}

	inline bool FiniteResult(const CastResult& r)
	{
		if (!Finite(r.obstructionFraction) || !Finite(r.supportFraction)) return false;
		if (r.obstructionFraction < 0 || r.obstructionFraction > 1.0f) return false;
		if (r.supportFraction < 0 || r.supportFraction > 1.0f) return false;
		return Finite(r.obstructionNormal) && Finite(r.supportNormal);
	}

	struct Needs
	{
		bool overlapVerify = false;
		bool supportDue = false;
		std::uint32_t candidateReserve = 0;
	};

	inline bool PlanMatches(const Plan& plan, const Params& p, const Snapshot& s)
	{
		if (!plan.valid || !SameTokens(plan.tokens, s.tokens)) return false;
		if (!p.hoverbikeFlow) return true;
		constexpr float kHeadingCos = .99875026f;	//cos(.05), compare with the accepted route, not last frame
		float oldSpeed = std::sqrt(plan.requestedVelocity.x * plan.requestedVelocity.x
			+ plan.requestedVelocity.y * plan.requestedVelocity.y);
		float speed = std::sqrt(s.requestedVelocity.x * s.requestedVelocity.x
			+ s.requestedVelocity.y * s.requestedVelocity.y);
		if (oldSpeed > .1f && speed > .1f
			&& plan.requestedVelocity.x * s.requestedVelocity.x + plan.requestedVelocity.y * s.requestedVelocity.y
				< kHeadingCos * speed * oldSpeed) return false;
		if (std::fabs(speed - oldSpeed) > 2 || std::cos(s.yaw - plan.yaw) < kHeadingCos
			|| std::fabs(s.requestedYawRate - plan.requestedYawRate) > .1f
			|| std::fabs(s.verticalCommand - plan.verticalCommand) > .25f
			|| s.occupantCount != plan.occupantCount || p.maxPlanarSpeed != plan.maxPlanarSpeed
			|| p.baseAcceleration != plan.baseAcceleration || p.boostRatio != plan.boostRatio) return false;
		for (std::uint32_t o = 0; o < s.occupantCount; ++o) {
			const Vec3& a = plan.occupantOffset[o];
			const Vec3& b = s.occupantOffset[o];
			if (a.x != b.x || a.y != b.y || a.z != b.z) return false;
		}
		return true;
	}

	inline Needs QueryNeeds(const State& st, const Params& p, const Snapshot& s)
	{
		Needs n;
		if (!s.hasBody || !ValidSnapshot(s)) return n;
		if (p.hoverbikeContact) {
			n.supportDue = st.supportTimer <= 0;
			return n;
		}
		if (st.mode == kStartOverlap || st.overlapProbePending) {
			n.overlapVerify = true;
			return n;
		}
		n.supportDue = st.supportTimer <= 0;
		bool breach = std::fabs(s.pitch) > p.maxPitch || std::fabs(s.roll) > p.maxRoll;
		bool planStands = PlanMatches(st.plan, p, s);
		float refreshLead = p.planExpiry < .4f ? p.planExpiry * .3f : .12f;
		bool refresh = p.hoverbikeFlow && planStands && st.plan.expiry <= refreshLead;
		if ((!planStands || refresh) && !breach) {
			std::uint32_t occ = s.occupantCount > kMaxOccupants
				? kMaxOccupants : s.occupantCount;
			n.candidateReserve = SegCount(p) * (1 + occ);
		}
		return n;
	}

	//global cast-token scheduler, owns no vehicle behaviour, fixed counters only
	struct FlightScheduler
	{
		std::uint32_t sessionKeys[kMaxSessions] = {};
		std::uint8_t rrCursor = 0;
		std::uint8_t supportCursor = 0;
		std::uint32_t lastFrameGranted = 0;
		std::uint32_t castsIssued = 0;
		std::uint32_t peakFrame = 0;
		std::uint32_t totalDeferrals = 0;
	};

	struct SessionNeed
	{
		std::uint32_t key = 0;
		bool overlapVerify = false;
		bool supportDue = false;
		std::uint32_t candidateReserve = 0;
	};

	struct SessionGrant
	{
		std::uint32_t tokens = 0;
		bool admitted = false;
	};

	inline void SchedulerBeginFrame(FlightScheduler& sch)
	{
		sch.castsIssued = 0;
		sch.lastFrameGranted = 0;
	}

	inline void SchedulerNoteIssued(FlightScheduler& sch, std::uint32_t n)
	{
		sch.castsIssued += n;
		if (sch.castsIssued > sch.peakFrame) sch.peakFrame = sch.castsIssued;
	}

	//order per frame: one safety token per admitted session, overlap verify
	//replaces it and cancels that session's support and route work, then one due
	//support token per session, then whole candidate reservations round-robin.
	//sessions beyond kMaxSessions get no grant and therefore no flight authority
	inline void SchedulerPlan(FlightScheduler& sch, const SessionNeed* needs,
		std::uint32_t count, SessionGrant* out, std::uint32_t reservedTokens = 0)
	{
		if (count > kMaxSessions) count = kMaxSessions;
		int slotFor[kMaxSessions];
		for (std::uint32_t i = 0; i < count; i++) {
			out[i] = SessionGrant();
			slotFor[i] = -1;
		}
		for (std::uint32_t slot = 0; slot < kMaxSessions; slot++) {
			if (!sch.sessionKeys[slot]) continue;
			bool present = false;
			for (std::uint32_t i = 0; i < count; i++)
				if (needs[i].key == sch.sessionKeys[slot]) present = true;
			if (!present) sch.sessionKeys[slot] = 0;
		}
		for (std::uint32_t i = 0; i < count; i++) {
			if (!needs[i].key) continue;
			bool duplicate = false;
			for (std::uint32_t j = 0; j < i; j++)
				if (needs[j].key == needs[i].key) duplicate = true;
			if (duplicate) continue;
			for (std::uint32_t slot = 0; slot < kMaxSessions; slot++)
				if (sch.sessionKeys[slot] == needs[i].key) slotFor[i] = (int)slot;
			if (slotFor[i] < 0) {
				for (std::uint32_t slot = 0; slot < kMaxSessions; slot++) {
					if (!sch.sessionKeys[slot]) {
						sch.sessionKeys[slot] = needs[i].key;
						slotFor[i] = (int)slot;
						break;
					}
				}
			}
		}
		if (reservedTokens > kFrameCastCeiling) reservedTokens = kFrameCastCeiling;
		std::uint32_t pool = kFrameCastCeiling - reservedTokens;
		for (std::uint32_t i = 0; i < count; i++) {
			if (slotFor[i] < 0 || !pool) continue;
			out[i].admitted = true;
			out[i].tokens = 1;
			pool--;
		}
		const std::uint32_t supportStart = sch.supportCursor;
		for (std::uint32_t n = 0; n < count; n++) {
			std::uint32_t i = (supportStart + n) % count;
			if (!out[i].admitted || needs[i].overlapVerify) continue;
			if (needs[i].supportDue && pool) {
				out[i].tokens++;
				pool--;
				sch.supportCursor = (std::uint8_t)((i + 1) % count);
			}
		}
		for (std::uint32_t k = 0; k < kMaxSessions; k++) {
			std::uint32_t slot = (sch.rrCursor + k) % kMaxSessions;
			for (std::uint32_t i = 0; i < count; i++) {
				if (slotFor[i] != (int)slot) continue;
				if (!out[i].admitted || needs[i].overlapVerify) continue;
				std::uint32_t reserve = needs[i].candidateReserve;
				if (!reserve) continue;
				if (pool >= reserve) {
					out[i].tokens += reserve;
					pool -= reserve;
					sch.rrCursor = (std::uint8_t)((slot + 1) % kMaxSessions);
				}
				else sch.totalDeferrals++;
			}
		}
		sch.lastFrameGranted = kFrameCastCeiling - pool;
	}

	inline void EmitCast(State& st, const CastRequest& rq, const PendingCast& pc)
	{
		if (st.requestCount >= kFrameCastCeiling) return;
		st.requests[st.requestCount] = rq;
		st.pending[st.requestCount] = pc;
		st.requestCount++;
	}

}

#include "FlightPlannerRoute.h"

namespace FlightPlanner
{
	//phase 1 of the tick, run before any cast executes. grantedTokens comes from
	//the scheduler, zero means the session holds no flight authority this frame
	inline std::uint32_t BeginFrame(State& st, const Params& p,
		const Snapshot& snap, std::uint32_t grantedTokens)
	{
		st.requestCount = 0;
		st.resultsSeen = 0;
		st.safetyIssued = false;
		st.safetyResolved = false;
		st.candidateActive = false;
		st.candidatesThisFrame = 0;
		st.trafficThisFrame = false;
		st.trafficRefID = 0;
		st.trafficDirValid = false;
		st.safetyBlocked = false;
		st.safetyHit = CastResult();
		st.safetyOverlap = false;
		st.safetyUnproven = false;
		st.overlapVerifyClear = false;
		st.overlapVerifyPending = false;
		st.frameOpen = true;
		if (!ValidSnapshot(snap)) {
			st.landingSite = LandingFootprint::Result();
			if (st.landing != kLandingNone) st.holdValid = false;
			st.landing = kLandingNone;
			st.landingRestTime = 0;
			st.faultCount++;
			st.mode = kHardBlocked;
			st.admitted = false;
			st.plan.valid = false;
			return 0;
		}
		st.snap = snap;
		st.proxyRefID = snap.proxyRefID;
		if (!SameTokens(st.tokens, snap.tokens)) {
			st.landingSite = LandingFootprint::Result();
			st.plan.valid = false;
			st.lastSafeValid = false;
			st.nextCandidate = 0;
			st.ladderExhausted = false;
			st.supportEverSeen = false;
			st.supportContactValid = false;
			st.supportAge = 1.0e6f;
			st.holdValid = false;
			st.landing = kLandingNone;
			st.landingRestTime = 0;
			st.firstObstructionGu = -1.0f;
			st.tokens = snap.tokens;
		}
		if (p.hoverbikeFlow && st.plan.valid && !PlanMatches(st.plan, p, snap)) {
			st.plan.valid = false;
			st.nextCandidate = 0;
			st.ladderExhausted = false;
			st.firstObstructionGu = -1;
		}
		st.admitted = grantedTokens > 0 && snap.hasBody;
		if (!st.admitted) {
			st.landingSite = LandingFootprint::Result();
			if (st.landing != kLandingNone) st.holdValid = false;
			st.landing = kLandingNone;
			st.landingRestTime = 0;
			st.mode = kAwaitingBody;
			return 0;
		}
		if (grantedTokens > kFrameCastCeiling) grantedTokens = kFrameCastCeiling;
		if (!p.hoverbikeContact && (st.mode == kStartOverlap || st.overlapProbePending)) {
			CastRequest rq;
			rq.kind = kCastOverlapVerify;
			rq.shape = kShapeExactLive;
			rq.useLiveOrientation = true;
			rq.startPos = snap.position;
			rq.endPos = snap.position;
			PendingCast pc;
			pc.kind = kCastOverlapVerify;
			EmitCast(st, rq, pc);
			st.overlapVerifyPending = true;
			return st.requestCount;
		}
		bool yawing = std::fabs(snap.yawRate) > p.fixedOrientationEps
			|| std::fabs(snap.requestedYawRate) > p.fixedOrientationEps;
		float speed = std::sqrt(snap.velocity.x * snap.velocity.x
			+ snap.velocity.y * snap.velocity.y + snap.velocity.z * snap.velocity.z);
		Vec3 dir = { 0, 0, 0 };
		if (speed > 0.001f) {
			dir.x = snap.velocity.x / speed;
			dir.y = snap.velocity.y / speed;
			dir.z = snap.velocity.z / speed;
		}
		float reachGu = speed * p.safetyLookahead * kGameUnitsPerMetre
			+ (speed > 0.001f ? p.safetyMargin : 0);
		CastRequest rq;
		rq.kind = kCastSafety;
		rq.sweepSeconds = p.hoverbikeFlow ? p.safetyLookahead : 0;
		rq.shape = yawing ? kShapeYawEnvelope : kShapeExactLive;
		rq.useLiveOrientation = true;
		rq.startPos = snap.position;
		rq.endPos = { snap.position.x + dir.x * reachGu,
			snap.position.y + dir.y * reachGu,
			snap.position.z + dir.z * reachGu };
		if (p.hoverbikeContact) {
			rq.shape = kShapeExactLive;
			float demand = std::hypot(snap.requestedVelocity.x, snap.requestedVelocity.y);
			float look = (std::max)(reachGu, 100.0f);
			if (demand > .05f) rq.endPos = {snap.position.x + snap.requestedVelocity.x / demand * look,
				snap.position.y + snap.requestedVelocity.y / demand * look, snap.position.z};
		}
		PendingCast pc;
		pc.kind = kCastSafety;
		pc.lenGu = reachGu;
		EmitCast(st, rq, pc);
		st.safetyIssued = true;
		std::uint32_t left = grantedTokens - 1;
		if (left && st.supportTimer <= 0) {
			CastRequest sup;
			sup.kind = kCastSupport;
			sup.shape = kShapeExactLive;
			sup.useLiveOrientation = true;
			sup.listChild = p.supportChild;
			sup.startPos = snap.position;
			sup.endPos = { snap.position.x, snap.position.y,
				snap.position.z - p.supportCastDepth };
			PendingCast spc;
			spc.kind = kCastSupport;
			spc.lenGu = p.supportCastDepth;
			EmitCast(st, sup, spc);
			//the leftover carries, so the cadence holds on average and never locks to whole frames
			st.supportTimer += 1.0f / (p.supportCadence > 1.0f ? p.supportCadence : 1.0f);
			if (st.supportTimer < 0) st.supportTimer = 0;
			left--;
		}
		Needs n = QueryNeeds(st, p, snap);
		if (n.candidateReserve) {
			if (left >= n.candidateReserve) BuildCandidate(st, p);
			else {
				st.deferrals++;
				st.budgetDebt++;
			}
		}
		return st.requestCount;
	}

	//phase 2, synchronous classification of one cast result in issue order
	inline void ConsumeResult(State& st, const Params& p, std::uint32_t index,
		const CastResult& r)
	{
		if (!st.frameOpen || index >= st.requestCount) {
			st.faultCount++;
			return;
		}
		st.resultsSeen++;
		const PendingCast& pc = st.pending[index];
		bool finite = FiniteResult(r);
		if (!finite) st.faultCount++;
		if (pc.kind == kCastOverlapVerify) {
			st.overlapVerifyPending = false;
			st.overlapVerifyClear = finite && r.valid && !r.startOverlap;
			if (st.overlapProbePending) {
				st.overlapProbePending = false;
				if (finite && r.valid && r.startOverlap) st.overlapConfirmed = true;
				else {
					st.overlapCheckCooldown = p.overlapProbeCooldown;
					st.overlapStreak = 0;
				}
			}
			return;
		}
		if (pc.kind == kCastSafety) {
			st.safetyHit = r;
			st.safetyResolved = true;
			if (!finite || !r.valid) {
				st.safetyUnproven = true;
				return;
			}
			if (r.startOverlap) st.safetyOverlap = true;
			if (r.trafficVeto) {
				st.trafficThisFrame = true;
				st.trafficRefID = r.trafficRefID;
				if (r.hasObstruction) {
					//toward the touching traffic is the inverted contact normal
					float px = -r.obstructionNormal.x;
					float py = -r.obstructionNormal.y;
					float pl = std::sqrt(px * px + py * py);
					if (pl > 0.1f) {
						st.trafficDir = { px / pl, py / pl, 0 };
						st.trafficDirValid = true;
					}
				}
			}
			if (r.hasObstruction) {
				st.safetyBlocked = true;
				st.safetyNormal = r.obstructionNormal;
			}
			return;
		}
		if (pc.kind == kCastSupport) {
			st.supportContactValid = finite && r.valid && r.hasSupport;
			if (!finite || !r.valid) return;
			if (r.trafficVeto
				&& r.trafficFraction * pc.lenGu <= p.supportTrafficBandGu) {
				//actor or vehicle close below the shell is never a hover datum
				st.trafficThisFrame = true;
				st.trafficRefID = r.trafficRefID;
			}
			if (r.hasSupport) {
				st.supportGap = r.supportFraction * pc.lenGu;
				st.supportAge = 0;
				st.supportEverSeen = true;
				st.supportNormal = r.supportNormal;
			}
			return;
		}
		if (!st.candidateActive) return;
		//a brushing start contact blocks only motion pressed into it, a path that
		//separates is the allow-separation clause, the cast track still owns the
		//volume ahead
		bool startBlock = r.startOverlap;
		if (startBlock && pc.kind == kCastRouteSegment) {
			float nl = Length(r.startNormal);
			if (nl > 0.1f && Dot(pc.dir, r.startNormal) > -0.05f * nl)
				startBlock = false;
		}
		bool blocked = !finite || !r.valid || startBlock || r.hasObstruction;
		if (blocked && !st.candidateBlocked) {
			st.candidateBlocked = true;
			if (pc.kind == kCastRouteSegment && finite && r.valid
				&& r.hasObstruction && st.candidateIndex == 0)
				st.firstObstructionGu = pc.distGu + r.obstructionFraction * pc.lenGu;
		}
		if (r.trafficVeto) {
			st.candidateTraffic = true;
			st.trafficThisFrame = true;
			st.trafficRefID = r.trafficRefID;
		}
		st.candidateResultsSeen++;
		if (st.candidateResultsSeen == st.candidateCasts) FinishCandidate(st, p);
	}

	//phase 3, after every issued result has been consumed. one bounded command
	inline Command FinishFrame(State& st, const Params& p, float dt)
	{
		Command cmd;
		st.frameOpen = false;
		cmd.castsIssued = st.requestCount;
		if (!Finite(dt) || dt <= 0) {
			st.landingSite = LandingFootprint::Result();
			if (st.landing != kLandingNone) st.holdValid = false;
			st.landing = kLandingNone;
			st.landingRestTime = 0;
			st.faultCount++;
			st.mode = kHardBlocked;
			cmd.mode = kHardBlocked;
			cmd.faults = st.faultCount;
			cmd.deferrals = st.deferrals;
			cmd.searchDepth = st.searchDepth;
			return cmd;
		}
		dt = HoverDynamics::Clamp(dt, 0, 0.05f);
		if (!st.admitted) {
			//keeps the fault mode a rejected snapshot set in BeginFrame
			cmd.mode = st.mode;
			cmd.faults = st.faultCount;
			cmd.deferrals = st.deferrals;
			cmd.searchDepth = st.searchDepth;
			return cmd;
		}
		const Snapshot& s = st.snap;
		st.supportTimer -= dt;
		st.supportAge += dt;
		if (st.plan.valid) {
			st.plan.elapsed += dt;
			st.plan.expiry -= dt;
			if (st.plan.expiry <= 0) st.plan.valid = false;
		}
		if (st.safetyIssued && !st.safetyResolved) st.safetyUnproven = true;
		if (st.candidateActive) {
			//results owed in this phase never arrived, discard without authority
			st.candidateActive = false;
			st.deferrals++;
			st.faultCount++;
		}
		if (st.overlapCheckCooldown > 0) st.overlapCheckCooldown -= dt;
		if (!p.clearanceGated) {
			//an ungated craft is allowed to graze and crash, containment recovery
			//would restore a stale pose captured wherever support was last seen
			st.overlapConfirmed = false;
			st.overlapProbePending = false;
			st.overlapStreak = 0;
			if (st.mode == kStartOverlap) {
				st.mode = kCruise;
				st.recoveryStep = 0;
			}
		}
		if (st.overlapConfirmed && st.mode != kStartOverlap) {
			//only the proven verify cast may confirm penetration, the safety start
			//track schedules it and never zeroes authority on its own
			st.overlapConfirmed = false;
			st.mode = kStartOverlap;
			st.recoveryStep = 0;
			st.plan.valid = false;
			st.speedCap = 0;
		}
		if (st.safetyOverlap && st.mode != kStartOverlap) {
			std::uint32_t confirm = p.overlapConfirmFrames ? p.overlapConfirmFrames : 1;
			if (st.overlapStreak < 0xFF) st.overlapStreak++;
			if (st.overlapStreak >= confirm && st.overlapCheckCooldown <= 0)
				st.overlapProbePending = true;
		}
		else if (!st.safetyOverlap) st.overlapStreak = 0;
		if (st.mode == kStartOverlap) {
			if (st.landing != kLandingNone) st.holdValid = false;
			st.landing = kLandingNone;
			st.landingRestTime = 0;
			std::uint8_t action = st.recoveryStep;
			float speed = Length(s.velocity);
			if (action == 0) {
				if (st.overlapVerifyClear) {
					//the spring or the solver already separated the shell, restoring
					//now would rubber-band a transient graze backwards
					st.mode = kCruise;
					st.recoveryStep = 0;
				}
				else if (speed < p.nearStationary && st.lastSafeValid) {
					//a restore undoes this frame's graze, a distant last-safe pose is
					//stale by definition and restoring it is a teleport
					Vec3 back = { s.position.x - st.lastSafePos.x,
						s.position.y - st.lastSafePos.y,
						s.position.z - st.lastSafePos.z };
					if (Length(back) > kRestoreRadius) {
						st.lastSafeValid = false;
						st.faultCount++;
					}
					else st.recoveryStep = 1;
				}
			}
			else if (action == 1) st.recoveryStep = 2;
			else if (action == 2 && st.overlapVerifyClear) {
				st.mode = kCruise;
				st.recoveryStep = 0;
			}
			cmd.recoveryStep = action;
			cmd.mode = st.mode == kStartOverlap ? kStartOverlap : kCruise;
			Vec3 planar = ApproachPlanar(s.velocity, { 0, 0, 0 }, p.brakeAccel * dt);
			cmd.linearVelocity = { planar.x, planar.y,
				s.velocity.z > 0 ? s.velocity.z : 0 };
			cmd.verticalAccel = p.gravityComp;
			cmd.speedCap = 0;
			cmd.faults = st.faultCount;
			cmd.deferrals = st.deferrals;
			cmd.searchDepth = st.searchDepth;
			return cmd;
		}
		bool traffic = st.trafficThisFrame;
		if (traffic) st.plan.valid = false;
		bool breach = std::fabs(s.pitch) > p.maxPitch || std::fabs(s.roll) > p.maxRoll;
		if (breach) st.plan.valid = false;
		bool supported = st.supportEverSeen && st.supportAge <= p.supportGrace;
		bool landingSupported = supported && (!p.landingFootprintRequired
			|| (st.landingSite.status == LandingFootprint::kSafe && Finite(st.landingSite.gap)));
		float landingGap = p.landingFootprintRequired && landingSupported
			? st.landingSite.gap : st.supportGap;
		float planarSpeed = std::sqrt(s.velocity.x * s.velocity.x + s.velocity.y * s.velocity.y);
		float requestedSpeed = std::sqrt(s.requestedVelocity.x * s.requestedVelocity.x
			+ s.requestedVelocity.y * s.requestedVelocity.y);
		float captureGap = p.landingHullGap * kLandingCaptureRatio;
		bool canSettle = p.absoluteHold && p.landingHullGap > 0
			&& p.minimumHullGap == p.landingHullGap && landingSupported && s.powered
			&& !s.parking && !breach && s.verticalCommand <= 0
			&& planarSpeed <= kLandingReleaseSpeed && requestedSpeed <= kLandingReleaseSpeed
			&& landingGap <= captureGap * 1.5f;
		if (!canSettle) {
			if (st.landing != kLandingNone) st.holdValid = false;
			st.landing = kLandingNone;
			st.landingRestTime = 0;
		}
		else if (st.landing == kLandingNone && s.verticalCommand < -0.5f
			&& planarSpeed <= kLandingEnterSpeed && requestedSpeed <= kLandingEnterSpeed
			&& landingGap <= captureGap)
			st.landing = kLandingSettle;
		if (st.landing != kLandingNone) {
			if (std::fabs(landingGap - p.landingHullGap) <= kLandingRestToleranceGu
				&& std::fabs(s.velocity.z) <= kLandingRestSpeed)
				st.landingRestTime = HoverDynamics::Clamp(st.landingRestTime + dt,
					0, kLandingRestSeconds);
			else st.landingRestTime = 0;
			st.landing = st.landingRestTime >= kLandingRestSeconds
				? kLandingRest : kLandingSettle;
		}
		if (st.plan.valid && SameTokens(st.plan.tokens, st.tokens)) {
			st.speedCap = st.plan.speedCap;
			//the hold releases on the measured fact, the shell reaching the plan's
			//target altitude. an age test never fires because replans re-anchor
			//before a long climb can finish
			if (st.plan.rise > 0
				&& s.position.z >= st.plan.anchorZ + st.plan.rise - 4.0f)
				st.speedCap = p.maxPlanarSpeed;
		}
		else if (p.hoverbikeFlow) {
			//long-range rejection is advisory; the caller must prove the actual local command
			st.speedCap = p.maxPlanarSpeed;
		}
		else {
			st.speedCap -= p.capDecay * dt;
			if (st.speedCap < 0) st.speedCap = 0;
		}
		if (!p.clearanceGated) {
			traffic = false;
			st.plan.valid = false;
			st.ladderExhausted = false;
			st.safetyUnproven = false;
			st.speedCap = p.maxPlanarSpeed;
		}
		if (!s.powered) st.mode = kUnpoweredCoast;
		else if (s.parking) st.mode = kParking;
		else if (traffic) st.mode = kTrafficBrake;
		else if (breach || st.safetyUnproven) st.mode = kHardBlocked;
		else if (!p.hoverbikeFlow && !st.plan.valid && st.ladderExhausted) st.mode = kHardBlocked;
		else if (st.plan.valid && st.plan.rise > 0) st.mode = kClimbing;
		else st.mode = kCruise;
		Vec3 target = { 0, 0, 0 };
		if (st.mode == kCruise || st.mode == kClimbing || st.mode == kTrafficBrake) {
			target = { s.requestedVelocity.x, s.requestedVelocity.y, 0 };
			float cap = st.speedCap;
			if (st.mode == kTrafficBrake) {
				//never under power toward the veto, away and across stay free at
				//the crawl so a touching vehicle cannot freeze the session
				cap = p.trafficCrawlCap;
				Vec3 dir = st.trafficDir;
				if (!st.trafficDirValid) {
					float rl = std::sqrt(target.x * target.x + target.y * target.y);
					dir = rl > 0.1f ? Vec3{ target.x / rl, target.y / rl, 0 }
						: Vec3{ 0, 0, 0 };
				}
				float into = target.x * dir.x + target.y * dir.y;
				if (into > 0) {
					target.x -= dir.x * into;
					target.y -= dir.y * into;
				}
			}
			float len = std::sqrt(target.x * target.x + target.y * target.y);
			if (len > cap && len > 0.001f) {
				float k = cap / len;
				target.x *= k;
				target.y *= k;
			}
		}
		float rate = st.mode == kCruise || st.mode == kClimbing
			? p.planarAccel : p.brakeAccel;
		float planarStep = st.mode == kCruise || st.mode == kClimbing
			? PlanarStep(p, s.velocity, target, rate, dt) : rate * dt;
		Vec3 planar = st.mode == kUnpoweredCoast
			? s.velocity : ApproachPlanar(s.velocity, target, planarStep);
		if (st.plan.valid && st.plan.rise > 0
			&& s.position.z < st.plan.anchorZ + st.plan.rise - 4.0f) {
			st.climbHoldZ = s.position.z;
			st.climbHoldTimer = p.planExpiry;
		}
		else if (st.climbHoldTimer > 0) st.climbHoldTimer -= dt;
		float vz = s.velocity.z;
		float va = 0;
		if (st.mode == kUnpoweredCoast) va = 0;
		else if (st.mode == kClimbing) {
			//an accepted cast-proved trajectory owns the vertical channel for its
			//lifetime: the climb tracks the plan's own altitude profile from the
			//acceptance datum, so a steep unsupported face cannot pull it back down.
			//every replan re-anchors, a long ramp is ridden incrementally
			float age = p.hoverbikeFlow ? st.plan.elapsed : p.planExpiry - st.plan.expiry;
			float zTarget = st.plan.anchorZ + RiseAt(p, age, st.plan.rise);
			float errM = (zTarget - s.position.z) / kGameUnitsPerMetre;
			va = HoverDynamics::Clamp(p.hoverSpring * errM - p.hoverDamping * vz,
				-p.maxVerticalAccel, p.maxVerticalAccel) + p.gravityComp;
		}
		else if (st.climbHoldTimer > 0 && st.mode != kParking) {
			float errM = (st.climbHoldZ - s.position.z) / kGameUnitsPerMetre;
			va = HoverDynamics::Clamp(p.hoverSpring * errM - p.hoverDamping * vz,
				-p.maxVerticalAccel, p.maxVerticalAccel) + p.gravityComp;
		}
		else if (supported) {
			float errM = (p.desiredHullGap - st.supportGap) / kGameUnitsPerMetre;
			va = HoverDynamics::Clamp(p.hoverSpring * errM - p.hoverDamping * vz,
				-p.maxVerticalAccel, p.maxVerticalAccel) + p.gravityComp;
		}
		else {
			//support grace expired, gentle controlled descent toward descentSpeed
			va = p.gravityComp + HoverDynamics::Clamp(
				(-p.descentSpeed - vz) * p.descentGain,
				-p.maxVerticalAccel, p.maxVerticalAccel);
			if (va < 0) va = 0;
		}
		if (p.absoluteHold && s.powered && st.mode != kUnpoweredCoast
			&& st.mode != kParking) {
			//aircraft altitude: hold the height the pilot left it at, climb and
			//dive on command, the ground owns only the flare and the ceiling
			float cmd = s.verticalCommand;
			if (cmd > 0 && supported && st.supportGap >= p.desiredHullGap) cmd = 0;
			if (cmd < 0 && supported) {
				float flare = (st.supportGap - 40.0f) / 25.0f;
				if (flare < 4.0f) flare = 4.0f;
				if (-cmd > flare) cmd = -flare;
			}
			if (cmd != 0 || !st.holdValid) {
				st.holdZ = s.position.z;
				st.holdValid = true;
			}
			if (cmd != 0)
				va = p.gravityComp + HoverDynamics::Clamp((cmd - vz) * 2.0f,
					-p.maxVerticalAccel, p.maxVerticalAccel);
			else {
				float errM = (st.holdZ - s.position.z) / kGameUnitsPerMetre;
				va = p.gravityComp + HoverDynamics::Clamp(
					p.hoverSpring * errM - p.hoverDamping * vz,
					-p.maxVerticalAccel, p.maxVerticalAccel);
			}
		}
		else if (s.verticalCommand < 0 && s.powered) {
			//skimmer dive on a gap-servo craft, flare identical
			float want = s.verticalCommand;
			if (supported) {
				float flare = (st.supportGap - 40.0f) / 25.0f;
				if (flare < 4.0f) flare = 4.0f;
				if (-want > flare) want = -flare;
			}
			va = p.gravityComp + HoverDynamics::Clamp((want - vz) * 2.0f,
				-p.maxVerticalAccel, p.maxVerticalAccel);
		}
		//powered landing clearance follows the actual gear pose; unknown support
		//must never turn this floor into an altitude hold in empty space
		bool gearFloor = !p.landingFootprintRequired || p.landingHullGap == 0 || landingSupported;
		if (p.minimumHullGap > 0 && s.powered && supported && gearFloor && st.mode != kParking) {
			float braking = vz < 0 && p.maxVerticalAccel > 0
				? vz * vz / (2.0f * p.maxVerticalAccel) : 0;
			float floorGap = p.landingHullGap > 0 ? landingGap : st.supportGap;
			float errM = (p.minimumHullGap - floorGap) / kGameUnitsPerMetre + braking;
			float floorAccel = p.gravityComp + HoverDynamics::Clamp(
				p.hoverSpring * errM - p.hoverDamping * vz,
				-p.maxVerticalAccel, p.maxVerticalAccel);
			if (st.landing != kLandingNone || va < floorAccel) va = floorAccel;
		}
		if (p.rotorcraft) {
			float rotor = HoverDynamics::Clamp(s.rotorSpeed, 0, 1);
			//rotor inertia carries partial lift after an engine cut, never a height hold
			if (!s.powered) va = p.gravityComp * rotor * rotor * s.liftEfficiency;
			else va = HoverDynamics::Clamp(va, 0,
				(p.gravityComp + p.maxVerticalAccel) * rotor * rotor * s.liftEfficiency);
			bool atGear = landingSupported && p.landingHullGap > 0
				&& landingGap <= p.landingHullGap + 8.0f && std::fabs(vz) < 0.5f;
			if (atGear && !s.rotorFlight) {
				//the down gear supports the idling/stopped hull at its measured datum
				float err = (p.landingHullGap - landingGap) / kGameUnitsPerMetre;
				va = p.gravityComp + HoverDynamics::Clamp(p.hoverSpring * err
					- p.hoverDamping * vz, -p.maxVerticalAccel, p.maxVerticalAccel);
				planar = ApproachPlanar(s.velocity, { 0, 0, 0 }, p.brakeAccel * dt);
				st.holdZ = s.position.z;
			}
			if (s.powered && !s.rotorFlight && s.verticalCommand > 0 && supported
				&& st.supportGap <= p.landingHullGap + 8.0f)
				st.holdValid = false;
		}
		cmd.verticalAccel = va;
		cmd.linearVelocity = { planar.x, planar.y, vz + va * dt };
		//ungated flight leaves contact response to havok, including the last descent
		if (p.clearanceGated && st.safetyBlocked) {
			float d = Dot(cmd.linearVelocity, st.safetyNormal);
			if (d < 0) {
				cmd.linearVelocity.x -= st.safetyNormal.x * d;
				cmd.linearVelocity.y -= st.safetyNormal.y * d;
				cmd.linearVelocity.z -= st.safetyNormal.z * d;
			}
		}
		//small-angle attitude servo, pitch and roll treated as independent floats
		cmd.pitchRate = HoverDynamics::Clamp(-s.pitch * p.uprightGain,
			-p.maxRightingRate, p.maxRightingRate);
		cmd.rollRate = HoverDynamics::Clamp(-s.roll * p.uprightGain,
			-p.maxRightingRate, p.maxRightingRate);
		float wantYaw = (st.mode == kCruise || st.mode == kClimbing
			|| st.mode == kTrafficBrake) && !breach
			? s.requestedYawRate : 0;
		cmd.yawRate = HoverDynamics::Approach(s.yawRate, wantYaw, p.yawAccel * dt);
		if (p.rotorcraft && st.mode != kParking && !breach)
			cmd.yawRate += HoverDynamics::Clamp(s.yawDisturbance, -0.10f, 0.10f);
		if (!st.safetyBlocked && !st.safetyOverlap && !st.safetyUnproven
			&& supported && !breach && !traffic
			&& Finite(s.position) && Finite(s.velocity)) {
			st.lastSafePos = s.position;
			st.lastSafeYaw = s.yaw;
			st.lastSafePitch = s.pitch;
			st.lastSafeRoll = s.roll;
			st.lastSafeVelocity = s.velocity;
			st.lastSafeValid = true;
		}
		st.desiredVelocity = target;
		st.actualVelocity = s.velocity;
		st.desiredYawRate = wantYaw;
		st.actualYawRate = s.yawRate;
		cmd.mode = st.mode;
		cmd.speedCap = st.speedCap;
		cmd.faults = st.faultCount;
		cmd.deferrals = st.deferrals;
		cmd.searchDepth = st.searchDepth;
		return cmd;
	}
}

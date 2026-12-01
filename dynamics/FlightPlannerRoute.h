#pragma once

//included after the planner value types, geometry and query scheduler
namespace FlightPlanner
{
	//a candidate's shell segments and occupant casts are built together from one
	//snapshot so a granted reservation is spent whole or not at all
	inline void BuildCandidate(State& st, const Params& p)
	{
		const Snapshot& s = st.snap;
		std::uint8_t c = st.nextCandidate;
		constexpr std::uint32_t kBikeRiseEnd = 1 + (kRiseLevels - 1) * kSpeedTiers;
		std::uint32_t tier = c / kRiseLevels;
		std::uint32_t riseIndex = c % kRiseLevels;
		if (p.hoverbikeFlow) {
			riseIndex = c == 0 || c >= kBikeRiseEnd ? 0 : 1 + (c - 1) / kSpeedTiers;
			tier = c == 0 ? 0 : c >= kBikeRiseEnd ? c - kBikeRiseEnd + 1 : (c - 1) % kSpeedTiers;
		}
		bool held = tier == 2;
		float riseGu = riseIndex * p.riseStep;
		if (riseGu > p.maxLocalRise) riseGu = p.maxLocalRise;
		bool continuation = p.hoverbikeFlow && c == 0 && PlanMatches(st.plan, p, s)
			&& st.plan.rise > 0 && s.position.z < st.plan.anchorZ + st.plan.rise - 4;
		float routeAge = continuation ? st.plan.elapsed : 0;
		float routeBaseZ = continuation ? st.plan.anchorZ : s.position.z;
		if (continuation) riseGu = st.plan.rise;
		std::uint32_t segs = SegCount(p);
		std::uint32_t occ = s.occupantCount > kMaxOccupants
			? kMaxOccupants : s.occupantCount;
		//a rise is flown in two phases: planar speed held to what still reaches the
		//clearance before the obstruction (near zero climbs in place), then full
		//speed once the climb completes. the probe integrates the same two phases,
		//so it always reaches past the obstruction and close walls cannot deadlock
		float tRise = riseGu > 0 ? RiseTime(p, riseGu) : 0;
		tRise = tRise > routeAge ? tRise - routeAge : 0;
		float cap = continuation ? st.plan.speedCap : p.maxPlanarSpeed;
		if (tier == 1) {
			float fraction = Finite(p.intermediateSpeedFraction)
				? HoverDynamics::Clamp(p.intermediateSpeedFraction, .5f, 1.0f) : .5f;
			cap = fraction * p.maxPlanarSpeed;
			if (cap < 1.0f) cap = 1.0f;
		}
		else if (held && riseGu > 0 && st.firstObstructionGu >= 0 && tRise > 0.001f) {
			float capR = (st.firstObstructionGu / kGameUnitsPerMetre) / tRise;
			if (capR < cap) cap = capR;
		}
		float reqYawRate = HoverDynamics::Clamp(s.requestedYawRate, -3.0f, 3.0f);
		bool yawing = std::fabs(reqYawRate) > p.fixedOrientationEps
			|| std::fabs(s.yawRate) > p.fixedOrientationEps;
		Vec3 req = { s.requestedVelocity.x, s.requestedVelocity.y, 0 };
		float reqLen = std::sqrt(req.x * req.x + req.y * req.y);
		Vec3 vel = { s.velocity.x, s.velocity.y, 0 };
		Vec3 pos = s.position;
		float yaw = s.yaw;
		float horizon = p.planHorizon;
		if (c > 0 && st.firstObstructionGu >= 0) {
			float needM = (st.firstObstructionGu + p.obstructionClearance)
				/ kGameUnitsPerMetre;
			float a = p.planarAccel > 0.1f ? p.planarAccel : 0.1f;
			float dClimb = cap * tRise;
			float rem = needM > dClimb ? needM - dClimb : 0;
			float ta = (p.maxPlanarSpeed - cap) / a;
			if (ta < 0) ta = 0;
			float da = cap * ta + 0.5f * a * ta * ta;
			float t2 = da >= rem
				? (std::sqrt(cap * cap + 2.0f * a * rem) - cap) / a
				: ta + (rem - da) / (p.maxPlanarSpeed > 0.5f ? p.maxPlanarSpeed : 0.5f);
			float t = (tRise + t2) * 1.25f;	//headroom past the loiter guard
			if (t > horizon) horizon = t;
			if (horizon > 6.0f * p.planHorizon) horizon = 6.0f * p.planHorizon;
		}
		float segDt = horizon / segs;
		float distGu = 0;
		float planarGu = 0;
		Vec3 segA[kMaxSegments];
		Vec3 segB[kMaxSegments];
		float yawA[kMaxSegments];
		float yawB[kMaxSegments];
		for (std::uint32_t i = 0; i < segs; i++) {
			Vec3 target = RotateZ(req, reqYawRate * segDt * i);
			float effCap = riseGu > 0 && segDt * i < tRise ? cap : p.maxPlanarSpeed;
			if (reqLen > effCap && reqLen > 0.001f) {
				float k = effCap / reqLen;
				target.x *= k;
				target.y *= k;
			}
			Vec3 v0 = vel;
			vel = ApproachPlanar(vel, target, PlanarStep(p, vel, target, p.planarAccel, segDt));
			float ax = (v0.x + vel.x) * 0.5f;
			float ay = (v0.y + vel.y) * 0.5f;
			Vec3 end;
			end.x = pos.x + ax * segDt * kGameUnitsPerMetre;
			end.y = pos.y + ay * segDt * kGameUnitsPerMetre;
			end.z = routeBaseZ + RiseAt(p, routeAge + segDt * (i + 1), riseGu);
			float dx = end.x - pos.x;
			float dy = end.y - pos.y;
			float dz = end.z - pos.z;
			float lenGu = std::sqrt(dx * dx + dy * dy + dz * dz);
			//the accelerating climb is convex, so the straight chord rides above the
			//true path. cast the chord lowered by the midpoint deviation so the probe
			//covers the volume actually flown, or a fast diagonal proves falsely.
			//the first segment starts at the real pose, which the safety and support
			//casts already cover continuously, so its start is never lowered, a
			//buried fictitious start falsely overlaps every lip and ramp compression
			float sag = 0.5f * (RiseAt(p, routeAge + segDt * i, riseGu)
					+ RiseAt(p, routeAge + segDt * (i + 1), riseGu))
				- RiseAt(p, routeAge + segDt * (i + 0.5f), riseGu);
			if (sag < 0) sag = 0;
			CastRequest rq;
			rq.kind = kCastRouteSegment;
			rq.shape = yawing ? kShapeYawEnvelope : kShapeExactLive;
			rq.useLiveOrientation = false;
			rq.yaw = yaw;
			rq.startPos = { pos.x, pos.y, pos.z - (i == 0 ? 0 : sag) };
			rq.endPos = { end.x, end.y, end.z - sag };
			if (p.hoverbikeFlow) {
				rq.sweepSeconds = segDt * (i + 1);
				rq.startPos = pos;
				rq.endPos = end;
				float planarAccel = HoverBikeHandling::Acceleration(0, p.baseAcceleration, p.boostRatio);
				if (planarAccel < p.brakeAccel) planarAccel = p.brakeAccel;
				//a bounded-acceleration curve deviates from its endpoint chord by at most a*t*t/8
				float curve = segDt * segDt * kGameUnitsPerMetre / 8;
				rq.pathMargin = { planarAccel * curve, planarAccel * curve, p.maxVerticalAccel * curve };
			}
			PendingCast pc;
			pc.kind = kCastRouteSegment;
			pc.segment = (std::uint8_t)i;
			pc.routeWork = true;
			pc.distGu = distGu;
			pc.lenGu = lenGu;
			if (lenGu > 0.001f)
				pc.dir = { dx / lenGu, dy / lenGu, dz / lenGu };
			EmitCast(st, rq, pc);
			segA[i] = pos;
			segB[i] = end;
			yawA[i] = yaw;
			yawB[i] = yaw + reqYawRate * segDt;
			distGu += lenGu;
			planarGu += std::sqrt(dx * dx + dy * dy);
			pos = end;
			yaw = yawB[i];
		}
		for (std::uint32_t i = 0; i < segs; i++) {
			for (std::uint32_t o = 0; o < occ; o++) {
				Vec3 offA = RotateZ(s.occupantOffset[o], yawA[i]);
				Vec3 offB = RotateZ(s.occupantOffset[o], yawB[i]);
				CastRequest rq;
				rq.kind = kCastOccupant;
				rq.shape = kShapeExactLive;
				rq.useLiveOrientation = false;
				rq.yaw = yawA[i];
				rq.occupantSlot = (std::uint8_t)o;
				rq.startPos = { segA[i].x + offA.x, segA[i].y + offA.y, segA[i].z + offA.z };
				rq.endPos = { segB[i].x + offB.x, segB[i].y + offB.y, segB[i].z + offB.z };
				PendingCast pc;
				pc.kind = kCastOccupant;
				pc.segment = (std::uint8_t)i;
				pc.occupant = (std::uint8_t)o;
				pc.routeWork = true;
				EmitCast(st, rq, pc);
			}
		}
		st.candidateActive = true;
		st.candidateContinuation = continuation;
		++st.candidatesThisFrame;
		st.candidateIndex = c;
		st.candidateCasts = (std::uint8_t)(segs * (1 + occ));
		st.candidateResultsSeen = 0;
		st.candidateBlocked = false;
		st.candidateTraffic = false;
		st.candidateRiseGu = riseGu;
		st.candidateCap = cap;
		st.candidatePlanarGu = planarGu;
		st.rrCursor = (std::uint8_t)((st.rrCursor + 1) % kCandidateCount);
	}

	inline void FinishCandidate(State& st, const Params& p)
	{
		st.candidateActive = false;
		if (st.candidateTraffic) {
			//traffic cancels the whole ladder for this refresh, brake not climb
			st.nextCandidate = 0;
			return;
		}
		//a rise candidate whose capped path never reaches past the recorded
		//obstruction proves loitering not clearance, so it cannot be accepted
		bool unprovable = st.candidateIndex > 0 && st.firstObstructionGu >= 0
			&& st.candidatePlanarGu
				< st.firstObstructionGu + p.obstructionClearance;
		if (st.candidateBlocked || unprovable) {
			st.nextCandidate++;
			if (st.nextCandidate >= kCandidateCount) {
				st.nextCandidate = 0;
				st.ladderExhausted = true;
			}
			return;
		}
		st.plan.valid = true;
		st.plan.expiry = p.planExpiry;
		st.plan.speedCap = st.candidateCap;
		if (!st.candidateContinuation) {
			st.plan.rise = st.candidateRiseGu;
			st.plan.elapsed = 0;
			//a replacement climb starts from its newly cast pose; a refresh retains its original target and phase
			st.plan.gapBase = st.supportEverSeen ? st.supportGap : p.desiredHullGap;
			st.plan.anchorZ = st.snap.position.z;
		}
		st.plan.candidate = st.candidateIndex;
		st.plan.tokens = st.tokens;
		st.plan.requestedVelocity = st.snap.requestedVelocity;
		st.plan.yaw = st.snap.yaw;
		st.plan.requestedYawRate = st.snap.requestedYawRate;
		st.plan.verticalCommand = st.snap.verticalCommand;
		st.plan.maxPlanarSpeed = p.maxPlanarSpeed;
		st.plan.baseAcceleration = p.baseAcceleration;
		st.plan.boostRatio = p.boostRatio;
		st.plan.occupantCount = st.snap.occupantCount;
		for (std::uint32_t o = 0; o < st.snap.occupantCount; ++o)
			st.plan.occupantOffset[o] = st.snap.occupantOffset[o];
		if (st.candidateIndex > st.searchDepth) st.searchDepth = st.candidateIndex;
		st.nextCandidate = 0;
		st.ladderExhausted = false;
		if (st.candidateIndex == 0 && !st.candidateContinuation) st.firstObstructionGu = -1.0f;
	}

	inline std::uint32_t ContinueCandidates(State& st, const Params& p, std::uint32_t remainingTokens)
	{
		if (!p.hoverbikeFlow || !st.frameOpen || !st.admitted || st.candidateActive
			|| st.resultsSeen != st.requestCount || !st.safetyResolved || st.safetyUnproven
			|| st.safetyOverlap || st.overlapProbePending || st.overlapConfirmed
			|| st.trafficThisFrame || st.candidatesThisFrame >= kCandidatesPerFrame
			|| (st.ladderExhausted && st.nextCandidate == 0 && st.candidatesThisFrame)) return 0;
		Needs needs = QueryNeeds(st, p, st.snap);
		std::uint32_t count = needs.candidateReserve;
		if (!count || count > remainingTokens || st.requestCount + count > kFrameCastCeiling) return 0;
		BuildCandidate(st, p);
		return count;
	}

}

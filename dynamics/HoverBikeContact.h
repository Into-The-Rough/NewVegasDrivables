#pragma once

#include "FlightPlanner.h"

namespace HoverBikeContact
{
	using namespace FlightPlanner;
	constexpr unsigned kCastReserve = 5;
	constexpr float kStepHeight = 72;
	constexpr float kSlopeNormal = .45f;
	constexpr float kMaxLiftSpeed = 30;
	constexpr float kLiftAcceleration = 40;

	struct State
	{
		Tokens tokens;
		unsigned proxy = 0;
		float stepZ = 0, stepTime = 0;
	};

	struct Report
	{
		unsigned casts = 0, contacts = 0, ref = 0;
		Vec3 normal;
		bool slide = false, step = false, blocked = false, invalid = false;
	};

	inline unsigned CastBudget(unsigned live, unsigned landing)
	{
		unsigned available = live + landing + 1 < kFrameCastCeiling
			? kFrameCastCeiling - live - landing - 1 : 0;
		return (std::min)(kCastReserve, available);
	}

	inline bool Usable(const CastResult& hit)
	{
		return hit.valid && FiniteResult(hit) && Finite(hit.startNormal)
			&& !(hit.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
	}

	inline bool Clear(const CastResult& hit)
	{
		return Usable(hit) && !hit.hasObstruction && !hit.startOverlap && !hit.trafficVeto;
	}

	inline Vec3 Normal(const CastResult& hit)
	{
		Vec3 n = hit.hasObstruction ? hit.obstructionNormal : hit.startNormal;
		float length = Length(n);
		return Finite(n) && length > .5f && length < 1.5f
			? Vec3{n.x/length,n.y/length,n.z/length} : Vec3{};
	}

	inline float SlopeSpeed(Vec3 velocity, Vec3 normal)
	{
		if (!Finite(normal) || normal.z < kSlopeNormal) return 0;
		return HoverDynamics::Clamp(-(velocity.x*normal.x + velocity.y*normal.y)/normal.z,
			-kMaxLiftSpeed, kMaxLiftSpeed);
	}

	inline Vec3 ApproachTravel(Vec3 actual, Vec3 target, float step)
	{
		float demand = std::hypot(target.x, target.y);
		if (demand < .0001f || actual.x * target.x + actual.y * target.y < 0)
			return ApproachPlanar(actual, target, step);
		//the steering controller already bounds direction changes; propulsion bounds speed only
		float speed = HoverDynamics::Approach(std::hypot(actual.x, actual.y), demand, step);
		return { target.x * speed / demand, target.y * speed / demand, actual.z };
	}

	inline Command Prepare(State& ride, FlightPlanner::State& flight, const Params& p, float dt)
	{
		Command cmd;
		flight.frameOpen = false;
		const auto& s = flight.snap;
		if (!flight.admitted || !ValidSnapshot(s) || !Finite(dt) || dt <= 0 || dt > .2f) {
			ride = State();
			cmd.mode = kAwaitingBody;
			return cmd;
		}
		if (ride.proxy != s.proxyRefID || !SameTokens(ride.tokens, s.tokens)) {
			ride = State(); ride.tokens = s.tokens; ride.proxy = s.proxyRefID;
		}
		ride.stepTime = (std::max)(0.0f, ride.stepTime - dt);
		if (!s.powered || s.parking || s.verticalCommand < 0 || s.position.z >= ride.stepZ - 4)
			ride.stepTime = 0;
		flight.supportAge += dt;
		flight.supportTimer -= dt;
		flight.plan.valid = false;
		flight.overlapProbePending = flight.overlapConfirmed = false;
		flight.overlapStreak = flight.recoveryStep = 0;
		flight.speedCap = p.maxPlanarSpeed;
		cmd.mode = !s.powered ? kUnpoweredCoast : s.parking ? kParking : kCruise;
		Vec3 target = s.parking ? Vec3{} : s.requestedVelocity;
		float demand = std::hypot(target.x, target.y);
		if (demand > p.maxPlanarSpeed && demand > 0) {
			target.x *= p.maxPlanarSpeed/demand; target.y *= p.maxPlanarSpeed/demand;
		}
		float tick = (std::min)(dt, .05f);
		Vec3 velocity = s.powered ? ApproachTravel(s.velocity, target,
			PlanarStep(p, s.velocity, target, s.parking ? p.brakeAccel : p.planarAccel, tick)) : s.velocity;
		bool supported = flight.supportEverSeen && flight.supportAge <= p.supportGrace;
		float slope = supported && flight.supportGap < p.desiredHullGap + 96
			? SlopeSpeed(velocity, flight.supportNormal) : 0;
		if (Usable(flight.safetyHit) && !flight.safetyHit.trafficVeto)
			slope = (std::max)(slope, SlopeSpeed(velocity, Normal(flight.safetyHit)));
		float acceleration = supported
			? p.hoverSpring*(p.desiredHullGap-flight.supportGap)/kGameUnitsPerMetre
				+ p.hoverDamping*(slope-s.velocity.z)
			: p.descentGain*(-p.descentSpeed-s.velocity.z);
		if (s.verticalCommand != 0)
			acceleration = (s.verticalCommand-s.velocity.z)*p.hoverDamping;
		if (ride.stepTime > 0) {
			float lift = HoverDynamics::Clamp((ride.stepZ-s.position.z)/kGameUnitsPerMetre*12, 0, 8);
			acceleration = (std::max)(acceleration, (lift-s.velocity.z)*p.hoverDamping);
		}
		cmd.verticalAccel = s.powered
			? HoverDynamics::Clamp(acceleration, -kLiftAcceleration, kLiftAcceleration) + p.gravityComp : 0;
		velocity.z = s.velocity.z + (s.powered
			? (cmd.verticalAccel-p.gravityComp)*tick + p.gravityComp*dt : 0);
		cmd.linearVelocity = velocity;
		cmd.yawRate = s.parking ? 0 : HoverDynamics::Approach(s.yawRate, s.requestedYawRate, p.yawAccel*tick);
		cmd.pitchRate = HoverDynamics::Clamp(-s.pitch*p.uprightGain,-p.maxRightingRate,p.maxRightingRate);
		cmd.rollRate = HoverDynamics::Clamp(-s.roll*p.uprightGain,-p.maxRightingRate,p.maxRightingRate);
		cmd.speedCap = p.maxPlanarSpeed;
		cmd.castsIssued = flight.requestCount;
		cmd.faults = flight.faultCount;
		flight.desiredVelocity = target;
		flight.actualVelocity = s.velocity;
		flight.desiredYawRate = s.requestedYawRate;
		flight.actualYawRate = s.yawRate;
		flight.mode = cmd.mode;
		return cmd;
	}

	inline CastRequest Request(Vec3 start, Vec3 end)
	{
		CastRequest request;
		request.kind = kCastSafety;
		request.shape = kShapeExactLive;
		request.useLiveOrientation = true;
		request.startPos = start; request.endPos = end;
		return request;
	}

	inline Vec3 Slide(Vec3 velocity, Vec3 normal, bool climb)
	{
		if (climb && normal.z >= kSlopeNormal) {
			float lift = -(velocity.x*normal.x+velocity.y*normal.y)/normal.z;
			if (lift > kMaxLiftSpeed) {
				velocity.x *= kMaxLiftSpeed/lift; velocity.y *= kMaxLiftSpeed/lift;
				lift = kMaxLiftSpeed;
			}
			velocity.z = (std::max)(velocity.z, lift);
		} else {
			float into = Dot(velocity, normal);
			if (into < 0) {
				velocity.x -= normal.x*into; velocity.y -= normal.y*into; velocity.z -= normal.z*into;
			}
		}
		return velocity;
	}

	//native hull casts own geometry and the dynamic body still owns contact/rotation.
	//this bounded policy supplies arcade intent; no engine move primitive supplies it.
	template<class Cast>
	Report Resolve(State& ride, const Snapshot& s, const CastResult& ahead, const Params& p,
		Command& cmd, float dt, Cast&& cast, unsigned budget = kCastReserve)
	{
		Report report;
		if (!budget || !s.hasBody || !s.proxyRefID || !ValidSnapshot(s)
			|| !Finite(dt) || dt <= 0 || dt > .2f || !Finite(cmd.linearVelocity)
			|| !Finite(cmd.yawRate) || !Finite(cmd.pitchRate) || !Finite(cmd.rollRate)) {
			ride = State(); cmd = Command(); report.invalid = report.blocked = true; return report;
		}
		bool powered = s.powered && !s.parking;
		Vec3 velocity = cmd.linearVelocity;
		//the command includes gravity compensation; clearance follows the ensuing displacement
		velocity.z -= p.gravityComp*dt;
		float speed = std::hypot(velocity.x, velocity.y);
		Vec3 forward = speed > .05f ? Vec3{velocity.x/speed,velocity.y/speed,0} : Vec3{};
		Vec3 aheadNormal = Normal(ahead);
		budget = (std::min)(budget, kCastReserve);
		bool stepCandidate = budget >= kCastReserve && powered && s.verticalCommand >= 0 && ride.stepTime <= 0
			&& speed > .05f && Usable(ahead) && !ahead.trafficVeto
			&& (ahead.hasObstruction || ahead.startOverlap) && aheadNormal.z >= -.1f
			&& aheadNormal.z < kSlopeNormal && Dot(forward,aheadNormal) < -.1f;
		if (stepCandidate) {
			Vec3 raised = s.position; raised.z += kStepHeight;
			CastResult up; cast(Request(s.position,raised),up); ++report.casts;
			if (Clear(up)) {
				float reach = (std::max)(100.0f,speed*.18f*kGameUnitsPerMetre);
				Vec3 end = {raised.x+forward.x*reach,raised.y+forward.y*reach,raised.z};
				CastResult over; cast(Request(raised,end),over); ++report.casts;
				if (Clear(over)) {
					ride.stepZ = raised.z; ride.stepTime = .6f; report.step = true;
					velocity.z = (std::max)(velocity.z, 6.0f);
				}
			}
		}
		Vec3 escape = {0,0,velocity.z};
		unsigned attempts = (std::min)(3u, budget-report.casts);
		for (unsigned attempt = 0; attempt < attempts; ++attempt) {
			//holding position beside a contact needs no translation query or loss of hover thrust
			if (Length(velocity) < .00001f) {
				cmd.linearVelocity = {0,0,p.gravityComp*dt};
				return report;
			}
			Vec3 end = {s.position.x+velocity.x*dt*kGameUnitsPerMetre,
				s.position.y+velocity.y*dt*kGameUnitsPerMetre,
				s.position.z+velocity.z*dt*kGameUnitsPerMetre};
			CastResult hit; cast(Request(s.position,end),hit); ++report.casts;
			if (Clear(hit)) {
				cmd.linearVelocity = velocity;
				cmd.linearVelocity.z += p.gravityComp*dt;
				return report;
			}
			++report.contacts;
			report.ref = hit.hasObstruction ? hit.obstructionRefID : hit.startRefID;
			report.normal = Normal(hit);
			if (!Usable(hit)) { report.invalid = true; break; }
			if (attempt == 0 && Length(report.normal) > .5f) {
				velocity = Slide(velocity,report.normal,powered && !hit.trafficVeto && s.verticalCommand >= 0);
				report.slide = true;
			} else velocity = escape;
		}
		//stop displacement without removing the powered hover thrust and sinking into the trap
		cmd.linearVelocity = {0,0,s.powered ? p.gravityComp*dt : 0};
		ride.stepTime = 0;
		report.blocked = true;
		return report;
	}
}

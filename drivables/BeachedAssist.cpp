#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/BeachedAssist.h"
#include "drivables/FlightQuery.h"
#include "drivables/Log.h"
#include "dynamics/HavokBody.h"
#include "dynamics/HavokUnits.h"
#include <cmath>

namespace Drivables::BeachedAssist {
	constexpr float kProbePeriod = 0.125f;
	constexpr float kRestVerticalSpeed = 1.0f;
	constexpr float kTouchReach = 6.0f;
	constexpr float kHeldLogPeriod = 1.0f;
	constexpr unsigned kInvalidCast = FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange;

	static const char* GateName(unsigned mask)
	{
		using namespace HavokBody;
		if (mask & kBeachedGateVehicle) return "vehicle";
		if (mask & kBeachedGateBody) return "body";
		if (mask & kBeachedGateInput) return "input";
		if (mask & kBeachedGateMotion) return "moving";
		if (mask & kBeachedGateWheels) return "support";
		if (mask & kBeachedGateAttitude) return "attitude";
		if (mask & kBeachedGateLanding) return "landing";
		if (mask & kBeachedGateSnag) return "snag";
		if (mask & kBeachedGateTouch) return "touch";
		if (mask & kBeachedGateBlocked) return "blocked";
		return "none";
	}

	static TESObjectREFR* Proxy()
	{
		TESForm* form = s_hkProxyID ? LookupForm(s_hkProxyID) : nullptr;
		return form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
	}

	static FlightShell::Vec3 BodyOrigin(const hkpRigidBody* body)
	{
		const auto& p = body->motion.motionState.transform.translation;
		return {p.x * HavokUnits::kGameUnitsPerPosition, p.y * HavokUnits::kGameUnitsPerPosition,
			p.z * HavokUnits::kGameUnitsPerPosition};
	}

	static void Exclude(FlightQuery::Params& params)
	{
		params.excludeRefID[0] = s_vehRefID;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		params.excludeRefID[1] = pc ? pc->refID : 0;
	}

	//the hull resting on anything just below it, placed rocks and statics included
	static bool HullTouch(TESObjectREFR* proxy, const hkpRigidBody* body, State& s)
	{
		FlightShell::CastRequest request;
		request.kind = FlightShell::kCastSupport;
		request.startPos = BodyOrigin(body);
		request.endPos = request.startPos;
		request.endPos.z -= kTouchReach;
		FlightQuery::Params params;
		params.strictRecovery = true;
		Exclude(params);
		FlightShell::CastResult result;
		if (!FlightQuery::Execute(proxy, request, result, params) || !result.valid
			|| (result.rejectMask & kInvalidCast))
			return false;
		const FlightShell::Vec3* point = nullptr;
		UInt32 ref = 0;
		if (result.startOverlap) {
			point = &result.startPoint;
			ref = result.startRefID;
		} else if (result.hasSupport) {
			point = &result.supportPoint;
			ref = result.supportRefID;
		} else if (result.hasObstruction) {
			point = &result.obstructionPoint;
			ref = result.obstructionRefID;
		}
		if (!point || !std::isfinite(point->x) || !std::isfinite(point->y) || !std::isfinite(point->z))
			return false;
		s.touchAge = 0;
		s.touchX = point->x;
		s.touchY = point->y;
		s.touchZ = point->z;
		s.touchRef = ref;
		s.touchPoint = true;
		return true;
	}

	//one-sided along the slide: faces the hull leaves and support-grade floor never block,
	//a wall or a face steeper than support grade does
	static bool ClearPath(TESObjectREFR* proxy, const hkpRigidBody* body, float x, float y,
		float rise, float distance, UInt32& blocker)
	{
		FlightShell::CastRequest request;
		request.kind = FlightShell::kCastRouteSegment;
		request.shape = FlightShell::kShapeExactLive;
		request.startPos = BodyOrigin(body);
		FlightShell::Vec3 movement = {x * distance, y * distance, rise};
		request.endPos = {request.startPos.x + movement.x, request.startPos.y + movement.y,
			request.startPos.z + movement.z};
		FlightQuery::Params params;
		params.driveSurface = true;
		params.driveDirection = movement;
		params.driveOrigin = request.startPos;
		Exclude(params);
		FlightShell::CastResult result;
		blocker = 0;
		if (!FlightQuery::Execute(proxy, request, result, params) || !result.valid
			|| (result.rejectMask & (kInvalidCast | FlightShell::kReject_ClutterRoot)))
			return false;
		blocker = result.trafficVeto ? result.trafficRefID
			: result.startOverlap    ? result.startRefID
									 : result.obstructionRefID;
		return !result.hasObstruction && !result.startOverlap && !result.trafficVeto;
	}

	static void LogWheels(const char* tag, const State& s, float headingVel)
	{
		const auto& springs = s_cur->springs;
		Log("evt: BEACHED %s veh %08X mask %03X hanging %X dir %d support %.2f/%.2f/%.2f/%.2f "
			"reach %.1f/%.1f/%.1f/%.1f grounded %u%u%u%u touch body %08X ref %08X layer %u age %.2f "
			"up %.2f vz %.2f speed %.2f",
			tag, s_vehRefID, s.gateMask, s.hangingMask, s.direction,
			springs.fWheelSupport[0], springs.fWheelSupport[1],
			springs.fWheelSupport[2], springs.fWheelSupport[3],
			springs.suspensionReachExcess[0], springs.suspensionReachExcess[1],
			springs.suspensionReachExcess[2], springs.suspensionReachExcess[3],
			springs.fWheelGnd[0] ? 1u : 0u, springs.fWheelGnd[1] ? 1u : 0u,
			springs.fWheelGnd[2] ? 1u : 0u, springs.fWheelGnd[3] ? 1u : 0u,
			s.touchBody, s.touchRef, s.touchLayer, s.touchAge,
			s_hkFrame.upDot, s_fVertVel, headingVel);
	}

	static void Finish(State& s, const Config& policy, const char* reason)
	{
		if (s.active)
			Log("evt: BEACHED end %s veh %08X after %.2fs lift %.3f slide %.3f",
				reason, s_vehRefID, s.assistTime, s.liftDelta, s.slideDelta);
		s.active = false;
		s.armed = false;
		s.assistTime = 0;
		s.stalled = 0;
		s.retryCooldown = policy.beachedRetryDelay;
	}

	static void Push(State& s, const Config& policy, hkpRigidBody* body, float dt)
	{
		float massInv = body->motion.bodyMassInv;
		float units = HavokBody::kMetresToGame * kHavokPerGameVel * s_hkImpScale;
		if (!std::isfinite(massInv) || massInv <= 0 || !std::isfinite(units) || units <= 0) {
			Finish(s, policy, "mass");
			return;
		}
		const auto& v = body->motion.linVelocity;
		float along = (v.x * s.slideX + v.y * s.slideY) / units;
		float lift = HavokBody::BeachedVelocityDelta(policy.beachedLiftSpeed, s_fVertVel,
			policy.beachedAcceleration, dt);
		float slide = HavokBody::BeachedVelocityDelta(policy.beachedSlideSpeed, along,
			policy.beachedAcceleration, dt);
		s.assistTime += dt;
		s.liftDelta += lift;
		s.slideDelta += slide;
		float mass = 1.0f / massInv;
		float vertical = HavokBody::VerticalDeltaToImpulse(lift, mass) * s_hkImpScale;
		float horizontal = HavokBody::VerticalDeltaToImpulse(slide, mass) * s_hkImpScale;
		if (vertical <= 0 && horizontal <= 0) return;
		HkApplyBodyImpulse(hkVector4(s.slideX * horizontal, s.slideY * horizontal, vertical, 0),
			hkVector4(0, 0, 0, 0));
	}

	void Step(TESObjectREFR* vehicle, float dt, float throttle, float serviceBrake,
		float handbrake, float headingVel)
	{
		using namespace HavokBody;
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.1f) return;
		State& s = s_cur->beached;
		const Config& policy = s_cfgGlobal;
		if (s.retryCooldown > 0) s.retryCooldown -= dt;
		if (s.probeCooldown > 0) s.probeCooldown -= dt;
		if (s.logCooldown > 0) s.logCooldown -= dt;
		s.touchAge = s.touchAge + dt < 1000.0f ? s.touchAge + dt : 1000.0f;
		if (s.touchAge > policy.beachedTouchAge) s.touchPoint = false;
		const auto& springs = s_cur->springs;
		SnagSupportMode mode = ResolveBeachedSupport(springs.fWheelGnd, springs.fWheelSupport,
			springs.suspensionReachExcess, policy.beachedAbsentSupport, policy.beachedReachExcess,
			policy.beachedMinWheels, &s.hangingMask);
		auto body = (hkpRigidBody*)s_hkBody;
		TESObjectREFR* proxy = Proxy();
		int direction = throttle < 0 ? -1 : 1;
		unsigned mask = 0;
		if (!policy.beachedAssist || !UsesTyreContact(s_cfg) || HasExposedRider(s_cfg)
			|| s_cfg.bicycle || s_cfg.motorcycle || s_cfg.nativeTyreCollision)
			mask |= kBeachedGateVehicle;
		if (!HkActive() || !body || !s_hkWorldObj || !proxy || !vehicle) mask |= kBeachedGateBody;
		if (!(std::isfinite(throttle) && std::fabs(throttle) >= policy.beachedThrottle
				&& serviceBrake < 0.1f && handbrake < 0.1f))
			mask |= kBeachedGateInput;
		if (!(std::isfinite(headingVel) && std::fabs(headingVel) < policy.beachedSpeed))
			mask |= kBeachedGateMotion;
		if (mode != kSnagSupportBeached) mask |= kBeachedGateWheels;
		if (!Finite(s_hkFrame.upDot) || s_hkFrame.upDot < policy.beachedMinUp || s_rollover)
			mask |= kBeachedGateAttitude;
		if (s_landingGate.flight || s_landingGate.candidate || s_landCaptureTime > 0
			|| s_landReboundTime > 0 || !Finite(s_fVertVel) || std::fabs(s_fVertVel) >= kRestVerticalSpeed)
			mask |= kBeachedGateLanding;
		if (s_snag.kind != kSnagNone) mask |= kBeachedGateSnag;

		if (s.active) {
			s.gateMask = mask;
			if (direction != s.direction) Finish(s, policy, "direction");
			else if (mask) Finish(s, policy, GateName(mask));
			else if (s.assistTime >= policy.beachedAssistTime) Finish(s, policy, "limit");
			else Push(s, policy, body, dt);
			return;
		}

		bool trying = !(mask & (kBeachedGateVehicle | kBeachedGateBody | kBeachedGateInput | kBeachedGateMotion));
		s.effort = trying ? s.effort + dt : 0;
		if (!trying) s.loggedMask = 0;
		if (s.direction != direction) s.stalled = 0;
		s.direction = direction;

		HkBodyTouch touch;
		if (HkRecentBodyTouch(policy.beachedTouchAge, touch)) {
			s.touchAge = touch.age < s.touchAge ? touch.age : s.touchAge;
			s.touchBody = touch.otherBody;
			s.touchLayer = touch.layer;
			if (touch.point) {
				s.touchX = touch.x;
				s.touchY = touch.y;
				s.touchZ = touch.z;
				s.touchPoint = true;
			}
		} else if (!mask && s.probeCooldown <= 0) {
			s.probeCooldown = kProbePeriod;
			HullTouch(proxy, body, s);
		}
		if (s.touchAge > policy.beachedTouchAge) mask |= kBeachedGateTouch;
		s.gateMask = mask;

		bool ready = BeachedReady(mask, dt, policy.beachedStallTime, s.stalled);
		bool stalled = s.stalled >= policy.beachedStallTime;
		if (stalled && !s.armed) {
			s.armed = true;
			LogWheels("armed", s, headingVel);
		}
		if (!stalled) s.armed = false;
		if (s.effort >= policy.beachedStallTime && mask && mask != s.loggedMask && s.logCooldown <= 0) {
			s.loggedMask = mask;
			s.logCooldown = kHeldLogPeriod;
			LogWheels("held", s, headingVel);
		}
		if (!ready || s.retryCooldown > 0) return;

		FlightShell::Vec3 origin = BodyOrigin(body);
		float awayX = s.touchPoint ? origin.x - s.touchX : 0;
		float awayY = s.touchPoint ? origin.y - s.touchY : 0;
		float rise = policy.beachedLiftSpeed * policy.beachedAssistTime * HavokBody::kMetresToGame;
		float biases[2] = {policy.beachedLateralBias, 0};
		bool clear = false;
		UInt32 blocker = 0;
		for (float bias : biases) {
			float x = 0, y = 0;
			if (!BeachedSlideDirection(s_hkFrame.fwdX, s_hkFrame.fwdY, s_hkFrame.leftX,
					s_hkFrame.leftY, direction, awayX, awayY, bias, &x, &y))
				continue;
			if (ClearPath(proxy, body, x, y, rise, policy.beachedProbeDistance, blocker)) {
				s.slideX = x;
				s.slideY = y;
				clear = true;
				break;
			}
			if (bias == 0 || !s.touchPoint) break;
		}
		s.blocker = blocker;
		if (!clear) {
			s.gateMask = mask | kBeachedGateBlocked;
			LogWheels("blocked", s, headingVel);
			Log("evt: BEACHED blocked veh %08X blocker %08X", s_vehRefID, blocker);
			s.stalled = 0;
			s.armed = false;
			s.retryCooldown = policy.beachedRetryDelay;
			return;
		}
		s.active = true;
		s.assistTime = 0;
		s.liftDelta = 0;
		s.slideDelta = 0;
		LogWheels("fire", s, headingVel);
		Log("evt: BEACHED fire veh %08X slide %.2f/%.2f away %.1f/%.1f point %u lift %.2f slide %.2f m/s for %.2fs",
			s_vehRefID, s.slideX, s.slideY, awayX, awayY, s.touchPoint ? 1u : 0u,
			policy.beachedLiftSpeed, policy.beachedSlideSpeed, policy.beachedAssistTime);
		Push(s, policy, body, dt);
	}
}

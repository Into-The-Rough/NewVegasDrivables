#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/FlightShadow.h"
#include "dynamics/HoverBikePolish.h"
#include "dynamics/HoverBikeHandling.h"
#include "dynamics/HoverBikeContact.h"
#include "camera/DrivingCameraClearance.h"
#include "drivables/Rotorcraft.h"
#include "drivables/Balloon.h"
#include "drivables/HangGlider.h"

namespace FlightShadow
{
	using FlightPlanner::State;
	using FlightPlanner::Snapshot;
	using FlightPlanner::Command;

	static FlightPlanner::FlightScheduler s_sched;
	//the shell rides upright with yaw-only resync, so the attitude interval covers
	//contact wobble alone. that keeps the yaw envelope's floor above the ground at
	//hover gap and ramps never breach the bounds. the orientation epsilon separates
	//genuine turning from yaw integrator noise
	static FlightPlanner::Params MakeParams()
	{
		FlightPlanner::Params p;
		p.maxPitch = 0.18f;
		p.maxRoll = 0.15f;
		p.fixedOrientationEps = 0.15f;
		return p;
	}
	constexpr float kLowSpeedClearance = 300.0f;		//game units of ground gap where the base cap applies
	constexpr float kFullSpeedClearance = 1200.0f;	//gap where the profile's top speed applies
	constexpr float kSpeedCapStep = 2.0f;				//m/s
	static FlightPlanner::Params s_params = MakeParams();
	static FlightQuery::Params s_queryParams;

	struct Diag
	{
		float logTimer = 0;
		UInt32 frames = 0;
		UInt32 casts = 0;
		UInt32 invalid = 0;
		UInt32 traffic = 0;
		UInt32 selfLeaks = 0;
		UInt32 rejectUnion = 0;
		float microsSum = 0;
		float microsMax = 0;
		//cost by cast kind, and frames that carry a support cast against those that do not
		UInt32 kindCount[5] = {}, kindHits[5] = {}, kindLayers[5] = {};
		float kindSum[5] = {}, kindMax[5] = {};
		UInt32 supportFrames = 0, plainFrames = 0;
		float supportFrameSum = 0, supportFrameMax = 0, plainFrameSum = 0, plainFrameMax = 0;
		UInt32 surveys = 0;
		float surveySum = 0, surveyMax = 0, tickSum = 0, tickMax = 0;
		UInt8 lastMode = 0xFF;
		UInt8 lastLanding = 0;
		UInt8 lastMotion = 0xFF;
		UInt32 lastWorld = 0;
		UInt8* lastBody = nullptr;
		UInt32 bodyGen = 0;
		FlightPlanner::YawEnvelope env;
		FlightShell::Vec3 hullMin, hullMax;
		unsigned publishRefused = 0, publishInvalid = 0, localMoves = 0;
		unsigned contactSlides = 0, contactSteps = 0;
		HoverBikeContact::State contactRide;
		unsigned lastPublishRef = 0;
		FlightShell::Vec3 lastPublishNormal;
		LandingFootprint::Pose landingPose;
		LandingFootprint::Pose landingMeasuredPose;
		LandingFootprint::Result landingResult;
		FlightPlanner::Tokens landingTokens;
		UInt32 landingHull = 0;
		float landingAge = 1.0e6f;
		float landingLogWait = 0;
		UInt8 lastLandingSite = LandingFootprint::kUnknown;
	};
	constexpr int kSlots = 1 + (int)Drivables::kMaxAiSessions;
	static Diag s_diag[kSlots];
	static unsigned s_landingCursor = 0;

	static Drivables::VehicleSessionState* Bank(int slot)
	{
		return slot ? &Drivables::s_aiSessions[slot - 1] : &Drivables::s_playerSession;
	}

	void Reset()
	{
		s_sched = FlightPlanner::FlightScheduler();
		s_landingCursor = 0;
		for (int i = 0; i < kSlots; i++) {
			s_diag[i] = Diag();
			Bank(i)->flight = State();
			Bank(i)->flightCmdValid = false;
			Bank(i)->flightAuthority = false;
			Bank(i)->hoverDodge = HoverBikeDodge::State();
		}
	}

	static bool BuildSnapshot(int slot, Drivables::VehicleSessionState* b,
		TESObjectREFR*& outProxy, Snapshot& s)
	{
		TESForm* form = Drivables::LookupForm(b->vehRefID);
		TESObjectREFR* veh = form && (form->IsActor()
			|| form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		//direct vehicles own hkProxyID themselves; the legacy carrier uses hkFollowID
		UInt32 proxyID = b->hkProxyID ? b->hkProxyID : b->hkFollowID;
		TESObjectREFR* proxy = proxyID
			? (TESObjectREFR*)Drivables::LookupForm(proxyID) : nullptr;
		if (!veh || !proxy) return false;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = Drivables::HkResolveBody(proxy, &worldObj, &root);
		if (!body) return false;
		Diag& d = s_diag[slot];
		UInt32 filter = *(UInt32*)(body + 0x2C);
		UInt8 motion = ((hkpRigidBody*)body)->motion.type;
		UInt32 world = (UInt32)((hkpRigidBody*)body)->pWorld;
		if (body != d.lastBody || motion != d.lastMotion || world != d.lastWorld) {
			Log("flight body: s%d veh %08X body %p motion %u->%u world %08X->%08X z %.0f bumped %u",
				slot, b->vehRefID, body, d.lastMotion, motion, d.lastWorld, world,
				veh->position.z, Drivables::OneBody::IsBumped(b->vehRefID));
			d.lastMotion = motion;
			d.lastWorld = world;
		}
		if (body != d.lastBody) {
			d.lastBody = body;
			d.bodyGen++;
			Log("flight shadow s%d body %p gen %u world %p filter %08X motion %u massInv %g",
				slot, body, d.bodyGen, *(void**)(body + 0x08), filter,
				*(UInt8*)(body + 0xE8), *(float*)(body + 0x1AC));
			d.env = FlightPlanner::YawEnvelope();
			FlightShell::Vec3 mn, mx;
			if (FlightQuery::ReadShapeAabb(proxy, mn, mx)) {
				d.hullMin = mn; d.hullMax = mx;
				d.env = FlightPlanner::ComputeYawEnvelope(mn, mx,
					s_params.maxPitch, s_params.maxRoll);
				Log("flight shadow s%d shell aabb %.1f/%.1f/%.1f..%.1f/%.1f/%.1f "
					"envelope half %.1f z %.1f..%.1f valid %u",
					slot, mn.x, mn.y, mn.z, mx.x, mx.y, mx.z,
					d.env.halfXY, d.env.minZ, d.env.maxZ, d.env.valid ? 1u : 0u);
			}
			else Log("flight shadow s%d shell aabb unresolved, yaw casts stay refused", slot);
		}
		if (slot == 0 && Drivables::UsesHoverBikeThrusters(b->cfg)) {
			FlightShell::Vec3 lo, hi;
			bool valid = FlightQuery::ReadShapeAabb(proxy, lo, hi);
			if (valid != d.env.valid || (valid && (lo.x != d.hullMin.x || lo.y != d.hullMin.y
				|| lo.z != d.hullMin.z || hi.x != d.hullMax.x || hi.y != d.hullMax.y || hi.z != d.hullMax.z))) {
				++d.bodyGen;
				d.hullMin = lo; d.hullMax = hi;
				d.env = valid ? FlightPlanner::ComputeYawEnvelope(lo, hi, s_params.maxPitch, s_params.maxRoll)
					: FlightPlanner::YawEnvelope();
			}
		}
		const float* xf = (const float*)(body + 0xF0);
		const float* lv = (const float*)(body + 0x1B0);
		float pub = Drivables::kHavokPerGameVel * 70.0f * Drivables::s_hkImpScale;
		if (pub <= 0) return false;
		s.hasBody = true;
		s.powered = b->engineDemand.running;
		s.proxyRefID = proxy->refID;
		s.tokens.bodyGeneration = d.bodyGen;
		s.tokens.world = (UInt32)*(void**)(body + 0x08);
		s.tokens.filter = filter;
		s.tokens.ownerSession = (UInt32)(slot + 1);
		s.tokens.direction = b->audio.frame.prevDirection >= 0 ? 1u : 2u;
		s.position.x = xf[12] * FlightShell::kGameUnitsPerHavokPos;
		s.position.y = xf[13] * FlightShell::kGameUnitsPerHavokPos;
		s.position.z = xf[14] * FlightShell::kGameUnitsPerHavokPos;
		d.landingPose.position = s.position;
		d.landingPose.scale = root ? root->m_transformWorld.scale : 0;
		for (unsigned axis = 0; axis < 3; axis++)
			for (unsigned component = 0; component < 3; component++)
				d.landingPose.basis[axis * 3 + component] = xf[axis * 4 + component];
		s.yaw = b->heading;
		//combined tilt of the shell from the transform, the (2,2) element is cos(tilt)
		//in either row or column convention, presentation lean never enters the planner
		float cz = HoverDynamics::Clamp(xf[10], -1.0f, 1.0f);
		s.pitch = std::acos(cz);
		s.roll = 0;
		s.velocity.x = lv[0] / pub;
		s.velocity.y = lv[1] / pub;
		s.velocity.z = lv[2] / pub;
		s.yawRate = b->hoverMotion.yawRate;
		//the drive sim's commanded world velocity is the request, the planner bounds
		//and caps it against what the shell can prove
		s.requestedVelocity.x = b->planarMotion.fvWX;
		s.requestedVelocity.y = b->planarMotion.fvWY;
		s.requestedVelocity.z = 0;
		s.requestedYawRate = b->hoverMotion.yawRate;
		s.verticalCommand = b->hoverVertCmd;
		if (Drivables::IsVtolAircraft(b->cfg)) {
			RotorDynamics::Output rotor = Drivables::Rotorcraft::Get(b->vehRefID);
			s.rotorSpeed = rotor.speed;
			s.rotorFlight = rotor.flight;
			bool airborne = !b->flight.supportContactValid
				|| b->flight.supportAge > FlightPlanner::kSupportGraceSeconds
				|| b->flight.supportGap > 48.0f * proxy->scale;
			RotorcraftDamage::Performance damage = RotorcraftDamage::Evaluate(
				b->engineDemand.healthFraction, b->rotorDamageTime, rotor.speed, airborne, b->vehRefID);
			s.liftEfficiency = damage.lift;
			s.yawDisturbance = damage.yaw;
		}
		s.occupantCount = 0;	//occupant filter unproven, shell casts only
		outProxy = proxy;
		return true;
	}

	static void LogSession(int slot, Drivables::VehicleSessionState* b,
		const Command& cmd, const State& st, float dt)
	{
		Diag& d = s_diag[slot];
		if (cmd.mode != d.lastMode) {
			Log("flight shadow s%d mode %u -> %u cap %.1f rise %.0f firstObs %.0f traffic %08X",
				slot, d.lastMode, cmd.mode, cmd.speedCap, st.plan.rise,
				st.firstObstructionGu, st.trafficRefID);
			d.lastMode = (UInt8)cmd.mode;
		}
		if (st.landing != d.lastLanding) {
			Log("vertibird settle %08X: phase %u -> %u gap %.1f age %.2f input %.2f vz %.2f",
				b->vehRefID, d.lastLanding, (UInt32)st.landing, st.supportGap,
				st.supportAge, st.snap.verticalCommand, st.snap.velocity.z);
			d.lastLanding = (UInt8)st.landing;
		}
		d.landingLogWait -= dt;
		if (st.landingSite.status != d.lastLandingSite && d.landingLogWait <= 0) {
			Log("vertibird landing site %08X: %u -> %u wheels %u mask %X slope %.1f uneven %.1f spread %.1f gap %.1f age %.2f",
				b->vehRefID, d.lastLandingSite, (UInt32)st.landingSite.status,
				(UInt32)st.landingSite.supportedWheels, (UInt32)st.landingSite.supportMask, st.landingSite.slopeDegrees,
				st.landingSite.unevenGu, st.landingSite.wheelSpreadGu, st.landingSite.gap, d.landingAge);
			d.lastLandingSite = (UInt8)st.landingSite.status;
			d.landingLogWait = 1.0f;
		}
		d.logTimer += dt;
		if (d.logTimer < 1.0f) return;
		d.logTimer = 0;
		if (s_params.minimumHullGap > 0 && st.supportGap < 300.0f) {
			Log("vertibird settle %08X: phase %u gap %.1f floor %.1f locked %.1f age %.2f "
				"input %.2f vz %.2f out %.2f accel %.2f safety %u gated %u normal %.2f/%.2f/%.2f traffic %08X",
				b->vehRefID, (UInt32)st.landing, st.supportGap, s_params.minimumHullGap,
				s_params.landingHullGap, st.supportAge, st.snap.verticalCommand,
				st.snap.velocity.z, cmd.linearVelocity.z, cmd.verticalAccel,
				st.safetyBlocked, s_params.clearanceGated, st.safetyNormal.x,
				st.safetyNormal.y, st.safetyNormal.z, st.trafficRefID);
		}
		float avg = d.casts ? d.microsSum / (float)d.casts : 0;
		Log("flight shadow s%d mode %u casts %u/%uf avg %.0fus max %.0fus invalid %u "
			"gap %.1f rigdrop %.1f age %.2f cap %.1f rej %08X selfleak %u traffic %u defer %u",
			slot, cmd.mode, d.casts, d.frames, avg, d.microsMax, d.invalid,
			st.supportGap, b->mountSuspension.hkRigDrop, st.supportAge, cmd.speedCap,
			d.rejectUnion, d.selfLeaks, d.traffic, cmd.deferrals);
		static const char* const kKinds[5] = {"support", "safety", "route", "occupant", "overlap"};
		char kinds[320];
		int at = 0;
		for (int k = 0; k < 5; ++k)
			if (d.kindCount[k] && at < (int)sizeof(kinds))
				at += std::snprintf(kinds + at, sizeof(kinds) - at, " %s %u/%.0f/%.0f hits %.1f layers %08X", kKinds[k], d.kindCount[k],
					d.kindSum[k] / d.kindCount[k], d.kindMax[k], (float)d.kindHits[k] / d.kindCount[k], d.kindLayers[k]);
		if (!at) kinds[0] = 0;
		Log("flight cost s%d:%s | support frames %u %.0f/%.0f plain %u %.0f/%.0f | survey %u %.0f/%.0f | tick %.0f/%.0f us",
			slot, kinds, d.supportFrames, d.supportFrames ? d.supportFrameSum / d.supportFrames : 0, d.supportFrameMax,
			d.plainFrames, d.plainFrames ? d.plainFrameSum / d.plainFrames : 0, d.plainFrameMax,
			d.surveys, d.surveys ? d.surveySum / d.surveys : 0, d.surveyMax, d.frames ? d.tickSum / d.frames : 0, d.tickMax);
		for (int k = 0; k < 5; ++k) d.kindCount[k] = d.kindHits[k] = d.kindLayers[k] = 0, d.kindSum[k] = d.kindMax[k] = 0;
		d.supportFrames = d.plainFrames = d.surveys = 0;
		d.supportFrameSum = d.supportFrameMax = d.plainFrameSum = d.plainFrameMax = 0;
		d.surveySum = d.surveyMax = d.tickSum = d.tickMax = 0;
		if (slot == 0 && Drivables::UsesHoverBikeThrusters(b->cfg)) {
			const auto& camera = Drivables::DrivingCameraClearance::Read();
			Log("hoverbike flow: measured %.2f requested %.2f published %.2f candidate %u budget %u finalVeto %u invalid %u localMoves %u slides %u steps %u hit %08X normal %.2f/%.2f/%.2f camera %u %.1f/%.1f queries %u radius %.1f/%.1f steer %.2f yaw %.2f/%.2f slip %.2f",
				std::hypot(st.snap.velocity.x, st.snap.velocity.y),
				std::hypot(st.snap.requestedVelocity.x, st.snap.requestedVelocity.y),
				std::hypot(cmd.linearVelocity.x, cmd.linearVelocity.y), st.plan.candidate,
				s_sched.castsIssued, d.publishRefused, d.publishInvalid, d.localMoves, d.contactSlides, d.contactSteps, d.lastPublishRef,
				d.lastPublishNormal.x, d.lastPublishNormal.y, d.lastPublishNormal.z, camera.status,
				camera.published, camera.desired, camera.queries, camera.sphereRadius, camera.nearRadius,
				b->actions.steer, st.snap.requestedYawRate, cmd.yawRate,
				-st.snap.velocity.x * std::cos(st.snap.yaw) + st.snap.velocity.y * std::sin(st.snap.yaw));
			d.publishRefused = d.publishInvalid = d.localMoves = 0;
			d.contactSlides = d.contactSteps = 0;
			d.lastPublishRef = 0; d.lastPublishNormal = {};
		}
		d.frames = 0;
		d.casts = 0;
		d.invalid = 0;
		d.traffic = 0;
		d.selfLeaks = 0;
		d.rejectUnion = 0;
		d.microsSum = 0;
		d.microsMax = 0;
	}

	static void ApplyDodge(Drivables::VehicleSessionState& b, TESObjectREFR* proxy,
		const Snapshot& snap, Command& cmd, bool reserved, float dt)
	{
		auto& dodge = b.hoverDodge;
		if (!HoverBikeDodge::Busy(dodge)) return;
		bool allowed = reserved && b.driveActive && !b.passiveMotion && b.engineDemand.running
			&& Drivables::UsesHoverBikeThrusters(b.cfg) && b.cfg.hoverRigidFlight
			&& std::isfinite(dt) && dt > 0 && dt <= .2f
			&& (cmd.mode == FlightPlanner::kCruise || cmd.mode == FlightPlanner::kClimbing)
			&& (s_params.hoverbikeContact
				|| (!b.flight.safetyBlocked && !b.flight.safetyUnproven && !b.flight.safetyOverlap));
		if (dodge.pending) HoverBikeDodge::Aim(dodge, snap.yaw, snap.velocity,
			b.cfg.hoverDodgeDistance, b.cfg.hoverDodgeCooldown);
		if (allowed && dodge.active && dodge.remaining <= 0) {
			//normal motion now damps the residual side speed through its own fresh casts
			HoverBikeDodge::Cancel(dodge);
			return;
		}
		if (!allowed) {
			if (dodge.active) {
				float side = cmd.linearVelocity.x * dodge.rightX + cmd.linearVelocity.y * dodge.rightY;
				cmd.linearVelocity.x -= side * dodge.rightX;
				cmd.linearVelocity.y -= side * dodge.rightY;
			}
			HoverBikeDodge::Cancel(dodge);
			return;
		}
		HoverBikeDodge::State proposed = dodge;
		float forward = cmd.linearVelocity.x * -dodge.rightY + cmd.linearVelocity.y * dodge.rightX;
		proposed.forwardX = -dodge.rightY * forward;
		proposed.forwardY = dodge.rightX * forward;
		auto velocity = HoverBikeDodge::Velocity(proposed, cmd.linearVelocity.z, dt);
		float horizon = dodge.pending ? HoverBikeDodge::kBurstSeconds : dodge.remaining;
		bool clear = true;
		for (unsigned step = 0; step < (s_params.hoverbikeContact ? 0u : HoverBikeDodge::kCastReserve); ++step) {
			FlightShell::CastRequest request;
			request.kind = FlightShell::kCastSafety;
			request.shape = FlightShell::kShapeYawEnvelope;
			request.startPos = snap.position;
			float seconds = step ? dt : horizon;
			request.sweepSeconds = seconds;
			request.endPos = {snap.position.x + velocity.x * seconds * FlightShell::kGameUnitsPerMetre,
				snap.position.y + velocity.y * seconds * FlightShell::kGameUnitsPerMetre,
				snap.position.z + velocity.z * seconds * FlightShell::kGameUnitsPerMetre};
			FlightShell::CastResult result;
			FlightQuery::Execute(proxy, request, result, s_queryParams);
			FlightPlanner::SchedulerNoteIssued(s_sched, 1);
			if (!HoverBikeDodge::Clear(result)) { clear = false; break; }
		}
		if (!clear) {
			if (dodge.active) {
				float side = cmd.linearVelocity.x * dodge.rightX + cmd.linearVelocity.y * dodge.rightY;
				cmd.linearVelocity.x -= side * dodge.rightX;
				cmd.linearVelocity.y -= side * dodge.rightY;
			}
			Log("hoverbike dodge: %08X corridor blocked", b.vehRefID);
			HoverBikeDodge::Cancel(dodge);
			return;
		}
		if (dodge.pending) Log("hoverbike dodge: %08X %s", b.vehRefID, dodge.direction < 0 ? "left" : "right");
		dodge.forwardX = proposed.forwardX;
		dodge.forwardY = proposed.forwardY;
		cmd.linearVelocity.x = velocity.x;
		cmd.linearVelocity.y = velocity.y;
		cmd.yawRate = 0;
		HoverBikeDodge::Commit(dodge, dt);
	}

	static void CheckPublication(Drivables::VehicleSessionState& b, TESObjectREFR* proxy,
		const Snapshot& snap, Command& cmd, float dt, unsigned budget = HoverBikeContact::kCastReserve)
	{
		auto& d = s_diag[0];
		auto result = HoverBikeContact::Resolve(d.contactRide, snap, b.flight.safetyHit, s_params, cmd, dt,
			[&](const FlightShell::CastRequest& rq, FlightShell::CastResult& hit) {
				FlightQuery::Execute(proxy, rq, hit, s_queryParams);
				FlightPlanner::SchedulerNoteIssued(s_sched, 1);
			}, budget);
		d.contactSlides += result.slide;
		d.contactSteps += result.step;
		d.publishRefused += result.blocked;
		d.publishInvalid += result.invalid;
		if (result.contacts) { d.lastPublishRef = result.ref; d.lastPublishNormal = result.normal; }
		if (std::hypot(cmd.linearVelocity.x, cmd.linearVelocity.y) > .01f) ++d.localMoves;
		if (result.blocked || result.invalid) HoverBikeDodge::Cancel(b.hoverDodge);
	}

	static void Configure(int i, Drivables::VehicleSessionState* b)
	{
		s_params = MakeParams();
		const State& st = b->flight;
		//player ascend raises the flight gap target, the support cast reaches
		//deeper so altitude never outranges its own ground datum
		float ascend = i == 0 ? Drivables::HoverAscendLift() : 0;
		s_params.desiredHullGap = b->cfg.hoverHeight + ascend;
		//a wound-down ascend target must not shrink the cast under a still-high
		//craft, the datum covers the measured height all the way down
		float castCover = ascend > 0 ? ascend : 0;
		if (st.supportEverSeen && st.supportGap + 400.0f > castCover)
			castCover = st.supportGap + 400.0f;
		else if (!st.supportEverSeen)
			castCover = b->cfg.hoverHeight + b->cfg.ascendMax;	//no datum yet, cover the ceiling
		s_params.supportCastDepth = FlightPlanner::kSupportCastDepthGu + castCover;
		s_params.supportChild = (std::int8_t)b->cfg.flightSupportChild;
		//the corridor proves the next seconds near the ground, a rotorcraft at full-speed
		//clearance has nothing to prove and other aircraft up there are never traffic
		bool clearRotorcraft = Drivables::IsVtolAircraft(b->cfg)
			&& (!b->flight.supportContactValid || b->flight.supportGap >= kFullSpeedClearance);
		s_params.clearanceGated = b->cfg.flightAvoidance != 0 && !clearRotorcraft;
		s_params.intermediateSpeedFraction = Drivables::UsesHoverBikeThrusters(b->cfg)
			? b->cfg.hoverObstacleSpeed : .5f;
		s_params.absoluteHold = b->cfg.ascendHold != 0;
		s_params.rotorcraft = Drivables::IsVtolAircraft(b->cfg);
		s_params.landingFootprintRequired = s_params.rotorcraft;
		bool gearDown = false;
		s_params.minimumHullGap = Drivables::IsVtolAircraft(b->cfg)
			? Drivables::OneBody::GearMinimumGap(b->vehRefID, &gearDown) : 0;
		s_params.landingHullGap = gearDown ? s_params.minimumHullGap : 0;
		//an absolute craft's gap target is its ceiling, not a follow height
		if (s_params.absoluteHold)
			s_params.desiredHullGap = b->cfg.hoverHeight + b->cfg.ascendMax;
		s_params.maxPlanarSpeed = FlightPlanner::kMaxPlanarSpeed;
		float boostRatio = HoverBikePolish::BoostRatio(b->cfg.power, b->cfg.boostPower,
			b->boostActive && Drivables::BoostsInFlight(b->cfg), b->cfg.boostRatioCap);
		//a rotorcraft earns its profile's top speed with clearance: the planner's cap
		//exists so the casts can prove the next seconds near the ground, which they
		//have nothing to prove high up. stepped so a drifting cap does not replan each frame
		if (Drivables::IsVtolAircraft(b->cfg)) {
			//a boost lifts the top end only, near the ground the proven cap holds
			float top = b->cfg.topSpeed / FlightShell::kGameUnitsPerMetre * (i ? Drivables::s_cfgGlobal.aiAirSpeedScale : 1.0f)
				* boostRatio;
			float gap = b->flight.supportContactValid ? b->flight.supportGap : kFullSpeedClearance;
			float t = (gap - kLowSpeedClearance) / (kFullSpeedClearance - kLowSpeedClearance);
			if (t < 0) t = 0; else if (t > 1) t = 1;
			float cap = FlightPlanner::kMaxPlanarSpeed + (top - FlightPlanner::kMaxPlanarSpeed) * t;
			if (cap > s_params.maxPlanarSpeed)
				s_params.maxPlanarSpeed = std::floor(cap / kSpeedCapStep) * kSpeedCapStep;
		}
		else s_params.maxPlanarSpeed *= boostRatio;
		//spool character comes from the profile, heavy craft earn their speed
		if (b->cfg.maxForceX > 0.5f) {
			s_params.planarAccel = HoverBikePolish::Acceleration(b->cfg.maxForceX, boostRatio);
			s_params.brakeAccel = b->cfg.maxForceX * 2.0f;
		}
		s_params.hoverbikeFlow = i == 0 && Drivables::UsesHoverBikeThrusters(b->cfg) && b->cfg.hoverRigidFlight;
		s_params.hoverbikeContact = s_params.hoverbikeFlow;
		s_params.baseAcceleration = b->cfg.maxForceX;
		s_params.boostRatio = boostRatio;
		if (s_params.hoverbikeFlow) {
			s_params.maxPlanarSpeed = b->cfg.topSpeed / FlightShell::kGameUnitsPerMetre * boostRatio;
			s_params.supportMinNormalZ = HoverBikeContact::kSlopeNormal;
		}
	}

	void UpdateAll(float dt)
	{
		if (!(FlightQuery::Capabilities() & FlightQuery::kCapExactCast)) {
			HoverBikeDodge::Cancel(Bank(0)->hoverDodge);
			return;
		}
		TESObjectREFR* proxy[kSlots] = {};
		Snapshot snap[kSlots];
		FlightPlanner::SessionNeed needs[kSlots];
		bool live[kSlots] = {};
		bool landingDue[kSlots] = {};
		FlightPlanner::SchedulerBeginFrame(s_sched);
		for (int i = 0; i < kSlots; i++) {
			Drivables::VehicleSessionState* b = Bank(i);
			State& st = b->flight;
			bool eligible = b->driveActive && b->cfg.hoverBike
				&& (b->cfg.hoverFlightShadow || b->cfg.hoverRigidFlight)
				&& (b->hkLive || b->hkFollowLive);
			if (!eligible || !BuildSnapshot(i, b, proxy[i], snap[i])) {
				s_diag[i].contactRide = HoverBikeContact::State();
				if (b->flightAuthority) Log("flight authority end s%d, session gate", i);
				s_diag[i].lastLanding = FlightPlanner::kLandingNone;
				s_diag[i].landingHull = 0;
				s_diag[i].landingAge = 1.0e6f;
				s_diag[i].landingResult = LandingFootprint::Result();
				b->flightAuthority = false;
				b->flightCmdValid = false;
				HoverBikeDodge::Cancel(b->hoverDodge);
				if (eligible) {
					//an eligible session with no resolvable hull must be visible,
					//a silent gate hid the first shadow round entirely
					s_diag[i].logTimer += dt;
					if (s_diag[i].logTimer >= 1.0f) {
						s_diag[i].logTimer = 0;
						Log("flight shadow s%d hull unresolved, proxy %08X follower %08X",
							i, b->hkProxyID, b->hkFollowID);
					}
				}
				if (st.mode != FlightPlanner::kAwaitingBody) st = State();
				continue;
			}
			live[i] = true;
			if (!FlightPlanner::SameTokens(st.tokens, snap[i].tokens))
				HoverBikeDodge::Cancel(b->hoverDodge);
			Diag& d = s_diag[i];
			bool landingEligible = Drivables::IsVtolAircraft(b->cfg)
				&& (FlightQuery::Capabilities() & FlightQuery::kCapEnvelopeCast)
				&& FlightPlanner::ValidSnapshot(snap[i]) && std::isfinite(dt) && dt > 0 && dt <= 0.2f
				&& LandingFootprint::Valid(d.landingPose);
			if (!landingEligible || d.landingHull != b->vehRefID
				|| !FlightPlanner::SameTokens(d.landingTokens, snap[i].tokens)) {
				d.landingAge = 1.0e6f;
				d.landingResult = LandingFootprint::Result();
			}
			else d.landingAge += dt;
			bool nearLanding = !st.supportEverSeen
				|| st.supportGap < LandingFootprint::kSurveyHeightGu * d.landingPose.scale;
			landingDue[i] = landingEligible && nearLanding && !st.overlapProbePending
				&& st.mode != FlightPlanner::kStartOverlap
				&& std::hypot(snap[i].velocity.x, snap[i].velocity.y) <= 18.0f
				&& (d.landingAge >= LandingFootprint::kSurveySeconds
					|| !LandingFootprint::Current(d.landingMeasuredPose, d.landingPose, d.landingAge));
			Configure(i, b);
			FlightPlanner::Needs n = FlightPlanner::QueryNeeds(st, s_params, snap[i]);
			needs[i].key = snap[i].proxyRefID;
			needs[i].overlapVerify = n.overlapVerify;
			needs[i].supportDue = n.supportDue;
			needs[i].candidateReserve = n.candidateReserve;
		}
		int landingSlot = -1;
		for (unsigned n = 0; n < kSlots; n++) {
			unsigned slot = (s_landingCursor + n) % kSlots;
			if (!landingDue[slot]) continue;
			landingSlot = (int)slot;
			s_landingCursor = (slot + 1) % kSlots;
			break;
		}
		FlightPlanner::SessionGrant grants[kSlots];
		bool dodgeDue = live[0] && HoverBikeDodge::Busy(Bank(0)->hoverDodge)
			&& (FlightQuery::Capabilities() & FlightQuery::kCapEnvelopeCast)
			&& (FlightQuery::Capabilities() & FlightQuery::kCapStartOverlapClassify);
		bool publishDue = live[0] && Bank(0)->cfg.hoverRigidFlight
			&& Drivables::UsesHoverBikeThrusters(Bank(0)->cfg);
		unsigned liveCount = 0;
		for (bool present : live) liveCount += present;
		unsigned landingReserve = landingSlot >= 0 ? LandingFootprint::kWheelCount : 0;
		//optional step attempts yield to aircraft surveys and rotating support
		unsigned publishReserve = publishDue ? HoverBikeContact::CastBudget(liveCount, landingReserve) : 0;
		unsigned reserved = landingReserve + publishReserve
			+ (dodgeDue && !publishDue ? HoverBikeDodge::kCastReserve : 0);
		FlightPlanner::SchedulerPlan(s_sched, needs, kSlots, grants, reserved);
		unsigned committed = reserved;
		for (int i = 0; i < kSlots; ++i) committed += grants[i].tokens;
		unsigned spare = committed < FlightPlanner::kFrameCastCeiling
			? FlightPlanner::kFrameCastCeiling - committed : 0;
		for (int i = 0; i < kSlots; i++) {
			if (!live[i]) continue;
			Drivables::VehicleSessionState* b = Bank(i);
			State& st = b->flight;
			LARGE_INTEGER tickStart, tickEnd, qpcRate;
			QueryPerformanceCounter(&tickStart);
			Configure(i, b);
			s_queryParams.allowActorImpact = s_params.hoverbikeFlow;
			s_queryParams.hoverContact = s_params.hoverbikeContact;
			s_queryParams.supportMinNormalZ = s_params.supportMinNormalZ;
			s_queryParams.excludeRefID[0] = b->vehRefID;
			s_queryParams.excludeRefID[1] = i ? b->aiNpc.RefID() : 0x14;	//driver
			s_queryParams.envelopeHalfXY = s_diag[i].env.valid ? s_diag[i].env.halfXY : 0;
			s_queryParams.envelopeMinZ = s_diag[i].env.minZ;
			s_queryParams.envelopeMaxZ = s_diag[i].env.maxZ;
			UInt32 count = FlightPlanner::BeginFrame(st, s_params, snap[i],
				grants[i].admitted ? grants[i].tokens : 0);
			FlightPlanner::SchedulerNoteIssued(s_sched, count);
			Diag& d = s_diag[i];
			d.frames++;
			if (i == landingSlot && st.admitted) {
				LARGE_INTEGER surveyStart, surveyEnd;
				QueryPerformanceCounter(&surveyStart);
				unsigned issued = FlightQuery::LandingSurvey(proxy[i], d.landingPose,
					d.landingResult, s_queryParams);
				QueryPerformanceCounter(&surveyEnd);
				QueryPerformanceFrequency(&qpcRate);
				float surveyMicros = (float)((double)(surveyEnd.QuadPart - surveyStart.QuadPart) * 1.0e6 / (double)qpcRate.QuadPart);
				d.surveys++;
				d.surveySum += surveyMicros;
				if (surveyMicros > d.surveyMax) d.surveyMax = surveyMicros;
				FlightPlanner::SchedulerNoteIssued(s_sched, issued);
				d.landingMeasuredPose = d.landingPose;
				d.landingTokens = snap[i].tokens;
				d.landingHull = b->vehRefID;
				d.landingAge = 0;
			}
			st.landingSite = LandingFootprint::Result();
			if (st.admitted && s_params.landingFootprintRequired
				&& d.landingHull == b->vehRefID && FlightPlanner::SameTokens(d.landingTokens, snap[i].tokens)
				&& LandingFootprint::Current(d.landingMeasuredPose, d.landingPose, d.landingAge)) {
				st.landingSite = d.landingResult;
				if (st.landingSite.status == LandingFootprint::kSafe
					|| st.landingSite.status == LandingFootprint::kSlope || st.landingSite.status == LandingFootprint::kUneven)
					st.landingSite.gap = d.landingPose.position.z - d.landingResult.restOriginZ
						+ LandingFootprint::kRestGap * d.landingPose.scale;
			}
			UInt32 r = 0;
			float frameMicros = 0;
			bool supportFrame = false;
			for (;;) {
			for (; r < count; r++) {
				FlightShell::CastResult res;
				FlightShell::CastRequest rq = st.requests[r];
				//exact-shape casts only exist for fixed orientation, and the truth for
				//the current orientation is the live transform. synthesised yaw would
				//be 90 degrees off on the x-forward follower hull
				if (rq.shape == FlightShell::kShapeExactLive) rq.useLiveOrientation = true;
				FlightQuery::Execute(proxy[i], rq, res, s_queryParams);
				FlightPlanner::ConsumeResult(st, s_params, r, res);
				d.casts++;
				if (!res.valid) d.invalid++;
				if (res.trafficVeto) d.traffic++;
				if (res.rejectMask & FlightShell::kReject_SourceGroup) d.selfLeaks++;
				d.rejectUnion |= res.rejectMask;
				d.microsSum += res.queryMicros;
				if (res.queryMicros > d.microsMax) d.microsMax = res.queryMicros;
				if (rq.kind < 5) {
					d.kindCount[rq.kind]++;
					d.kindHits[rq.kind] += res.hitCount;
					d.kindLayers[rq.kind] |= res.layerMask;
					d.kindSum[rq.kind] += res.queryMicros;
					if (res.queryMicros > d.kindMax[rq.kind]) d.kindMax[rq.kind] = res.queryMicros;
				}
				frameMicros += res.queryMicros;
				supportFrame |= rq.kind == FlightShell::kCastSupport;
			}
				unsigned added = FlightPlanner::ContinueCandidates(st, s_params, spare);
				if (!added) break;
				spare -= added;
				count += added;
				FlightPlanner::SchedulerNoteIssued(s_sched, added);
			}
			Command cmd = s_params.hoverbikeContact
				? HoverBikeContact::Prepare(d.contactRide, st, s_params, dt)
				: FlightPlanner::FinishFrame(st, s_params, dt);
			if (i == 0) {
				ApplyDodge(*b, proxy[i], snap[i], cmd, dodgeDue, dt);
				if (publishDue && st.admitted) CheckPublication(*b, proxy[i], snap[i], cmd, dt, publishReserve);
			}
			if (Drivables::IsBalloon(b->cfg)) Drivables::Balloon::Command(*b, snap[i], cmd, dt);
			if (Drivables::IsHangGlider(b->cfg)) Drivables::HangGlider::Command(*b, snap[i], cmd, dt);
			//with rigid flight on the command is banked for the follower's apply
			//pass, otherwise it is diagnostic only
			b->flightCmd = cmd;
			b->flightCmdValid = true;
			bool authority = b->cfg.hoverRigidFlight
				&& cmd.mode != FlightPlanner::kAwaitingBody;
			if (authority != b->flightAuthority)
				Log("flight authority %s s%d mode %u cap %.1f",
					authority ? "begin" : "end", i, cmd.mode, cmd.speedCap);
			b->flightAuthority = authority;
			QueryPerformanceCounter(&tickEnd);
			QueryPerformanceFrequency(&qpcRate);
			float tickMicros = (float)((double)(tickEnd.QuadPart - tickStart.QuadPart) * 1.0e6 / (double)qpcRate.QuadPart);
			d.tickSum += tickMicros;
			if (tickMicros > d.tickMax) d.tickMax = tickMicros;
			(supportFrame ? d.supportFrames : d.plainFrames)++;
			(supportFrame ? d.supportFrameSum : d.plainFrameSum) += frameMicros;
			float& frameMax = supportFrame ? d.supportFrameMax : d.plainFrameMax;
			if (frameMicros > frameMax) frameMax = frameMicros;
			LogSession(i, b, cmd, st, dt);
		}
	}
}

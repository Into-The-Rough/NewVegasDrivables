#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "WheelClearance.h"
#include "WheelGuardRange.h"
#include "BicycleGroundFit.h"
#include "WheelchairGround.h"
#include "ChassisPresentation.h"
#include "SceneApi.h"
#include "PuncturedTyre.h"
#include "WheelClearanceQueries.h"
#include "WheelGuardDiagnostics.h"
#include "ContactSampling.h"
#include "SuspensionRuntime.h"
#include "RestingVehicle.h"
#include "Log.h"
#include "../dynamics/TyreDeformation.h"
#include <cmath>

namespace Drivables
{
	bool HkActive();
	bool WheelClearancePlayerTelemetry();
	UInt32 DrivablesFrame();
	float Approach(float v, float target, float speed, float dt);
	float SupportHullReach(UInt32 id);
	extern float s_dbgHullClip, s_dbgHullPost;
	void TraceWheelTravelEnvelope(TESObjectREFR* veh, UInt8* root,
		const SuspensionWheelVisualFrame& visual, bool authorityPose,
		const char* authorityFailure, float dt);
	void TraceSuspensionRenderShadow(TESObjectREFR* veh,
		const SuspensionWheelVisualFrame& visual, const float postClearance[4],
		const bool postValid[4], float dt);
}
namespace Drivables::WheelClearance
{
	Statistics stats;
	static UInt32 s_guardedCars = 0, s_sparedCars = 0, s_rangeFrames = 0, s_rangeFrame = 0;
	static int s_sparedShown = -1;
	static float s_rangeClock = 0;

	//the first car of a frame closes the frame before, once a second the share spared is logged if it moved
	static void CountRange(bool profile, bool within, float dt)
	{
		UInt32 frame = DrivablesFrame();
		if (frame != s_rangeFrame) {
			s_rangeFrame = frame;
			if (s_rangeClock >= 1.0f && s_rangeFrames) {
				int spared = (int)((float)s_sparedCars / s_rangeFrames + 0.5f), guarded = (int)((float)s_guardedCars / s_rangeFrames + 0.5f);
				if (spared != s_sparedShown) {
					s_sparedShown = spared;
					Log("wheel guard: %d cars corrected, %d past %.0f units keep their suspension pose", guarded, spared, WheelGuardRange::kRange);
				}
				s_guardedCars = s_sparedCars = s_rangeFrames = 0;
				s_rangeClock = 0;
			}
			++s_rangeFrames;
			s_rangeClock += dt;
		}
		if (profile) ++(within ? s_guardedCars : s_sparedCars);
	}
	//how far the render may be dropped to meet the face the vehicle is lying on
	constexpr float kTumbleMaxDrop = 150.0f;
	void Correct(State& history, const Config& c, const Scene& scene,
		const Motion& motion, const Suspension& suspension,
		const ChassisPresentation::State& chassis, const SuspensionContactFrame& suspensionFrame,
		SuspensionWheelVisualFrame& wheelVisual, bool authorityPose, const char* authorityFailure)
	{
		TESObjectREFR* veh = scene.vehicle;
		TESObjectREFR* pc = scene.ignore;
		UInt8* root = scene.root;
		UInt32 fi = scene.filterInfo;
		float dt = scene.dt;
		float sinA = motion.sinHeading, cosA = motion.cosHeading, velX = motion.forward;
		float railBody = suspension.railBody, rolloverHullClip = suspension.hullClip;
		bool rolloverActive = motion.rolloverActive;
		UInt8** wheelNode = wheelVisual.node;
		bool* wheelHit = wheelVisual.hit;
		float* wheelGround = wheelVisual.ground;
		float* wheelSupport = wheelVisual.support;
		float* wheelRail = wheelVisual.rail;
		int wheelCount = wheelVisual.count;
		bool widthGuardProfile = UsesWheelWidthGuard(c);
		if (WheelClearancePlayerTelemetry())
			WheelGuardDiagnostics::ResetFrame();
		bool guardRange = WheelGuardRange::Within(&veh->position.x, pc ? &pc->position.x : nullptr);
		CountRange(widthGuardProfile && HkActive(), guardRange, dt);
		bool wheelGuardActive = widthGuardProfile && HkActive()
			&& !motion.flight && !motion.rollover && guardRange;
		bool measureWheelGuard = wheelGuardActive && WheelClearancePlayerTelemetry();
		GroundQueryStats wheelGuardQueriesBefore;
		LARGE_INTEGER wheelGuardStart = {};
		UInt32 wheelGuardBaseID = veh->baseForm ? veh->baseForm->refID : 0;
		if (measureWheelGuard)
			WheelGuardDiagnostics::Begin(veh->refID, wheelGuardBaseID,
				wheelGuardQueriesBefore, wheelGuardStart);
		//choose rubber contact from the suspension pose, before clearance-only wheel
		//or chassis shifts. feeding those shifts back into contact releases a loaded tyre.
		for (int w = 0; w < wheelCount; w++) {
			NiNode* rig = PuncturedTyre::Find((NiAVObject*)wheelNode[w]);
			if (!rig) continue;
			NiVector3 normal = { 0, 0, 1 };
			float contact = 0;
			WheelClearanceProbe probe;
			float radius = (w < 2 ? c.wheelRadF : c.wheelRadR) - PuncturedTyre::Drop(rig, suspension.deflate[w]);
			float halfWidth = w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR;
			if (halfWidth <= 0) halfWidth = PuncturedTyre::HalfWidth(rig);
			if (suspension.deflate[w] > 0 && wheelHit[w] && !motion.airborne && !rolloverActive
				&& MeasureWheelCentreSupportClearance((NiAVObject*)wheelNode[w], veh, pc, fi,
					radius, halfWidth, probe) && probe.ground.valid) {
				normal = probe.ground.normal;
				NiVector3 point = { probe.supportX, probe.supportY,
					probe.groundZ + history.wheelClearanceLift };
				contact = PuncturedTyre::Contact(rig, suspension.deflate[w], point, normal)
					* TyreDeformation::Unit(wheelSupport[w]);
			}
			PuncturedTyre::Blend(rig, suspension.deflate[w], contact, normal, dt);
		}
		float tyreRadius[6];
		for (int w = 0; w < 6; w++) tyreRadius[w] = w < 2 ? c.wheelRadF : c.wheelRadR;
		for (int w = 0; w < wheelCount; w++)
			if (suspension.deflate[w] > 0)
				tyreRadius[w] = PuncturedTyre::SupportRadius((NiAVObject*)wheelNode[w],
					tyreRadius[w], suspension.deflate[w]);
		BicycleGroundDiagnostics::Trace bicycleTrace(c, scene, motion, wheelVisual, tyreRadius);
		if (BicyclePresentation::Correct(history, c, scene, motion, wheelVisual, tyreRadius, &bicycleTrace.result)) return;
		if (WheelchairGround::Correct(history, c, scene, motion, wheelVisual, tyreRadius)) return;
		float footprintClearance[6] = {};
		bool footprintValid[6] = {};
		WheelClearanceProbe footprintProbe[6];
		WheelClearanceProbe initialProbe[6];
		WheelClearanceProbe finalWidthProbe[6];
		bool finalWidthValid[6] = {};
		if (wheelGuardActive) {
			bool footprintMoving = fabsf(velX) > 0.02f;
			float travelDirection = velX < 0 ? -1.0f : 1.0f;
			for (int w = 0; w < wheelCount; w++) {
				if (!wheelHit[w] || !wheelNode[w]) continue;
				float radius = tyreRadius[w];
				float halfWidth = w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR;
				bool widthGuard = halfWidth > 0;
				if (!widthGuard
					&& RestZ(wheelNode[w], kWheelNames6[w]) < radius * 0.5f)
					continue;
				NiAVObject* wheelObject = (NiAVObject*)wheelNode[w];
				float presentationZ = widthGuard ? 0 : railBody + wheelRail[w];
				int contactPatch = w < 2 ? w : (c.tandemRear ? 2 + (w & 1) : w);
				GroundContactTrace centreGround;
				if (contactPatch >= 0 && contactPatch < 4)
					centreGround = suspensionFrame.groundTrace[contactPatch];
				initialProbe[w] = MakeWheelCentreProbe(wheelObject, wheelGround[w],
					radius, halfWidth, presentationZ, centreGround);
				if (widthGuard) {
					WheelClearanceProbe centreProbe;
					if (MeasureWheelCentreSupportClearance(wheelObject, veh, pc, fi,
						radius, halfWidth, centreProbe))
						initialProbe[w] = centreProbe;
					else initialProbe[w].derived = true;
				}
				float clearance = initialProbe[w].clearance;
				bool footprintCorrection = false;
				float footprintDirection = (!c.tandemRear || w < 2)
					&& suspensionFrame.footprintDirection[w] != 0
					? suspensionFrame.footprintDirection[w] : travelDirection;
				bool hasPatchEdge = (!c.tandemRear || w < 2)
					&& c.hkPatchSamples >= 3;
				float covered = hasPatchEdge ? c.hkPatchFraction : 0;
				if (footprintMoving || widthGuard) {
					footprintValid[w] = MeasureWheelFootprintClearance(wheelObject,
						veh, pc, fi, sinA * footprintDirection,
						cosA * footprintDirection, radius, halfWidth, covered,
						presentationZ, footprintProbe[w]);
					if (footprintValid[w]) footprintClearance[w]
						= footprintProbe[w].clearance;
					if (footprintValid[w] && footprintClearance[w] < clearance) {
						clearance = footprintClearance[w];
						initialProbe[w] = footprintProbe[w];
						footprintCorrection = true;
					}
				}
				NiNode* parent = wheelObject->m_parent;
				if (!parent) continue;
				float localZWorldZ = parent->m_transformWorld.rotate.cr[2][2]
					* parent->m_transformWorld.scale;
				float correction = authorityPose ? 0
					: HavokBody::WheelGroundTravelCorrection(clearance,
						wheelVisual.appliedTravel[w], wheelVisual.travelCap[w], localZWorldZ);
				float remaining = wheelVisual.travelCap[w] - wheelVisual.appliedTravel[w];
				float postClearance = clearance + correction * localZWorldZ;
				float presentationBudget = widthGuard
					? HavokBody::WheelPresentationWorldBudget(
						wheelVisual.appliedTravel[w], correction,
						wheelVisual.travelCap[w], localZWorldZ,
						c.wheelPresentationCap) : 0;
				float presentation = widthGuard && !authorityPose
					? HavokBody::WheelPresentationCorrection(
						postClearance, localZWorldZ, presentationBudget) : 0;
				float totalTravel = wheelVisual.appliedTravel[w]
					+ correction + presentation;
				wheelVisual.groundCorrection[w] = correction;
				wheelVisual.presentationCorrection[w] = presentation;
				UInt8 residualPasses = 0;
				bool movedWheel = correction > 0 || presentation > 0;
				if (movedWheel)
					wheelNode[w] = NodeWheel(root, kWheelNames6[w],
						w < 2 ? motion.frontAngle : motion.rearAngle, totalTravel);
				if (widthGuard && wheelNode[w]) {
					wheelObject = (NiAVObject*)wheelNode[w];
					WheelClearanceProbe postProbe;
					bool postMeasured = false;
					if (!movedWheel && initialProbe[w].valid) {
						postProbe = initialProbe[w];
						postMeasured = postProbe.valid;
					}
					else postMeasured = MeasureWheelWidthClearance(
						wheelObject, veh, pc, fi, radius, halfWidth, postProbe);
					if (postMeasured)
						postClearance = postProbe.clearance;
					else {
						postProbe = MakeWheelCentreProbe(wheelObject, wheelGround[w],
							radius, halfWidth, 0, centreGround);
						postProbe.derived = true;
						if (footprintValid[w]) {
							WheelClearanceProbe footprintPost = footprintProbe[w];
							if (movedWheel)
								MoveWheelClearanceProbe(footprintPost,
									(correction + presentation) * localZWorldZ);
							KeepWheelClearance(postProbe, footprintPost);
						}
						postClearance = postProbe.clearance;
					}
					for (int residual = 0; !authorityPose
						&& residual < HavokBody::kWheelPresentationRechecks; residual++) {
						float presentationWorld = presentation * localZWorldZ;
						float presentationLeft = HavokBody::WheelPresentationWorldBudget(
							totalTravel, 0, wheelVisual.travelCap[w], localZWorldZ,
							c.wheelPresentationCap - presentationWorld);
						float extra = HavokBody::WheelPresentationCorrection(
							postClearance, localZWorldZ, presentationLeft);
						if (extra <= 0) break;
						residualPasses++;
						presentation += extra;
						totalTravel += extra;
						wheelVisual.presentationCorrection[w] = presentation;
						wheelNode[w] = NodeWheel(root, kWheelNames6[w],
							w < 2 ? motion.frontAngle : motion.rearAngle, totalTravel);
						if (!wheelNode[w]) break;
						wheelObject = (NiAVObject*)wheelNode[w];
						WheelClearanceProbe finalProbe;
						if (MeasureWheelWidthClearance(wheelObject, veh, pc, fi,
							radius, halfWidth, finalProbe)) {
							postProbe = finalProbe;
							postClearance = finalProbe.clearance;
						}
						else {
							MoveWheelClearanceProbe(postProbe, extra * localZWorldZ);
							postClearance = postProbe.clearance;
						}
					}
					finalWidthProbe[w] = postProbe;
					finalWidthValid[w] = postProbe.valid;
				}
				else if (!widthGuard && footprintValid[w]) {
					float worldMove = correction * localZWorldZ;
					footprintClearance[w] += worldMove;
					MoveWheelClearanceProbe(footprintProbe[w], worldMove);
					postClearance = footprintClearance[w] < clearance
						? footprintClearance[w] : clearance + worldMove;
				}
				if (WheelClearancePlayerTelemetry()) {
					if (correction > 0) {
						stats.groundCount++;
						if (correction > stats.groundMax)
							stats.groundMax = correction;
						if (correction >= remaining - 0.001f)
							stats.groundCapped++;
					}
					if (footprintCorrection && correction > 0) {
						stats.footprintCount++;
						if (correction > stats.footprintMax)
							stats.footprintMax = correction;
					}
					if (presentation > 0) {
						stats.presentationCount++;
						float worldPresentation = presentation * localZWorldZ;
						if (worldPresentation > stats.presentationMax)
							stats.presentationMax = worldPresentation;
					}
					if (widthGuard && wheelNode[w]) {
						WheelClearanceProbe postProbe = finalWidthProbe[w];
						WheelGuardTrace& trace = WheelGuardDiagnostics::Sample(w);
						trace.valid = true;
						trace.frame = DrivablesFrame();
						trace.substeps = scene.substeps;
						trace.preProbe = initialProbe[w];
						trace.postProbe = postProbe;
						trace.pre = initialProbe[w].clearance;
						trace.post = postProbe.clearance;
						trace.correction = correction * localZWorldZ;
						trace.presentation = presentation * localZWorldZ;
						trace.radius = radius;
						trace.halfWidth = halfWidth;
						trace.localZWorldZ = localZWorldZ;
						trace.railBody = railBody;
						trace.railWheel = wheelRail[w];
						trace.rigDrop = suspension.rigDrop;
						trace.support = wheelSupport[w];
						trace.rawTravel = wheelVisual.rawTravel[w];
						trace.appliedTravel = wheelVisual.appliedTravel[w];
						trace.groundTravel = correction;
						trace.presentationTravel = presentation;
						trace.travelCap = wheelVisual.travelCap[w];
						trace.presentationCap = presentationBudget;
						trace.residualPasses = residualPasses;
						trace.capSaturated = totalTravel >= wheelVisual.travelCap[w] - 0.001f
							|| (trace.presentationCap > 0
								&& trace.presentation >= trace.presentationCap - 0.001f);
						trace.flight = motion.flight;
						trace.rollover = rolloverActive;
						trace.node = wheelNode[w];
						trace.parent = (UInt8*)((NiAVObject*)wheelNode[w])->m_parent;
						trace.localZ = ((NiAVObject*)wheelNode[w])->m_transformLocal.translate.z;
						trace.restZ = RestZ(wheelNode[w], kWheelNames6[w]);
						WheelCentreClearance((NiAVObject*)wheelNode[w], wheelGround[w],
							radius, halfWidth, 0, &trace.scale, &trace.axisZ);
					}
				}
			}
		}
		if (RestingVehicle::Eligible(c)) {
			float minimum = 60;
			bool supported = false;
			for (int w = 0; w < wheelCount; w++)
				if (wheelGuardActive && finalWidthValid[w] && wheelHit[w]
					&& wheelSupport[w] > 0.0001f && finalWidthProbe[w].clearance > -60) {
					supported = true;
					if (finalWidthProbe[w].clearance < minimum) minimum = finalWidthProbe[w].clearance;
				}
			float before = history.wheelClearanceLift;
			bool release = !wheelGuardActive || motion.airborne || motion.flight || rolloverActive;
			float next = supported || release
				? HavokBody::WheelChassisLift(before, minimum, c.wheelPresentationCap, dt, supported && !release)
				: before;
			float delta = next - before;
			UInt8* lean = FindWheelNode(root, "##DrvLean");
			if (delta != 0 && lean && ((NiAVObject*)lean)->m_parent) {
				AddWorldUpOffset(lean, delta);
				history.wheelClearanceLift = next;
				for (int w = 0; w < wheelCount; w++) if (finalWidthValid[w]) {
					MoveWheelClearanceProbe(finalWidthProbe[w], delta);
					if (WheelClearancePlayerTelemetry() && WheelGuardDiagnostics::Sample(w).valid) {
						WheelGuardDiagnostics::Sample(w).postProbe = finalWidthProbe[w];
						WheelGuardDiagnostics::Sample(w).post = finalWidthProbe[w].clearance;
					}
				}
			}
		}
		TraceWheelTravelEnvelope(veh, root, wheelVisual, authorityPose,
			authorityFailure, dt);
		if (c.suspensionRenderShadow) {
			float renderShadowClearance[4] = {};
			bool renderShadowClearanceValid[4] = {};
			for (int w = 0; w < 4; w++) {
				renderShadowClearanceValid[w] = finalWidthValid[w];
				if (finalWidthValid[w])
					renderShadowClearance[w] = finalWidthProbe[w].clearance;
			}
			TraceSuspensionRenderShadow(veh, wheelVisual,
				renderShadowClearance, renderShadowClearanceValid, dt);
		}
		if (measureWheelGuard)
			WheelGuardDiagnostics::EndFrame(dt, wheelGuardQueriesBefore, wheelGuardStart, wheelCount);
		float rawClip = 0;
		float wheelClearance[6] = {};
		bool wheelClearanceValid[6] = {};
		bool fullSupport = true;
		bool groundedSupport = false;
		for (int w = 0; w < wheelCount; w++) {
			if (c.bicycle && w != 0 && w != 2) continue;
			if (!wheelHit[w] || !wheelNode[w]) {
				fullSupport = false;
				continue;
			}
			float radius = tyreRadius[w];
			float halfWidth = widthGuardProfile
				? (w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR) : 0;
			//marker-only nodes keep the fail-closed path, an authored width
			//identifies a real axle even when its parent owns the bind translation
			if (halfWidth <= 0
				&& RestZ(wheelNode[w], kWheelNames6[w]) < radius * 0.5f) continue;
			float clr = halfWidth > 0 && finalWidthValid[w]
				? finalWidthProbe[w].clearance
				: WheelCentreClearance((NiAVObject*)wheelNode[w], wheelGround[w],
					radius, halfWidth, halfWidth > 0 ? 0 : railBody + wheelRail[w]);
			wheelClearance[w] = clr;
			wheelClearanceValid[w] = true;
			if (wheelSupport[w] <= 0.0001f) {
				fullSupport = false;
				continue;
			}
			groundedSupport = true;
			if (wheelSupport[w] < 0.9999f) fullSupport = false;
			float guardedClearance = halfWidth <= 0 && footprintValid[w]
				&& footprintClearance[w] < clr ? footprintClearance[w] : clr;
			if (guardedClearance > -60.0f && guardedClearance < rawClip)
				rawClip = guardedClearance;
		}
		if (WheelClearancePlayerTelemetry()) {
			bool gapHkActive = HkActive();
			for (int w = 0; w < 6; w++) {
				bool eligible = gapHkActive && widthGuardProfile && w < wheelCount
					&& finalWidthValid[w] && wheelHit[w] && wheelNode[w]
					&& !motion.flight && !rolloverActive
					&& !chassis.hkWheelBaselinePending;
				float clearance = eligible ? finalWidthProbe[w].clearance : 0;
				float support = eligible ? wheelSupport[w] : 0;
				if (!HavokBody::AdvanceWheelGapTelemetry(
					history.wheelGapTelemetry[w], clearance, support, eligible, dt))
					continue;
				int patch = w < 2 ? w : (c.tandemRear ? 2 + (w & 1) : w);
				float chase = c.tandemRear && w >= 2
					? suspension.tandemTravel[w - 2] : suspension.travel[patch];
				float target = c.tandemRear && w >= 2 ? chase
					: HavokBody::MountWheelTarget(chassis.hkWheelPark[patch],
						chassis.hkLenPark[patch], suspension.springLength[patch], c.hkTravelGain,
						chassis.hkWheelBaselinePending);
				float wheelUp = patch < 2 ? c.wheelUpF : c.wheelUpR;
				Log("wheelgap: frame %u substeps %u ref %08X base %08X %s clr %.2f held %.2f sup %.2f rawRide %.2f/%.2f anchor %.2f/%.2f len/parkLen %.2f/%.2f chase/park/target/up %.2f/%.2f/%.2f/%.2f vis %.2f/%.2f+%.2f+%.2f cap %.2f gain %.2f rigDrop %.2f rail %.2f/%.2f pose %.2f/%.2f",
					DrivablesFrame(), scene.substeps, scene.refID,
					wheelGuardBaseID, kWheelNames6[w], clearance,
					history.wheelGapTelemetry[w].held, support,
					suspension.rawRideF, suspension.rawRideR, suspension.anchorF, suspension.anchorR,
					suspension.springLength[patch], chassis.hkLenPark[patch], chase,
					chassis.hkWheelPark[patch], target, wheelUp,
					wheelVisual.rawTravel[w], wheelVisual.appliedTravel[w],
					wheelVisual.groundCorrection[w],
					wheelVisual.presentationCorrection[w], wheelVisual.travelCap[w],
					c.hkTravelGain, suspension.rigDrop, railBody, wheelRail[w],
					suspension.pitch, suspension.roll);
				WheelGuardDiagnostics::LogProbe("wheelgapprobe", "post",
					scene.refID, wheelGuardBaseID, w, DrivablesFrame(),
					scene.substeps, finalWidthProbe[w]);
			}
		}
		float liftTarget = 0;
		float hullClip = rolloverHullClip;
		if (!motion.flight) {
			if (motion.rollover) {
				if (hullClip < 999.0f) {
					//The body rides on a capsule sized for an upright vehicle, so a rolled one floats
					//above where it is actually lying. The hull says how far off it is, so drive it
					//both ways: up out of the ground, and down onto the face it is resting on.
					//only lower it once contacts say it is genuinely lying on something,
					//otherwise a rolled vehicle in mid air gets yanked down
					float drop = motion.tumbleGrounded ? -kTumbleMaxDrop : 0;
					liftTarget = DrivingDynamics::Clamp(2.5f - hullClip, drop,
						SupportHullReach(c.rolloverSupportHull));
				}
				else liftTarget = DrivingDynamics::MeasuredGroundLift(
					wheelClearance, wheelClearanceValid, wheelCount, 85.0f);
			}
			else if (fullSupport)
				liftTarget = -rawClip;
		}
		if (liftTarget > 45.0f && !motion.rollover) liftTarget = 45.0f;
		//havok springs own sustained height; the render carries only bump-stop
		//penetration left after the wheel has used all of its authored travel
		//the retained pose owns height before the first native physics step too
		if (widthGuardProfile && (HkActive() || motion.restingWheelPose
			|| PuncturedTyre::FindTruckRig((NiAVObject*)root))) history.visualGroundLift = 0;
		else if (HkActive()) history.visualGroundLift = HavokBody::BumpStopPresentationLift(
			rawClip, groundedSupport, motion.flight, motion.rollover);
		else if (motion.flight) history.visualGroundLift = 0;
		//peak-hold on the way up so the hull never sinks, gentle release so a tumble
		//does not jitter the body
		else if (motion.rollover) history.visualGroundLift = liftTarget > history.visualGroundLift
			? liftTarget : Approach(history.visualGroundLift, liftTarget, 6.0f, dt);
		else history.visualGroundLift = Approach(history.visualGroundLift, liftTarget,
			liftTarget > history.visualGroundLift ? 90.0f : 25.0f, dt);
		if (history.visualGroundLift != 0) {
			UInt8* base = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
				root, HkActive() ? "##DrvLean" : "Base");
			if (motion.rollover || HkActive()) AddWorldUpOffset(base, history.visualGroundLift);
			else if (base) {
				((float*)(base + 0x58))[2] += history.visualGroundLift;
				UpdateSceneObject(base);
			}
			if (history.visualGroundLift > stats.groundLift)
				stats.groundLift = history.visualGroundLift;
		}
		if (hullClip < 999.0f) {
			if (hullClip < s_dbgHullClip) s_dbgHullClip = hullClip;
			float hullPost = hullClip + history.visualGroundLift;
			if (hullPost < s_dbgHullPost) s_dbgHullPost = hullPost;
		}
		//measure after the grounded render correction; misses stay untouched
		int clipTraceWheel = -1;
		float clipTraceClearance = 0;
		bool clipTraceFootprint = false;
		WheelClearanceProbe clipProbe[6];
		bool clipProbeValid[6] = {};
		for (int w = 0; w < wheelCount; w++) {
			if (c.bicycle && w != 0 && w != 2) continue;
			if (!wheelHit[w] || !wheelNode[w]) continue;
			float radius = tyreRadius[w];
			float halfWidth = widthGuardProfile
				? (w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR) : 0;
			if (halfWidth <= 0
				&& RestZ(wheelNode[w], kWheelNames6[w]) < radius * 0.5f) continue;
			int patch = w < 2 ? w : (c.tandemRear ? 2 + (w & 1) : w);
			GroundContactTrace centreGround;
			if (patch >= 0 && patch < 4)
				centreGround = suspensionFrame.groundTrace[patch];
			if (halfWidth > 0 && finalWidthValid[w])
				clipProbe[w] = finalWidthProbe[w];
			else clipProbe[w] = MakeWheelCentreProbe((NiAVObject*)wheelNode[w],
				wheelGround[w], radius, halfWidth,
				halfWidth > 0 ? 0 : railBody + wheelRail[w], centreGround);
			float clr = clipProbe[w].clearance;
			bool footprintWorst = halfWidth > 0
				&& clipProbe[w].sample != kWheelSampleCentre;
			if (halfWidth <= 0 && footprintValid[w]) {
				float footprintPost = footprintClearance[w]
					+ (halfWidth > 0 ? 0 : history.visualGroundLift);
				if (footprintPost < clr) {
					clr = footprintPost;
					footprintWorst = true;
					clipProbe[w] = footprintProbe[w];
					if (halfWidth <= 0 && history.visualGroundLift != 0)
						MoveWheelClearanceProbe(clipProbe[w], history.visualGroundLift);
					clipProbe[w].clearance = footprintPost;
				}
			}
			clipProbeValid[w] = clipProbe[w].valid;
			if (clr > -60.0f && clr < stats.clipMin) { stats.clipMin = clr; stats.clipWheel = w; }
			if (clr < -0.5f && (clipTraceWheel < 0 || clr < clipTraceClearance)) {
				clipTraceWheel = w;
				clipTraceClearance = clr;
				clipTraceFootprint = footprintWorst;
			}
		}
		if (WheelClearancePlayerTelemetry()) {
			UInt32 frame = DrivablesFrame();
			for (int w = 0; w < 6; w++) {
				bool present = w < wheelCount && clipProbeValid[w]
					&& wheelHit[w] && wheelNode[w];
				bool eligible = HkActive() && widthGuardProfile && present
					&& !motion.flight && !rolloverActive
					&& !chassis.hkWheelBaselinePending;
				float support = present ? wheelSupport[w] : 0;
				float clearance = present
					? clipProbe[w].clearance + clipProbe[w].safety : 0;
				const GroundContactTrace* ground = present
					? &clipProbe[w].ground : nullptr;
				HavokBody::WheelClipTelemetry completed;
				HavokBody::WheelClipTelemetryEvent event =
					HavokBody::AdvanceWheelClipTelemetry(
						history.wheelClipTelemetry[w], clearance, support,
						eligible, dt, frame,
						ground ? ground->ownerRefID : 0,
						ground ? ground->layer : 0,
						ground ? ground->material : -1,
						present ? clipProbe[w].sample : -1, &completed);
				if (event == HavokBody::kWheelClipTelemetrySustained) {
					const HavokBody::WheelClipTelemetry& state =
						history.wheelClipTelemetry[w];
					WheelGuardTrace& trace = WheelGuardDiagnostics::Sample(w);
					NiAVObject* object = (NiAVObject*)wheelNode[w];
					Log("wheelclip-held: frame %u substeps %u ref %08X base %08X %s held %.3f frames %u visible current/worst/avg %.3f/%.3f/%.3f guard/safety %.3f/%.2f support current/min %.3f/%.3f sample current/worst %s/%s worstFrame %u surface current %08X/%08X layer %u mat %d worst %08X layer %u mat %d motion %.2f/%.2f pose %.1f/%.1f cap %u flight/roll %u/%u node/parent %p/%p",
						frame, scene.substeps, scene.refID,
						wheelGuardBaseID, kWheelNames6[w], state.held,
						state.frames, clearance, state.worst,
						HavokBody::WheelClipAveragePenetration(state),
						clipProbe[w].clearance, clipProbe[w].safety,
						support, state.minSupport,
						WheelGuardDiagnostics::SampleName(clipProbe[w].sample),
						WheelGuardDiagnostics::SampleName(state.worstSample), state.worstFrame,
						ground ? ground->ownerRefID : 0,
						ground ? ground->ownerBaseID : 0,
						ground ? ground->layer : 0,
						ground ? ground->material : -1,
						state.worstOwner, state.worstLayer, state.worstMaterial,
						motion.horizontalSpeed, motion.verticalSpeed, suspension.pitch, suspension.roll,
						trace.valid && trace.capSaturated ? 1 : 0,
						motion.flight ? 1 : 0, rolloverActive ? 1 : 0,
						object, object ? object->m_parent : nullptr);
					WheelGuardDiagnostics::LogProbe("wheelclipheldprobe", "post",
						scene.refID, wheelGuardBaseID, w, frame,
						scene.substeps, clipProbe[w]);
				}
				else if (event == HavokBody::kWheelClipTelemetryEnded) {
					Log("wheelclip-held-end: frame %u ref %08X base %08X %s held %.3f frames %u worst/avg %.3f/%.3f minSupport %.3f worstFrame %u sample %s surface %08X layer %u mat %d clear %.3f eligible %u support %.3f flight/roll/pending %u/%u/%u",
						frame, scene.refID, wheelGuardBaseID, kWheelNames6[w],
						completed.held, completed.frames, completed.worst,
						HavokBody::WheelClipAveragePenetration(completed),
						completed.minSupport, completed.worstFrame,
						WheelGuardDiagnostics::SampleName(completed.worstSample),
						completed.worstOwner, completed.worstLayer,
						completed.worstMaterial, clearance, eligible ? 1 : 0,
						support, motion.flight ? 1 : 0,
						rolloverActive ? 1 : 0,
						chassis.hkWheelBaselinePending ? 1 : 0);
				}
			}
		}
		if (clipTraceWheel >= 0 && HkActive() && WheelClearancePlayerTelemetry()
			&& history.wheelClipLogCooldown <= 0) {
			int w = clipTraceWheel;
			int patch = w < 2 ? w : (c.tandemRear ? 2 + (w & 1) : w);
			float radius = tyreRadius[w];
			float halfWidth = widthGuardProfile
				? (w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR) : 0;
			float rest = patch < 2
				? -c.restLenF + 58.0f - c.wheelRadF
				: -c.restLenR + 58.0f - c.wheelRadR;
			float axleZ = ((NiAVObject*)wheelNode[w])->m_transformWorld.translate.z
				- (halfWidth > 0 ? 0 : railBody + wheelRail[w]);
			float selectedGround = clipProbe[w].groundZ;
			float chase = c.tandemRear && w >= 2
				? suspension.tandemTravel[w - 2] : suspension.travel[patch];
			WheelGuardTrace& trace = WheelGuardDiagnostics::Sample(w);
			Log("wheelclip: ref %08X base %08X %s %s clr %.2f axle/gnd/rad/half %.2f/%.2f/%.2f/%.2f vis %.2f/%.2f+%.2f+%.2f=%.2f cap %.2f pcap %.2f rechecks %u chase/rest/park %.2f/%.2f/%.2f len %.2f/%.2f rail %.2f/%.2f sup %.2f pending %u pose %.1f/%.1f axis %.3f roll %u/%u",
				scene.refID, wheelGuardBaseID, kWheelNames6[w],
				clipTraceFootprint ? "foot" : "centre", clipTraceClearance,
				axleZ, selectedGround, radius, halfWidth,
				wheelVisual.rawTravel[w], wheelVisual.appliedTravel[w],
				wheelVisual.groundCorrection[w], wheelVisual.presentationCorrection[w],
				wheelVisual.appliedTravel[w] + wheelVisual.groundCorrection[w]
					+ wheelVisual.presentationCorrection[w], wheelVisual.travelCap[w],
				c.wheelPresentationCap, trace.residualPasses,
				chase, rest, chassis.hkWheelPark[patch],
				suspension.springLength[patch], chassis.hkLenPark[patch], railBody, wheelRail[w],
				wheelSupport[w], chassis.hkWheelBaselinePending ? 1 : 0,
				suspension.pitch, suspension.roll,
				trace.valid ? trace.localZWorldZ : 0,
				motion.rollover ? 1 : 0, motion.havokRollover ? 1 : 0);
			if (trace.valid && trace.frame == DrivablesFrame())
				WheelGuardDiagnostics::LogProbe("wheelclipprobe", "pre",
					scene.refID, wheelGuardBaseID, w, trace.frame,
					trace.substeps, trace.preProbe);
			WheelGuardDiagnostics::LogProbe("wheelclipprobe", "post",
				scene.refID, wheelGuardBaseID, w, DrivablesFrame(),
				scene.substeps, clipProbe[w]);
			history.wheelClipLogCooldown = 0.25f;
		}
	}
}

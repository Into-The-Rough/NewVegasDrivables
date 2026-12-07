#include "nvse/GameAPI.h"
#include "camera/DrivingCameraMotion.h"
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
#include "dynamics/RecoveryPlacement.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/StuckRecovery.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <memory>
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
#include "drivables/ParkedVehicles.h"
#include "drivables/OneBody.h"
#include "drivables/RiderAnim.h"
#include "drivables/DriveCamera.h"
#include "drivables/VehicleRecovery.h"
#include "drivables/FlightQuery.h"
#include "drivables/Racing.h"
#include "drivables/RideApi.h"
#include "drivables/RideControls.h"
#include "drivables/SceneQueries.h"
#include "src/SpawnSearchDiagnostics.h"

namespace Drivables {
	constexpr float kRecoveryMaximumDistance = 500.0f;
	constexpr float kRecoveryPreferredMaximumTilt = 0.14f;
	constexpr float kRecoveryPreferredMaximumRoughness = 10.0f;
	constexpr float kRecoveryFallbackMaximumTilt = 0.24f;
	constexpr float kRecoveryFallbackMaximumRoughness = 18.0f;
	constexpr float kRecoveryFloorTolerance = 18.0f;
	constexpr float kRecoveryRaisedMinimumNormal = 0.55f;
	constexpr float kRecoveryRouteSpacing = 35.0f;
	constexpr float kRecoveryMaximumRouteGrade = 2.0f;
	constexpr UInt32 kRecoveryMaximumBodyTests = 32;
	constexpr UInt32 kRecoveryMaximumRouteTests = 16;

	void ApplyWheelTravel(UInt8* root, const char* boneName, const char* ownName, float travel)
	{
		UInt8* node = SpliceNode(root, boneName, ownName);
		if (!node) return;
		UInt8* parent = *(UInt8**)(node + 0x18);
		if (!parent) return;
		const float* p = (const float*)(parent + 0x68);
		float* t = (float*)(node + 0x58);
		t[0] = p[6] * travel; //Pt * (0,0,1) = third row
		t[1] = p[7] * travel;
		t[2] = p[8] * travel;
		UpdateSceneObject(node);
	}

	bool BeginRecovery(RecoveryPolicy::Cause cause)
	{
		if (s_mountPhase) return false;
		s_cur->recoveryCause = cause;
		RideTransition::ArmRecovery(s_cur->transition);
		return true;
	}

	struct RecoveryTarget {
		NiVector3 position = {};
		float yaw = 0;
		float pitch = 0;
		float roll = 0;
		float roughness = 0;
		float distance = 0;
		float floor = 0;
		float planeHeight = 0;
		float centreRise = 0; //centre ground above the plane through the four wheels
		float wheelResidual = 0;
		bool raisedFloor = false;
		float raisedMinimum = 0;
		float raisedMaximum = 0;
		float raisedMinimumNormal = 0;
		float raisedExpectedCentre = 0;
		float raisedCollisionCentre = 0;
		UInt32 raisedOwnerRefID = 0;
		UInt32 raisedOwnerBaseID = 0;
		UInt32 raisedLayer = 0;
		UInt8 raisedSurfaces = 0;
		int raisedMaterial = -1;
	};

	enum RecoveryFloorSource : UInt8 {
		kRecoveryFloorNone,
		kRecoveryFloorNavmesh,
		kRecoveryFloorTerrain
	};

	enum RecoveryRejectStage : UInt8 {
		kRecoveryRejectNone,
		kRecoveryRejectDatum,
		kRecoveryRejectExpectedFit,
		kRecoveryRejectProbe,
		kRecoveryRejectCollisionFit,
		kRecoveryRejectDynamicSupport
	};

	enum RecoveryProbeReject : UInt8 {
		kRecoveryProbeAccepted,
		kRecoveryProbeMiss,
		kRecoveryProbeMaterial,
		kRecoveryProbeActor,
		kRecoveryProbeParked,
		kRecoveryProbeFloor
	};

	struct RecoveryRejectTrace {
		bool valid = false;
		float x = 0, y = 0, yaw = 0, distance = 0;
		RecoveryRejectStage stage = kRecoveryRejectNone;
		RecoveryProbeReject probe = kRecoveryProbeAccepted;
		SInt32 sample = -1;
		SInt32 selectedSample = -1;
		float maximumDelta = 0;
		float expected[5] = {};
		float ground[5] = {};
		UInt8 source[5] = {};
		bool groundValid[5] = {};
		float normalZ[5] = {};
		RecoveryProbeReject probeReason[5] = {};
		DrivingDynamics::RecoveryGroundFit expectedFit;
		DrivingDynamics::RecoveryGroundFit collisionFit;
		RecoveryHeuristic::RaisedFloorDecision raisedFloor;
		bool expectedFitPass = false;
		bool collisionFitPass = false;
		GroundContactTrace selectedHit;
	};

	struct RecoverySearchStats {
		SpawnSearchDiagnostics::Candidate* diagnostic = nullptr;
		UInt32 sampled = 0;
		UInt32 datum = 0;
		UInt32 flat = 0;
		UInt32 raised = 0;
		UInt32 body = 0;
		UInt32 route = 0;
		UInt32 routeFloorMiss = 0;
		UInt32 routeGradeReject = 0;
		UInt32 routeBlockedReject = 0;
		UInt32 datumMiss = 0;
		UInt32 expectedFitReject = 0;
		UInt32 probeMiss = 0;
		UInt32 probeMaterialReject = 0;
		UInt32 probeActorReject = 0;
		UInt32 probeParkedReject = 0;
		UInt32 probeFloorReject = 0;
		UInt32 collisionFitReject = 0;
		UInt32 raisedInvalidReject = 0;
		UInt32 raisedDatumReject = 0;
		UInt32 raisedNormalReject = 0;
		UInt32 raisedSpreadReject = 0;
		RecoveryRejectTrace nearestReject;
		RecoveryRejectTrace closestFloorReject;
		RecoveryRejectStage lastStage = kRecoveryRejectNone;
		RecoveryProbeReject lastProbe = kRecoveryProbeAccepted;
		DrivingDynamics::RecoveryGroundFit lastFit;
	};

	static bool RecoveryFloorAtDetailed(TESObjectREFR* veh, float x, float y,
		float referenceZ, float* floor, UInt8* source)
	{
		if (source) *source = kRecoveryFloorNone;
		TESObjectCELL* cell = veh ? veh->parentCell : nullptr;
		if (!cell) return false;
		TESWorldSpace* world = cell->IsInterior() ? nullptr : cell->worldSpace;
		NiVector3 point = {x, y, referenceZ};
		typedef UInt8(__cdecl * GetNavMeshZFn)(NiVector3*, TESObjectCELL*, TESWorldSpace*, float*);
		if (((GetNavMeshZFn)0x6D97B0)(&point, cell, world, floor)) {
			if (source) *source = kRecoveryFloorNavmesh;
			return true;
		}
		if (!world) return false;
		TES* tes = TES::GetSingleton();
		NiPoint2 xy = {x, y};
		bool found = tes && tes->GetTerrainHeight(&xy, floor);
		if (found && source) *source = kRecoveryFloorTerrain;
		return found;
	}

	bool RecoveryFloorAt(TESObjectREFR* veh, float x, float y, float referenceZ, float* floor)
	{
		return RecoveryFloorAtDetailed(veh, x, y, referenceZ, floor, nullptr);
	}

	static RecoveryProbeReject ProbeRecoveryGround(float x, float y, float expectedZ,
		UInt32 filterInfo, TESObjectREFR* veh, PlayerCharacter* pc, float* groundZ,
		GroundContactTrace* hitTrace, float referenceZ)
	{
		int material = -1;
		TESForm* baseForm = nullptr;
		//the native probe spans z+120 to z-350. keep it near the vehicle, not terrain below a bridge.
		if (!ProbeGround(x, y, referenceZ + 110.0f, filterInfo, groundZ,
				&material, &baseForm, veh, pc, nullptr, nullptr, nullptr, hitTrace))
			return kRecoveryProbeMiss;
		if (material == 8) return kRecoveryProbeMaterial;
		if (baseForm && baseForm->IsActor()) return kRecoveryProbeActor;
		if (IsRecoveryParkedProxy(baseForm)) return kRecoveryProbeParked;
		return RecoveryHeuristic::FloorAgrees(expectedZ, *groundZ,
				   kRecoveryFloorTolerance)
			? kRecoveryProbeAccepted
			: kRecoveryProbeFloor;
	}

	static float RecoveryTraceDistance(TESObjectREFR* veh, float x, float y)
	{
		float dx = x - veh->position.x;
		float dy = y - veh->position.y;
		return sqrtf(dx * dx + dy * dy);
	}

	static const char* RecoveryRejectStageName(RecoveryRejectStage stage);
	static const char* RecoveryProbeRejectName(RecoveryProbeReject reason);

	static void RecordRecoveryReject(RecoverySearchStats& stats, TESObjectREFR* veh,
		float x, float y, float yaw, RecoveryRejectStage stage,
		RecoveryProbeReject probe, SInt32 sample, const float* expected,
		const float* ground, const UInt8* source, const bool* groundValid,
		const DrivingDynamics::RecoveryGroundFit* fit, const GroundContactTrace* hit)
	{
		stats.lastStage = stage;
		stats.lastProbe = probe;
		stats.lastFit = fit ? *fit : DrivingDynamics::RecoveryGroundFit();
		if (auto* diagnostic = stats.diagnostic) {
			diagnostic->reason = RecoveryRejectStageName(stage);
			diagnostic->probe = RecoveryProbeRejectName(probe);
			diagnostic->failedSample = sample;
			for (int i = 0; i < 5; ++i) {
				diagnostic->samples[i].datum = expected[i];
				diagnostic->samples[i].source = source[i];
			}
			if (stage == kRecoveryRejectCollisionFit && fit) {
				diagnostic->fitted = true;
				diagnostic->pitch = fit->pitch;
				diagnostic->roll = fit->roll;
				diagnostic->roughness = fit->roughness;
			}
		}
		if (s_cur != &s_playerSession) return;
		RecoveryRejectTrace trace;
		trace.valid = true;
		trace.x = x;
		trace.y = y;
		trace.yaw = yaw;
		trace.distance = RecoveryTraceDistance(veh, x, y);
		trace.stage = stage;
		trace.probe = probe;
		trace.sample = sample;
		for (int i = 0; i < 5; i++) {
			trace.expected[i] = expected[i];
			trace.ground[i] = ground[i];
			trace.source[i] = source[i];
			trace.groundValid[i] = groundValid[i];
		}
		if (fit) trace.expectedFit = *fit;
		if (hit) trace.selectedHit = *hit;
		if (!stats.nearestReject.valid
			|| trace.distance < stats.nearestReject.distance)
			stats.nearestReject = trace;
		if (stage == kRecoveryRejectProbe && probe == kRecoveryProbeFloor
			&& sample >= 0 && groundValid[sample]) {
			float delta = fabsf(ground[sample] - expected[sample]);
			float previous = stats.closestFloorReject.valid
				? fabsf(stats.closestFloorReject.ground[stats.closestFloorReject.sample]
					  - stats.closestFloorReject.expected[stats.closestFloorReject.sample])
				: 1.0e30f;
			if (delta < previous) stats.closestFloorReject = trace;
		}
	}

	static const char* RecoveryFloorSourceName(UInt8 source)
	{
		if (source == kRecoveryFloorNavmesh) return "navmesh";
		if (source == kRecoveryFloorTerrain) return "terrain";
		return "none";
	}

	static const char* RecoveryRejectStageName(RecoveryRejectStage stage)
	{
		if (stage == kRecoveryRejectDatum) return "datum";
		if (stage == kRecoveryRejectExpectedFit) return "expected-fit";
		if (stage == kRecoveryRejectProbe) return "probe";
		if (stage == kRecoveryRejectCollisionFit) return "collision-fit";
		if (stage == kRecoveryRejectDynamicSupport) return "dynamic-support";
		return "none";
	}

	static const char* RecoveryProbeRejectName(RecoveryProbeReject reason)
	{
		if (reason == kRecoveryProbeMiss) return "miss";
		if (reason == kRecoveryProbeMaterial) return "material";
		if (reason == kRecoveryProbeActor) return "actor";
		if (reason == kRecoveryProbeParked) return "parked";
		if (reason == kRecoveryProbeFloor) return "floor";
		return "accepted";
	}

	static void CompleteRecoveryRejectTrace(TESObjectREFR* veh, PlayerCharacter* pc,
		const Config& c, UInt32 filterInfo, float maximumTilt, float maximumRoughness,
		RecoveryRejectTrace& trace)
	{
		if (!trace.valid) return;
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		if (c.tandemRear && -c.probeRear2X > rear) rear = -c.probeRear2X;
		float halfTrack = EffectiveDynamicsHalfTrack(c, 35.0f);
		if (halfTrack < 35.0f) halfTrack = 35.0f;
		float sh = sinf(trace.yaw), ch = cosf(trace.yaw);
		const float local[5][2] = {
			{front, -halfTrack}, {front, halfTrack},
			{-rear, -halfTrack}, {-rear, halfTrack}, {0, 0}};
		for (int i = 0; i < 5; i++) {
			trace.expected[i] = trace.ground[i] = 0;
			trace.normalZ[i] = 0;
			trace.source[i] = kRecoveryFloorNone;
			trace.groundValid[i] = false;
			trace.probeReason[i] = kRecoveryProbeMiss;
		}
		bool expectedComplete = RecoveryFloorAtDetailed(veh, trace.x, trace.y,
			veh->position.z, &trace.expected[4], &trace.source[4]);
		float referenceZ = expectedComplete ? trace.expected[4] : veh->position.z;
		for (int i = 0; i < 4; i++) {
			float px = trace.x + sh * local[i][0] + ch * local[i][1];
			float py = trace.y + ch * local[i][0] - sh * local[i][1];
			bool found = RecoveryFloorAtDetailed(veh, px, py, referenceZ,
				&trace.expected[i], &trace.source[i]);
			expectedComplete = expectedComplete && found;
		}
		trace.expectedFitPass = expectedComplete
			&& DrivingDynamics::FitRecoveryGround(trace.expected, front, rear, halfTrack,
				maximumTilt, maximumRoughness, trace.expectedFit);
		GroundContactTrace hits[5];
		bool groundComplete = expectedComplete;
		for (int i = 0; i < 5; i++) {
			if (trace.source[i] == kRecoveryFloorNone) {
				groundComplete = false;
				continue;
			}
			float px = trace.x + sh * local[i][0] + ch * local[i][1];
			float py = trace.y + ch * local[i][0] - sh * local[i][1];
			trace.probeReason[i] = ProbeRecoveryGround(px, py, trace.expected[i],
				filterInfo, veh, pc, &trace.ground[i], &hits[i], veh->position.z);
			trace.groundValid[i] = hits[i].valid;
			trace.normalZ[i] = hits[i].normal.z;
			groundComplete = groundComplete && trace.groundValid[i];
		}
		trace.collisionFitPass = groundComplete
			&& DrivingDynamics::FitRecoveryGround(trace.ground, front, rear, halfTrack,
				maximumTilt, maximumRoughness, trace.collisionFit);
		bool raisedHit[5] = {};
		for (int i = 0; i < 5; i++)
			raisedHit[i] = trace.groundValid[i]
				&& (trace.probeReason[i] == kRecoveryProbeAccepted
					|| trace.probeReason[i] == kRecoveryProbeFloor);
		trace.raisedFloor = RecoveryHeuristic::ResolveRaisedFloor(trace.expected,
			trace.ground, trace.normalZ, raisedHit, kRecoveryFloorTolerance,
			kRecoveryFloorTolerance, kRecoveryRaisedMinimumNormal);
		trace.selectedSample = -1;
		trace.maximumDelta = 0;
		for (int i = 0; i < 5; i++) {
			if (!trace.groundValid[i] || trace.source[i] == kRecoveryFloorNone) continue;
			float delta = fabsf(trace.ground[i] - trace.expected[i]);
			if (trace.selectedSample < 0 || delta > trace.maximumDelta) {
				trace.selectedSample = i;
				trace.maximumDelta = delta;
				trace.selectedHit = hits[i];
			}
		}
		if (trace.selectedSample < 0) {
			for (int i = 0; i < 5; i++) {
				if (!hits[i].serial) continue;
				trace.selectedSample = i;
				trace.selectedHit = hits[i];
				break;
			}
		}
	}

	static void LogRecoveryRejectTrace(int pass, const char* label,
		TESObjectREFR* veh, const RecoveryRejectTrace& trace)
	{
		if (!trace.valid) return;
		Log("sim: recovery reject session %c ref %08X base %08X pass %d %s origin %s/%s/%d dist %.1f xy %.1f/%.1f src %u%u%u%u%u datum %.1f/%.1f/%.1f/%.1f/%.1f hit %u%u%u%u%u %.1f/%.1f/%.1f/%.1f/%.1f normal %.3f/%.3f/%.3f/%.3f/%.3f reason %u/%u/%u/%u/%u maxDelta %.1f expectedFit %u %.3f/%.3f/%.1f collisionFit %u %.3f/%.3f/%.1f raised result/sample %u/%d delta %.1f/%.1f normal %.3f",
			s_cur == &s_playerSession ? 'P' : 'A', veh ? veh->refID : 0,
			veh && veh->baseForm ? veh->baseForm->refID : 0,
			pass, label, RecoveryRejectStageName(trace.stage),
			RecoveryProbeRejectName(trace.probe), trace.sample, trace.distance,
			trace.x, trace.y, (UInt32)trace.source[0], (UInt32)trace.source[1],
			(UInt32)trace.source[2], (UInt32)trace.source[3],
			(UInt32)trace.source[4], trace.expected[0], trace.expected[1],
			trace.expected[2], trace.expected[3], trace.expected[4],
			trace.groundValid[0] ? 1 : 0, trace.groundValid[1] ? 1 : 0,
			trace.groundValid[2] ? 1 : 0, trace.groundValid[3] ? 1 : 0,
			trace.groundValid[4] ? 1 : 0, trace.ground[0], trace.ground[1],
			trace.ground[2], trace.ground[3], trace.ground[4], trace.normalZ[0],
			trace.normalZ[1], trace.normalZ[2], trace.normalZ[3], trace.normalZ[4],
			(UInt32)trace.probeReason[0], (UInt32)trace.probeReason[1],
			(UInt32)trace.probeReason[2], (UInt32)trace.probeReason[3],
			(UInt32)trace.probeReason[4], trace.maximumDelta,
			trace.expectedFitPass ? 1 : 0, trace.expectedFit.pitch,
			trace.expectedFit.roll, trace.expectedFit.roughness,
			trace.collisionFitPass ? 1 : 0, trace.collisionFit.pitch,
			trace.collisionFit.roll, trace.collisionFit.roughness,
			(UInt32)trace.raisedFloor.result, trace.raisedFloor.sample,
			trace.raisedFloor.minimumOffset, trace.raisedFloor.maximumOffset,
			trace.raisedFloor.minimumNormal);
		const GroundContactTrace& hit = trace.selectedHit;
		UInt8 source = trace.selectedSample >= 0
			? trace.source[trace.selectedSample]
			: kRecoveryFloorNone;
		RecoveryProbeReject reason = trace.selectedSample >= 0
			? trace.probeReason[trace.selectedSample]
			: trace.probe;
		Log("sim: recovery reject hit session %c ref %08X base %08X pass %d %s sample %d source %s result %s xy %.1f/%.1f rayZ %.1f->%.1f hit %.1f normal %.3f owner %08X base %08X body %p layer %u material %d candidates %u rejected %u/%u/%u/%u invalid %u budget %u busy %u",
			s_cur == &s_playerSession ? 'P' : 'A', veh ? veh->refID : 0,
			veh && veh->baseForm ? veh->baseForm->refID : 0,
			pass, label, trace.selectedSample, RecoveryFloorSourceName(source),
			RecoveryProbeRejectName(reason), hit.rayX, hit.rayY,
			hit.rayFromZ, hit.rayToZ,
			hit.hitZ, hit.normal.z, hit.ownerRefID, hit.ownerBaseID, hit.body,
			hit.layer, hit.material, hit.candidates, hit.selfRejected,
			hit.actorRejected, hit.foreignVehicleRejected,
			hit.aboveAxleRejected, hit.invalid, hit.budget, hit.busy);
	}

	static bool SameRecoveryReject(const RecoveryRejectTrace& first,
		const RecoveryRejectTrace& second)
	{
		return first.valid && second.valid
			&& fabsf(first.x - second.x) < 0.01f
			&& fabsf(first.y - second.y) < 0.01f;
	}

	static void LogRecoverySurfaceDiagnostics(int pass, TESObjectREFR* veh,
		PlayerCharacter* pc, const Config& c, UInt32 filterInfo, float maximumTilt,
		float maximumRoughness, RecoverySearchStats& stats)
	{
		if (s_cur != &s_playerSession) return;
		Log("sim: recovery surface session %c ref %08X base %08X pass %d reject datum %u expectedFit %u probe %u/%u/%u/%u/%u collisionFit %u raisedReject invalid/datum/normal/spread %u/%u/%u/%u",
			s_cur == &s_playerSession ? 'P' : 'A', veh ? veh->refID : 0,
			veh && veh->baseForm ? veh->baseForm->refID : 0,
			pass, stats.datumMiss, stats.expectedFitReject, stats.probeMiss,
			stats.probeMaterialReject, stats.probeActorReject,
			stats.probeParkedReject, stats.probeFloorReject,
			stats.collisionFitReject, stats.raisedInvalidReject,
			stats.raisedDatumReject, stats.raisedNormalReject,
			stats.raisedSpreadReject);
		if (stats.nearestReject.valid) {
			CompleteRecoveryRejectTrace(veh, pc, c, filterInfo, maximumTilt,
				maximumRoughness, stats.nearestReject);
			LogRecoveryRejectTrace(pass, "nearest", veh, stats.nearestReject);
		}
		if (stats.closestFloorReject.valid
			&& !SameRecoveryReject(stats.nearestReject, stats.closestFloorReject)) {
			CompleteRecoveryRejectTrace(veh, pc, c, filterInfo, maximumTilt,
				maximumRoughness, stats.closestFloorReject);
			LogRecoveryRejectTrace(pass, "closest-floor", veh,
				stats.closestFloorReject);
		}
	}

	static void CountRecoveryProbeReject(RecoverySearchStats& stats,
		RecoveryProbeReject reason)
	{
		if (reason == kRecoveryProbeMiss) stats.probeMiss++;
		else if (reason == kRecoveryProbeMaterial) stats.probeMaterialReject++;
		else if (reason == kRecoveryProbeActor) stats.probeActorReject++;
		else if (reason == kRecoveryProbeParked) stats.probeParkedReject++;
		else if (reason == kRecoveryProbeFloor) stats.probeFloorReject++;
	}

	bool RecoveryBodyClear(float x, float y, float groundZ, float yaw,
		float front, float rear, float halfTrack, const Config& c, UInt32 filterInfo,
		float skyClearance)
	{
		float sh = sinf(yaw), ch = cosf(yaw);
		float forward = front + 30.0f, backward = rear + 30.0f, side = halfTrack + 30.0f;
		const float local[8][2] = {
			{forward, 0}, {-backward, 0}, {0, side}, {0, -side},
			{forward, side}, {forward, -side}, {-backward, side}, {-backward, -side}};
		float height = (c.dynamicsCGHeight > 10.0f ? c.dynamicsCGHeight : 42.0f) * 2.4f;
		if (height < 80.0f) height = 80.0f;
		else if (height > 220.0f) height = 220.0f;
		const float levels[3] = {30.0f, height * 0.55f, height - 10.0f};
		for (int level = 0; level < 3; level++) {
			float rayZ = groundZ + levels[level];
			for (int i = 0; i < 8; i++) {
				float ex = x + sh * local[i][0] + ch * local[i][1];
				float ey = y + ch * local[i][0] - sh * local[i][1];
				float fraction = 1.0f;
				bool complete = false;
				if (ProbeRay(x, y, rayZ, ex, ey, rayZ, filterInfo, &fraction, nullptr, nullptr,
						nullptr, nullptr, nullptr, true, &complete)
					&& fraction < 0.98f)
					return false;
				if (!complete) return false;
			}
		}
		const float overhead[5][2] = {
			{0, 0}, {front * 0.75f, -halfTrack * 0.75f},
			{front * 0.75f, halfTrack * 0.75f},
			{-rear * 0.75f, -halfTrack * 0.75f},
			{-rear * 0.75f, halfTrack * 0.75f}};
		for (int i = 0; i < 5; i++) {
			float px = x + sh * overhead[i][0] + ch * overhead[i][1];
			float py = y + ch * overhead[i][0] - sh * overhead[i][1];
			float fraction = 1.0f;
			bool complete = false;
			if (ProbeRay(px, py, groundZ + 12.0f, px, py, groundZ + height, filterInfo, &fraction,
					nullptr, nullptr, nullptr, nullptr, nullptr, true, &complete)
				&& fraction < 0.98f)
				return false;
			if (!complete) return false;
			if (skyClearance <= 0) continue;
			fraction = 1.0f;
			complete = false;
			if (ProbeRay(px, py, groundZ + height + skyClearance, px, py, groundZ + 12.0f, filterInfo,
					&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, true, &complete)
				&& fraction < 0.98f)
				return false;
			if (!complete) return false;
		}
		return true;
	}

	static bool RecoverySurfaceAt(TESObjectREFR* veh, PlayerCharacter* pc, const Config& c,
		float x, float y, float yaw, UInt32 filterInfo, RecoveryTarget& target,
		RecoverySearchStats& stats, float maximumTilt, float maximumRoughness,
		float referenceZ = FLT_MAX, bool staticOnly = false, bool righting = false,
		float maximumDistance = kRecoveryMaximumDistance)
	{
		stats.sampled++;
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		if (c.tandemRear && -c.probeRear2X > rear) rear = -c.probeRear2X;
		float halfTrack = EffectiveDynamicsHalfTrack(c, 35.0f);
		if (halfTrack < 35.0f) halfTrack = 35.0f;
		float sh = sinf(yaw), ch = cosf(yaw);
		const float local[5][2] = {
			{front, -halfTrack}, {front, halfTrack},
			{-rear, -halfTrack}, {-rear, halfTrack}, {0, 0}};
		float expected[5] = {}, ground[5] = {};
		UInt8 source[5] = {};
		bool groundValid[5] = {};
		if (!RecoveryFloorAtDetailed(veh, x, y, referenceZ == FLT_MAX ? veh->position.z : referenceZ,
				&expected[4], &source[4])
			|| !DrivingDynamics::Finite(expected[4])) {
			stats.datumMiss++;
			RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectDatum,
				kRecoveryProbeAccepted, 4, expected, ground, source, groundValid,
				nullptr, nullptr);
			return false;
		}
		for (int i = 0; i < 4; i++) {
			float px = x + sh * local[i][0] + ch * local[i][1];
			float py = y + ch * local[i][0] - sh * local[i][1];
			if (!RecoveryFloorAtDetailed(veh, px, py, expected[4],
					&expected[i], &source[i])
				|| !DrivingDynamics::Finite(expected[i])) {
				stats.datumMiss++;
				RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectDatum,
					kRecoveryProbeAccepted, i, expected, ground, source, groundValid,
					nullptr, nullptr);
				return false;
			}
		}
		stats.datum++;
		DrivingDynamics::RecoveryGroundFit expectedFit;
		//navmesh selects the floor, static collision determines whether it fits
		if (!DrivingDynamics::FitRecoveryGround(expected, front, rear, halfTrack,
				maximumTilt, maximumRoughness, expectedFit)
			&& !staticOnly && !righting) {
			stats.expectedFitReject++;
			RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectExpectedFit,
				kRecoveryProbeAccepted, -1, expected, ground, source, groundValid,
				&expectedFit, nullptr);
			return false;
		}
		GroundContactTrace hits[5];
		float normalZ[5] = {};
		SInt32 firstFloor = -1;
		for (int i = 0; i < 5; i++) {
			float px = x + sh * local[i][0] + ch * local[i][1];
			float py = y + ch * local[i][0] - sh * local[i][1];
			RecoveryProbeReject reason = ProbeRecoveryGround(px, py, expected[i],
				filterInfo, veh, pc, &ground[i], &hits[i], referenceZ == FLT_MAX ? veh->position.z : referenceZ);
			groundValid[i] = hits[i].valid;
			normalZ[i] = hits[i].normal.z;
			if (auto* diagnostic = stats.diagnostic) {
				const auto& hit = hits[i];
				diagnostic->samples[i] = {expected[i], ground[i], hit.normal.z,
					source[i], hit.ownerRefID, hit.ownerBaseID, hit.layer,
					hit.collisionType, hit.motionType, hit.material, true, hit.valid};
			}
			if (reason == kRecoveryProbeFloor) {
				if (firstFloor < 0) firstFloor = i;
				continue;
			}
			if (reason != kRecoveryProbeAccepted) {
				CountRecoveryProbeReject(stats, reason);
				RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectProbe,
					reason, i, expected, ground, source, groundValid, &expectedFit, &hits[i]);
				return false;
			}
		}
		DrivingDynamics::RecoveryGroundFit fit;
		if (staticOnly) {
			for (int i = 0; i < 5; ++i) {
				const auto& hit = hits[i];
				if (!hit.valid || hit.collisionType != 1 || hit.motionType != hkpMotion::kMotionType_FixedRigid) {
					RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectDynamicSupport,
						kRecoveryProbeAccepted, i, expected, ground, source, groundValid, &expectedFit, &hit);
					return false;
				}
			}
		}
		if (!DrivingDynamics::FitRecoveryGround(ground, front, rear, halfTrack,
				maximumTilt, maximumRoughness, fit)) {
			stats.collisionFitReject++;
			RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectCollisionFit,
				kRecoveryProbeAccepted, -1, expected, ground, source, groundValid,
				&fit, nullptr);
			return false;
		}
		if (auto* diagnostic = stats.diagnostic) {
			diagnostic->fitted = true;
			diagnostic->pitch = fit.pitch;
			diagnostic->roll = fit.roll;
			diagnostic->roughness = fit.roughness;
		}
		RecoveryHeuristic::RaisedFloorDecision raised;
		//righting in place seats the car on the ground it is already lying on. the expected
		//datum disagreeing with that ground says nothing about the ground, only about the datum
		if (firstFloor >= 0 && !righting) {
			raised = RecoveryHeuristic::ResolveRaisedFloor(expected, ground,
				normalZ, groundValid, kRecoveryFloorTolerance,
				kRecoveryFloorTolerance, kRecoveryRaisedMinimumNormal);
			if (!raised.Accepted()) {
				if (raised.result == RecoveryHeuristic::kRaisedFloorInvalid)
					stats.raisedInvalidReject++;
				else if (raised.result == RecoveryHeuristic::kRaisedFloorNotRaised)
					stats.raisedDatumReject++;
				else if (raised.result == RecoveryHeuristic::kRaisedFloorNormal)
					stats.raisedNormalReject++;
				else if (raised.result == RecoveryHeuristic::kRaisedFloorSpread)
					stats.raisedSpreadReject++;
				CountRecoveryProbeReject(stats, kRecoveryProbeFloor);
				RecordRecoveryReject(stats, veh, x, y, yaw, kRecoveryRejectProbe,
					kRecoveryProbeFloor, firstFloor, expected, ground, source,
					groundValid, &expectedFit, &hits[firstFloor]);
				return false;
			}
			stats.raised++;
		}
		stats.flat++;
		NiVector3 position = {x, y, fit.maximum + 12.0f};
		float dx = position.x - veh->position.x;
		float dy = position.y - veh->position.y;
		float distance = sqrtf(dx * dx + dy * dy);
		if (distance > maximumDistance) return false;
		target.position = position;
		target.yaw = yaw;
		target.pitch = fit.pitch;
		target.roll = fit.roll;
		target.roughness = fit.roughness;
		target.wheelResidual = fit.wheelResidual;
		target.distance = distance;
		target.floor = fit.maximum;
		target.planeHeight = fit.height;
		target.centreRise = ground[4] - fit.height;
		target.raisedFloor = raised.Accepted();
		if (target.raisedFloor) {
			target.raisedMinimum = raised.minimumOffset;
			target.raisedMaximum = raised.maximumOffset;
			target.raisedMinimumNormal = raised.minimumNormal;
			target.raisedExpectedCentre = expected[4];
			target.raisedCollisionCentre = ground[4];
			target.raisedOwnerRefID = hits[4].ownerRefID;
			target.raisedOwnerBaseID = hits[4].ownerBaseID;
			target.raisedLayer = hits[4].layer;
			target.raisedMaterial = hits[4].material;
			for (int i = 0; i < 5; i++) {
				bool seen = false;
				for (int j = 0; j < i; j++)
					if (hits[j].body == hits[i].body) seen = true;
				if (!seen) target.raisedSurfaces++;
			}
		}
		return true;
	}

	static bool RecoveryRouteClear(TESObjectREFR* veh, const Config& c,
		const RecoveryTarget& target, UInt32 filterInfo, RecoverySearchStats& stats)
	{
		float dx = target.position.x - veh->position.x;
		float dy = target.position.y - veh->position.y;
		float distance = sqrtf(dx * dx + dy * dy);
		if (distance < 1.0f) return true;
		float routeX = dx / distance, routeY = dy / distance;
		float forwardX = sinf(target.yaw), forwardY = cosf(target.yaw);
		float rightX = cosf(target.yaw), rightY = -sinf(target.yaw);
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		if (c.tandemRear && -c.probeRear2X > rear) rear = -c.probeRear2X;
		float halfLength = front > rear ? front : rear;
		float halfTrack = c.dynamicsHalfTrack > 35.0f ? c.dynamicsHalfTrack : 35.0f;
		float along = RecoveryHeuristic::AlongRouteExtent(routeX, routeY,
			forwardX, forwardY, rightX, rightY, halfLength, halfTrack, 20.0f);
		float startT = along / distance;
		float endT = 1.0f - startT;
		if (startT >= endT) return true;
		float sweptHalf = RecoveryHeuristic::SweptHalfWidth(routeX, routeY,
			forwardX, forwardY, rightX, rightY, halfLength, halfTrack, 20.0f);
		float bodyHeight = (c.dynamicsCGHeight > 10.0f ? c.dynamicsCGHeight : 42.0f) * 2.4f;
		if (bodyHeight < 80.0f) bodyHeight = 80.0f;
		else if (bodyHeight > 220.0f) bodyHeight = 220.0f;
		const float levels[3] = {30.0f, bodyHeight * 0.55f, bodyHeight - 10.0f};
		const float lanes[3] = {-1.0f, 0, 1.0f};
		float pathDistance = (endT - startT) * distance;
		UInt32 steps = (UInt32)ceilf(pathDistance / kRecoveryRouteSpacing);
		if (!steps) steps = 1;
		float stepDistance = pathDistance / steps;
		float sourceBase = veh->position.z;
		for (int wheel = 0; wheel < 4; wheel++)
			if (s_cur->springs.fWheelGnd[wheel] && DrivingDynamics::Finite(s_cur->springs.fGndZ[wheel])
				&& s_cur->springs.fGndZ[wheel] > sourceBase)
				sourceBase = s_cur->springs.fGndZ[wheel];
		for (int lane = 0; lane < 3; lane++) {
			float lateral = lanes[lane] * sweptHalf;
			float previousX = veh->position.x + dx * startT - routeY * lateral;
			float previousY = veh->position.y + dy * startT + routeX * lateral;
			float previousBase = sourceBase + (target.floor - sourceBase) * startT;
			float previousFloor = 0;
			bool previousFloorValid = RecoveryFloorAt(veh, previousX, previousY,
				previousBase, &previousFloor);
			if (!previousFloorValid) stats.routeFloorMiss++;
			for (UInt32 step = 1; step <= steps; step++) {
				float t = startT + (endT - startT) * ((float)step / steps);
				float x = veh->position.x + dx * t - routeY * lateral;
				float y = veh->position.y + dy * t + routeX * lateral;
				float base = sourceBase + (target.floor - sourceBase) * t;
				float floor = 0;
				bool floorValid = RecoveryFloorAt(veh, x, y,
					previousFloorValid ? previousFloor : base, &floor);
				if (!floorValid) stats.routeFloorMiss++;
				else if (previousFloorValid && !RecoveryHeuristic::RouteStepAllowed(previousFloor, floor, stepDistance, kRecoveryMaximumRouteGrade)) {
					stats.routeGradeReject++;
					return false;
				}
				for (int level = 0; level < 3; level++) {
					float fraction = 1.0f;
					if (ProbeRay(previousX, previousY, previousBase + levels[level],
							x, y, base + levels[level], filterInfo, &fraction, nullptr)
						&& fraction < 0.98f) {
						stats.routeBlockedReject++;
						return false;
					}
				}
				previousX = x;
				previousY = y;
				previousBase = base;
				previousFloorValid = floorValid;
				if (floorValid) previousFloor = floor;
			}
		}
		return true;
	}

	static bool FindRecoveryTarget(TESObjectREFR* veh, RecoveryTarget& target, float leastShift)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		UInt32 filterInfo = VehicleFilterInfo(veh, 37);
		const float tilt[2] = {
			kRecoveryPreferredMaximumTilt, kRecoveryFallbackMaximumTilt};
		const float roughness[2] = {
			kRecoveryPreferredMaximumRoughness, kRecoveryFallbackMaximumRoughness};
		struct ScoredTarget {
			RecoveryTarget target;
			float score;
		};
		for (int pass = 0; pass < 2; pass++) {
			ScoredTarget candidates[128];
			UInt32 candidateCount = 0;
			RecoverySearchStats stats;
			auto consider = [&](float x, float y, float yaw) {
				RecoveryTarget candidate;
				if (!RecoverySurfaceAt(veh, pc, s_cfg, x, y, yaw, filterInfo,
						candidate, stats, tilt[pass], roughness[pass])
					|| candidate.distance < leastShift)
					return;
				float score = candidate.distance
					+ (fabsf(candidate.pitch) + fabsf(candidate.roll)) * 800.0f
					+ candidate.roughness * 8.0f;
				if (candidateCount < 128) candidates[candidateCount++] = {candidate, score};
			};
			consider(veh->position.x, veh->position.y, s_heading);
			const float radii[] = {100.0f, 170.0f, 240.0f, 310.0f, 380.0f, 440.0f, 500.0f};
			for (int ring = 0; ring < 7; ring++) {
				float phase = ring & 1 ? 0.19634954f : 0;
				for (int spoke = 0; spoke < 16; spoke++) {
					float angle = s_heading + phase + spoke * 0.39269908f;
					consider(veh->position.x + sinf(angle) * radii[ring],
						veh->position.y + cosf(angle) * radii[ring], s_heading);
				}
			}
			std::sort(candidates, candidates + candidateCount,
				[](const ScoredTarget& a, const ScoredTarget& b) { return a.score < b.score; });
			UInt32 bodyTests = 0, routeTests = 0;
			for (UInt32 i = 0; i < candidateCount
				&& bodyTests < kRecoveryMaximumBodyTests
				&& routeTests < kRecoveryMaximumRouteTests;
				i++) {
				const RecoveryTarget& candidate = candidates[i].target;
				float front = EffectiveDynamicsFrontDistance(s_cfg);
				float rear = EffectiveDynamicsRearDistance(s_cfg);
				if (s_cfg.tandemRear && -s_cfg.probeRear2X > rear) rear = -s_cfg.probeRear2X;
				float halfTrack = s_cfg.dynamicsHalfTrack > 35.0f ? s_cfg.dynamicsHalfTrack : 35.0f;
				bodyTests++;
				if (!RecoveryBodyClear(candidate.position.x, candidate.position.y,
						candidate.floor, candidate.yaw, front, rear, halfTrack, s_cfg, filterInfo, 0))
					continue;
				stats.body++;
				routeTests++;
				if (!RecoveryRouteClear(veh, s_cfg, candidate, filterInfo, stats)) continue;
				stats.route++;
				target = candidate;
				Log("sim: recovery search pass %d sampled %u datum %u flat %u raised %u body %u route %u tested %u/%u reject %u/%u/%u",
					pass + 1, stats.sampled, stats.datum, stats.flat, stats.raised, stats.body,
					stats.route, bodyTests, routeTests, stats.routeFloorMiss,
					stats.routeGradeReject, stats.routeBlockedReject);
				return true;
			}
			Log("sim: recovery search pass %d sampled %u datum %u flat %u raised %u body %u route %u tested %u/%u reject %u/%u/%u",
				pass + 1, stats.sampled, stats.datum, stats.flat, stats.raised, stats.body,
				stats.route, bodyTests, routeTests, stats.routeFloorMiss,
				stats.routeGradeReject, stats.routeBlockedReject);
			LogRecoverySurfaceDiagnostics(pass + 1, veh, pc, s_cfg, filterInfo,
				tilt[pass], roughness[pass], stats);
		}
		return false;
	}

	constexpr float kFleetMargin = 20.0f;
	constexpr float kFleetHeightWindow = 200.0f;

	static float FootprintRadius(TESForm* base)
	{
		if (!base || !base->IsBoundObject()) return 0;
		const SInt16* b = ((TESBoundObject*)base)->bounds;
		float hx = (float)(std::abs(b[0]) > std::abs(b[3]) ? std::abs(b[0]) : std::abs(b[3]));
		float hy = (float)(std::abs(b[1]) > std::abs(b[4]) ? std::abs(b[1]) : std::abs(b[4]));
		return sqrtf(hx * hx + hy * hy);
	}

	static bool FleetAt(const NiVector3& at, float radius, TESObjectCELL* cell, TESObjectREFR* ref)
	{
		if (!ref || !ref->parentCell) return false;
		if (ref->parentCell != cell
			&& (!cell->worldSpace || ref->parentCell->worldSpace != cell->worldSpace))
			return false;
		float reach = radius + FootprintRadius(ref->baseForm) + kFleetMargin;
		float dx = ref->position.x - at.x, dy = ref->position.y - at.y;
		return dx * dx + dy * dy < reach * reach
			&& fabsf(ref->position.z - at.z) < kFleetHeightWindow;
	}

	//the fleet is known by ref, a hull whose body is not in the world yet is still a car
	static bool FleetOverlaps(const NiVector3& at, float radius, TESObjectCELL* cell, UInt32 ignoreRefID = 0)
	{
		if (!cell) return false;
		UInt32 refs[64];
		UInt32 after = 0;
		for (;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, refs, 64, true);
			for (UInt32 i = 0; i < count; i++) {
				TESForm* form = LookupForm(refs[i]);
				if (refs[i] != ignoreRefID && form && form->typeID == kFormType_TESObjectREFR
					&& FleetAt(at, radius, cell, (TESObjectREFR*)form))
					return true;
			}
			if (count < 64) break;
			after = refs[count - 1];
		}
		if (ProcessManager* manager = ProcessManager::Get())
			for (auto* entry = manager->highActors.Head(); entry; entry = entry->next)
				if (entry->data && entry->data->refID != ignoreRefID && IsRegisteredVehicleActor(entry->data)
					&& FleetAt(at, radius, cell, entry->data))
					return true;
		return false;
	}

	bool RecoveryFleetOverlaps(const NiVector3& at, float radius, TESObjectCELL* cell, UInt32 ignoreRefID)
	{
		return FleetOverlaps(at, radius, cell, ignoreRefID);
	}

	bool FindClearGround(TESObjectREFR* anchor, const Config& c, UInt32 filterInfo,
		const NiVector3& centre, float heading, float footprintRadius, float maxRadius,
		const NiVector3& avoidAt, float avoidRadius, NiVector3* outPosition, float* outFloor,
		float* outPitch, float* outRoll, float* outPlane, float maxTilt, UInt32 diagnosticBase, float searchedRadius)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!anchor || !pc || !outPosition || !outFloor) return false;
		float tilt = maxTilt > 0 ? maxTilt : kRecoveryFallbackMaximumTilt;
		constexpr float kRingSpacing = 70.0f;
		constexpr int kSpokes = 16;
		constexpr UInt32 kMaximumBodyTests = 128;
		constexpr float kClearGroundSkyClearance = 1500.0f;
		UInt32 budgetBefore = SceneQueries::Stats().budget;
		UInt32 raisedSkipped = 0;
		UInt32 fleetSkipped = 0;
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		if (c.tandemRear && -c.probeRear2X > rear) rear = -c.probeRear2X;
		float halfTrack = c.dynamicsHalfTrack > 35.0f ? c.dynamicsHalfTrack : 35.0f;
		SpawnSearchDiagnostics::Search diagnostics(diagnosticBase);
		if (diagnostics.Enabled()) {
			auto* cell = pc->parentCell;
			diagnostics.input = {anchor->refID, cell ? cell->refID : 0,
				cell && cell->worldSpace ? cell->worldSpace->refID : 0, filterInfo,
				{centre.x, centre.y, centre.z}, {avoidAt.x, avoidAt.y, avoidAt.z},
				heading, footprintRadius, maxRadius, avoidRadius, front, rear, halfTrack,
				c.dynamicsCGHeight, tilt, kRecoveryFallbackMaximumRoughness, searchedRadius};
		}
		float avoid2 = avoidRadius * avoidRadius;
		int rings = (int)ceilf(maxRadius / kRingSpacing);
		int firstRing = searchedRadius > 0 ? (int)ceilf(searchedRadius / kRingSpacing) + 1 : 0;
		struct Scored {
			RecoveryTarget target;
			float score;
			SpawnSearchDiagnostics::Candidate* diagnostic;
		};
		RecoverySearchStats stats;
		UInt32 bodyTests = 0;
		//the nearest ring wins, the flattest spot within it first
		for (int ring = firstRing; ring <= rings && bodyTests < kMaximumBodyTests; ring++) {
			Scored candidates[kSpokes];
			UInt32 count = 0;
			float radius = ring * kRingSpacing;
			int spokes = ring ? kSpokes : 1;
			float phase = ring & 1 ? 0.19634954f : 0;
			for (int spoke = 0; spoke < spokes; spoke++) {
				float angle = heading + phase + spoke * 0.39269908f;
				float x = centre.x + sinf(angle) * radius;
				float y = centre.y + cosf(angle) * radius;
				auto* diagnostic = diagnostics.Next(ring, spoke, x, y);
				float dx = x - avoidAt.x, dy = y - avoidAt.y;
				if (dx * dx + dy * dy < avoid2) {
					if (diagnostic) diagnostic->reason = "player";
					continue;
				}
				float floor = 0;
				UInt8 source = kRecoveryFloorNone;
				bool found = RecoveryFloorAtDetailed(anchor, x, y, centre.z, &floor, &source);
				//0x6d9830 accepts navmesh within 180 units of its input height
				if (found && source == kRecoveryFloorTerrain && DrivingDynamics::Finite(floor))
					found = RecoveryFloorAtDetailed(anchor, x, y, floor, &floor, &source);
				//terrain under a closed building shell has no navmesh, the datum must come from one
				if (!found || source != kRecoveryFloorNavmesh || !DrivingDynamics::Finite(floor)) {
					if (diagnostic) {
						diagnostic->reason = "navmesh";
						diagnostic->samples[4].datum = floor;
						diagnostic->samples[4].source = source;
					}
					continue;
				}
				if (FleetOverlaps(NiVector3(x, y, floor), footprintRadius, pc->parentCell)) {
					if (diagnostic) diagnostic->reason = "fleet";
					fleetSkipped++;
					continue;
				}
				RecoveryTarget candidate;
				stats.diagnostic = diagnostic;
				if (!RecoverySurfaceAt(anchor, pc, c, x, y, heading, filterInfo, candidate, stats,
						tilt, kRecoveryFallbackMaximumRoughness, floor, true, false, FLT_MAX))
					continue;
				//steeper ground is allowed along the heading only, a footprint never stands across a slope
				if (fabsf(candidate.roll) > kRecoveryFallbackMaximumTilt) {
					if (diagnostic) diagnostic->reason = "roll";
					continue;
				}
				//a flat rock or platform above the navmesh is a raised floor, not a delivery spot
				if (candidate.raisedFloor) {
					if (diagnostic) diagnostic->reason = "raised";
					raisedSkipped++;
					continue;
				}
				if (diagnostic) diagnostic->reason = "surface-ok";
				candidates[count++] = {candidate,
					(fabsf(candidate.pitch) + fabsf(candidate.roll)) * 800.0f + candidate.roughness * 8.0f, diagnostic};
			}
			std::sort(candidates, candidates + count,
				[](const Scored& a, const Scored& b) { return a.score < b.score; });
			for (UInt32 i = 0; i < count && bodyTests < kMaximumBodyTests; i++) {
				const RecoveryTarget& candidate = candidates[i].target;
				auto* diagnostic = candidates[i].diagnostic;
				bodyTests++;
				if (!RecoveryBodyClear(candidate.position.x, candidate.position.y, candidate.floor,
						heading, front, rear, halfTrack, c, filterInfo, kClearGroundSkyClearance)) {
					if (diagnostic) diagnostic->reason = "body-blocked";
					continue;
				}
				if (diagnostic) diagnostic->reason = "selected";
				*outPosition = candidate.position;
				*outFloor = candidate.floor;
				if (outPitch) *outPitch = candidate.pitch;
				if (outRoll) *outRoll = candidate.roll;
				if (outPlane) *outPlane = candidate.planeHeight;
				Log("sim: clear ground ring %d at %.0f/%.0f/%.0f sampled %u datum %u flat %u body tests %u budget skips %u reject fit %u/%u probe %u/%u/%u raised %u skipped %u fleet %u",
					ring, candidate.position.x, candidate.position.y, candidate.floor, stats.sampled,
					stats.datum, stats.flat, bodyTests, SceneQueries::Stats().budget - budgetBefore, stats.expectedFitReject, stats.collisionFitReject,
					stats.probeMiss, stats.probeMaterialReject, stats.probeFloorReject,
					stats.raisedInvalidReject + stats.raisedDatumReject + stats.raisedNormalReject
						+ stats.raisedSpreadReject,
					raisedSkipped, fleetSkipped);
				return true;
			}
		}
		Log("sim: clear ground nothing within %.0f of %.0f/%.0f sampled %u datum %u flat %u body tests %u budget skips %u reject fit %u/%u probe %u/%u/%u raised %u skipped %u fleet %u",
			maxRadius, centre.x, centre.y, stats.sampled, stats.datum, stats.flat, bodyTests,
			SceneQueries::Stats().budget - budgetBefore,
			stats.expectedFitReject, stats.collisionFitReject, stats.probeMiss, stats.probeMaterialReject,
			stats.probeFloorReject, stats.raisedInvalidReject + stats.raisedDatumReject + stats.raisedNormalReject + stats.raisedSpreadReject,
			raisedSkipped, fleetSkipped);
		return false;
	}

	//the walker's velocity, the engine push channel and its duration. a replacement body
	//that inherits these is dragged straight back to the state it was rescued from
	void ResetWalkerChannels(Actor* veh)
	{
		UInt8* cc = GetCharCtrl(veh);
		if (!cc) return;
		ClearWalkerVelocity(veh); //cc+0x4F0 alone is re-read from the proxy
		memset(cc + 0x500, 0, 16);
		*(float*)(cc + 0x524) = 0;
	}

	void ReplaceDriveProxy(Actor* veh)
	{
		HkDespawnProxy();
		HkSpawnProxy(veh, false);
	}

	//drivetrain, suspension, contact and presentation: what a replacement body has to be
	//met by, with no opinion about where the vehicle is or who is looking at it. skipping
	//this is why a respawned body comes back with the attitude servo and the suspension
	//still holding the pose it was rescued from
	//how fast the vehicle is going and which way it is pointed. a relocation drops this,
	//a body replacement under way does not: the solver republishes it to the fresh body
	//and the vehicle carries its speed through
	void ResetDriveVelocity()
	{
		s_cur->planarMotion.speed = 0;
		s_cur->planarMotion.fvWX = s_cur->planarMotion.fvWY = 0;
		s_moveWX = s_moveWY = 0;
		s_fSpeedAlpha = s_fSteerDeg = 0;
		s_motorcycleIntent = s_motorcycleControl = 0;
		s_fVertVel = s_fVertVel2 = s_fVertAcc = 0;
	}

	void ResetDriveCommonState(TESObjectREFR* veh)
	{
		s_fPitchApply = s_fRollApply = s_fPitchVel = s_fRollVel = 0;
		s_bodyOff = s_fVertVel2 = s_fVertAcc = 0;
		s_iStuck = false;
		s_hoverAscend = s_hoverVertCmd = 0;
		s_visualGroundLift = WheelClearance::stats.groundLift = 0;
		s_airborne = false;
		s_airDur = 0;
		s_airAttitude = DrivingDynamics::AirborneAttitude();
		s_airPresentation = DrivingDynamics::AirbornePresentation();
		s_landingGate = DrivingDynamics::LandingContactGate();
		s_cur->springs.singleTrackRearContact = DrivingDynamics::ContactReleaseGrace();
		s_landImpact = LandingImpact();
		s_landCandidateImpact = LandingImpact();
		s_cur->landingDamage = LandingDamage::State();
		s_landResponse = DrivingDynamics::LandingResponseState();
		s_landCaptureHk = s_landCaptureTime = 0;
		s_landReboundHk = s_landReboundTime = 0;
		s_landReboundPending = false;
		s_roadFollowHk = 0;
		s_tumbleDamage = DrivingDynamics::TumbleDamageState();
		s_fCollVel = s_fCollTimer = s_fCollEnergyKJ = 0;
		s_fCollTumble = false;
		RolloverPose::ClearAttitude(s_cur->rolloverPose, s_tumbleBounceHk);
		s_crashFrames = 0;
		s_prevTrueVel = s_crashSpeed = 0;
		s_realityFrames = 0;
		s_dbgAirUp = 1.0f;
		s_dbgAirGap = s_dbgAirContactGap = 0;
		s_dbgAirChassis = 0;
		s_fFrontGnd = s_fRearGnd = true;
		s_fFrontGrace = s_fRearGrace = 0.35f;
		for (int w = 0; w < 4; w++) {
			s_cur->springs.fSpringLen[w] = s_cur->springs.fLastLen[w] = s_cur->springs.fLastEff[w] = w < 2 ? s_cfg.restLenF : s_cfg.restLenR;
			s_cur->springs.fSuspF[w] = s_cur->springs.fPlus[w] = 0;
			s_cur->springs.fWheelGnd[w] = true;
			s_cur->springs.fWheelSupport[w] = 1.0f;
			s_cur->springs.wheelUnloaded[w] = false;
		}
		ResetTandemPresentation(veh->position.z - 35.0f);
		RoadSupportRuntime::RequestSettledDatum(s_cur->roadSupport, s_cur->springs);
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		ResetDynamicsState(profileID ? profileID : veh->baseForm ? veh->baseForm->refID
																 : 0);
	}

	//the trackers that say where the vehicle was last frame, reseated at a new place
	void SeedDriveTracking(const NiVector3& at)
	{
		s_prevPos = at;
		s_fLastX = at.x;
		s_fLastY = at.y;
		s_fLastZ = at.z;
		s_dbgTrueX = at.x;
		s_dbgTrueY = at.y;
		s_dbgTrueT = 0;
		s_dbgTrueValid = false;
		s_trueHorizMS = s_trueVzMS = s_trueWX = s_trueWY = 0;
	}

	static void ResetRecoveryCamera()
	{
		if (s_aiDriving) return;
		DrivingCameraMotion::SetTrajectory(s_fAlpha, false);
		DrivingCameraMotion::ClearLandingKick();
		s_impactShakeMult = s_impactShakeTime = s_impactShakeDuration = 0;
		s_impactShakePitch = s_impactShakeRoll = 0;
		s_impactShakeApplied = false;
		DrivingCameraMotion::ResetDirector();
		ReleaseSlowmo();
		ArmCameraTrace(kCameraTraceRecovery);
	}

	static TESObjectREFR* RecoveryProxy()
	{
		TESForm* f = s_hkProxyID ? LookupForm(s_hkProxyID) : nullptr;
		return f && f->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)f : nullptr;
	}

	static FlightQuery::Params RecoveryQueryParams(TESObjectREFR* veh)
	{
		FlightQuery::Params params;
		params.excludeRefID[0] = veh->refID;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		params.excludeRefID[1] = pc ? pc->refID : 0;
		params.strictRecovery = true;
		return params;
	}

	static bool RecoveryCast(TESObjectREFR* veh, const RecoveryPolicy::Pose& from,
		const RecoveryPolicy::Pose& to, bool envelope, bool live,
		FlightShell::CastResult& result, const hkMatrix3x4* rotation = nullptr)
	{
		result = {};
		TESObjectREFR* proxy = RecoveryProxy();
		if (!proxy) return false;
		FlightQuery::Params params = RecoveryQueryParams(veh);
		params.rotation = rotation;
		params.parkedRighting = rotation && OneBody::IsHull(veh->refID);
		if (rotation) params.supportMinNormalZ = RecoveryPlacement::kMinimumUp;
		if (envelope) {
			FlightShell::Vec3 lo, hi;
			if (!FlightQuery::ReadShapeAabb(proxy, lo, hi)) return false;
			float x = (std::max)(fabsf(lo.x), fabsf(hi.x));
			float y = (std::max)(fabsf(lo.y), fabsf(hi.y));
			params.envelopeHalfXY = sqrtf(x * x + y * y);
			params.envelopeMinZ = lo.z;
			params.envelopeMaxZ = hi.z;
		}
		FlightShell::CastRequest request;
		request.kind = RecoveryPolicy::Distance(from, to) < 0.01f
			? FlightShell::kCastOverlapVerify
			: FlightShell::kCastRouteSegment;
		request.shape = envelope ? FlightShell::kShapeYawEnvelope : FlightShell::kShapeExactLive;
		request.useLiveOrientation = live;
		request.yaw = to.yaw - 1.57079633f;
		request.startPos = {from.x, from.y, from.z};
		request.endPos = {to.x, to.y, to.z};
		return FlightQuery::Execute(proxy, request, result, params) && result.valid
			&& !(result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
	}

	static RecoveryPolicy::Sample ReadManualRecovery(TESObjectREFR* veh, float dt, bool probe)
	{
		RecoveryPolicy::Sample in;
		if (!veh || !veh->parentCell) return in;
		in.vehicle = veh->refID;
		in.cell = veh->parentCell->refID;
		TESWorldSpace* world = veh->parentCell->IsInterior() ? nullptr : veh->parentCell->worldSpace;
		in.world = world ? world->refID : 0;
		in.flight = s_cfg.hoverBike || s_cfg.fixedWing || IsVtolAircraft(s_cfg);
		in.race = Racing::ServiceBlocked(in.vehicle);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		in.combat = pc && pc->isInCombat;
		in.pose = {veh->position.x, veh->position.y, veh->position.z, s_heading};
		in.speed = s_trueHorizMS;
		in.vertical = s_trueVzMS;
		in.up = cosf(s_fPitchApply) * cosf(s_fRollApply);
		TESObjectREFR* proxy = RecoveryProxy();
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = proxy ? (hkpRigidBody*)HkResolveBody(proxy, &wrapper, &root) : nullptr;
		//a missing body is unavailable, not evidence of a broken transform
		in.available = body && body->pWorld && s_driving;
		if (body) {
			UInt8 type = body->motion.type;
			in.available = in.available && (type == hkpMotion::kMotionType_Dynamic || type == hkpMotion::kMotionType_Sphere || type == hkpMotion::kMotionType_Box || type == hkpMotion::kMotionType_ThinBox);
		}
		in.valid = RecoveryPolicy::Finite(in.pose) && std::isfinite(in.speed)
			&& std::isfinite(in.vertical);
		if (body) {
			const auto& transform = body->motion.motionState.transform;
			const auto& p = transform.translation;
			in.pose.x = p.x * kGameUnitsPerHavok;
			in.pose.y = p.y * kGameUnitsPerHavok;
			in.pose.z = p.z * kGameUnitsPerHavok;
			const auto& v = body->motion.linVelocity;
			const auto& a = body->motion.angVelocity;
			float scale = kHavokPerGameVel * 70;
			float speed = sqrtf(v.x * v.x + v.y * v.y) / scale;
			float vertical = v.z / scale;
			in.speed = (std::max)(in.speed, speed);
			if (fabsf(vertical) > fabsf(in.vertical)) in.vertical = vertical;
			in.angular = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
			const float* matrix = (const float*)&transform.rotation;
			in.up = matrix[10];
			in.valid = in.valid && RecoveryPolicy::Finite(in.pose) && std::isfinite(speed)
				&& std::isfinite(vertical) && std::isfinite(in.angular);
			for (int i = 0; i < 12; ++i) in.valid = in.valid && std::isfinite(matrix[i]);
		}
		auto& state = s_cur->recovery;
		if (in.valid && state.initialized && state.latest.valid
			&& RecoveryPolicy::SamePlace(state.latest, in) && dt > 0) {
			float x = in.pose.x - state.latest.pose.x, y = in.pose.y - state.latest.pose.y;
			in.speed = (std::max)(in.speed, sqrtf(x * x + y * y) / (70 * dt));
			float vertical = (in.pose.z - state.latest.pose.z) / (70 * dt);
			if (fabsf(vertical) > fabsf(in.vertical)) in.vertical = vertical;
		}
		in.forward = s_actions.throttle;
		in.reverse = s_actions.reverse;
		in.braked = s_actions.brake > 0.1f || s_actions.handbrake > 0.1f;
		in.powered = !IsMotorized(s_cfg) || (s_engineOn && (!s_cfg.fuelOn || Persist(s_vehRefID, s_cfg).fuel > 0));
		//the collision damage cooldown is not evidence that the body is still moving
		in.transient = s_jumpGrace > 0 || s_landCaptureTime > 0 || s_landReboundTime > 0
			|| s_landingGate.candidate;
		bool fresh = s_cur->contacts.recoveryGroundFrame != 0
			&& DrivablesFrame() - s_cur->contacts.recoveryGroundFrame <= 1;
		in.stableWheels = fresh && s_fPhHit[0] && s_fPhHit[1] && s_fPhHit[2] && s_fPhHit[3]
			&& !s_airborne && !s_landingGate.flight;
		in.supported = in.stableWheels;
		//a car on its roof has no wheel on anything and the near-ground probe below comes and
		//goes with the cast budget. for it, grounded means not falling
		if (in.up < RecoveryPolicy::kOverturnedUp && std::isfinite(in.vertical) && fabsf(in.vertical) < 0.5f)
			in.supported = true;
		if (!in.valid || !in.available || in.flight || (in.race && in.up >= RecoveryPolicy::kOverturnedUp)) return in;
		if (probe) {
			s_cur->recoveryNearGround = false;
			s_cur->recoveryNoFloor = false;
			s_cur->recoveryBelowTerrain = false;
			s_cur->recoveryProbePose = in.pose;
			if (!in.supported && in.speed < RecoveryPolicy::kMovingSpeed
				&& fabsf(in.vertical) < RecoveryPolicy::kGroundRockSpeed) {
				RecoveryPolicy::Pose below = in.pose;
				below.z -= 30;
				FlightShell::CastResult result;
				if (RecoveryCast(veh, in.pose, below, false, true, result))
					s_cur->recoveryNearGround = !result.trafficVeto
						&& ((result.hasSupport && result.supportNormal.z >= 0.55f)
							|| (result.startOverlap && result.startNormal.z >= 0.55f));
			}
			if (!in.supported && in.vertical < -1) {
				float fraction = 1, floor = 0;
				bool complete = false;
				bool hit = ProbeRay(in.pose.x, in.pose.y, in.pose.z,
					in.pose.x, in.pose.y, in.pose.z - 8192,
					VehicleFilterInfo(veh, 37), &fraction, nullptr, nullptr, nullptr,
					nullptr, nullptr, true, &complete);
				bool datum = RecoveryFloorAt(veh, in.pose.x, in.pose.y, in.pose.z, &floor);
				s_cur->recoveryNoFloor = complete && !hit && (!datum || floor > in.pose.z);
				if (!veh->parentCell->IsInterior()) {
					NiPoint2 xy = {in.pose.x, in.pose.y};
					float terrain = 0;
					TES* tes = TES::GetSingleton();
					if (tes && tes->GetTerrainHeight(&xy, &terrain) && std::isfinite(terrain)) {
						s_cur->recoveryBelowTerrain = in.pose.z < terrain - 280;
						if (terrain <= in.pose.z) s_cur->recoveryNoFloor = false;
					}
				}
			}
		}
		if (RecoveryPolicy::Distance(in.pose, s_cur->recoveryProbePose) < 35)
			in.supported = in.supported || s_cur->recoveryNearGround;
		in.noFloor = s_cur->recoveryNoFloor;
		in.belowTerrain = s_cur->recoveryBelowTerrain;
		return in;
	}

	void ObserveManualRecovery(TESObjectREFR* veh, float dt)
	{
		if (s_aiDriving || s_cfg.livingMount || s_cfg.boat || s_cfg.fixedWing) return;
		s_cur->recoveryProbeTimer -= dt;
		bool probe = s_cur->recoveryProbeTimer <= 0;
		if (probe) s_cur->recoveryProbeTimer = 0.25f;
		auto& state = s_cur->recovery;
		RecoveryPolicy::Observe(state, ReadManualRecovery(veh, dt, probe), dt, s_mountPhase != 0);
		if (!s_mountPhase && RecoveryPolicy::ArmedReady(state)) {
			state.armed = 0;
			RequestManualRecovery();
		}
	}

	static const char* RecoveryNotice(RecoveryPolicy::Reason reason)
	{
		using RecoveryPolicy::Reason;
		switch (reason) {
			case Reason::Healthy: return "If you're stuck, try driving briefly first.";
			case Reason::Moving: return "Stop the vehicle before recovering.";
			case Reason::Airborne: return "Cannot recover during a fall or jump.";
			case Reason::Settling: return "Let the vehicle settle before recovering.";
			case Reason::Flight: return "Recovery is unavailable for flight vehicles.";
			case Reason::Race: return "During a race, recovery can only right an overturned car. Stop and let it settle first.";
			case Reason::Invalid: return "No verified recovery position for this physics fault.";
			case Reason::Combat: return "Cannot recover during combat.";
			default: return "Vehicle recovery safety check unavailable.";
		}
	}

	//the tyres rest at the onebody datum, below a hull raised clear of them
	static float RestingBottom(float hullBottom)
	{
		return s_cfg.oneBody && UsesTyreContact(s_cfg)
			? (std::min)(hullBottom, -OneBody::kRestClearance)
			: hullBottom;
	}

	static float RestingBottom(const hkMatrix3x4& rotation, float hullBottom)
	{
		if (!s_cfg.oneBody || !UsesTyreContact(s_cfg)) return hullBottom;
		float front = EffectiveDynamicsFrontDistance(s_cfg), rear = EffectiveDynamicsRearDistance(s_cfg);
		float halfTrack = s_cfg.bicycle ? 0 : EffectiveDynamicsHalfTrack(s_cfg, 35.0f);
		float bottom = hullBottom;
		for (float x : {front, -rear})
			for (float y : {-halfTrack, halfTrack}) {
				float z = rotation.cr[0][2] * x + rotation.cr[1][2] * y - rotation.cr[2][2] * OneBody::kRestClearance;
				if (std::isfinite(z) && z < bottom) bottom = z;
			}
		return bottom;
	}

	static bool RightingHeightReference(hkpRigidBody* body, const hkMatrix3x4& rotation,
		float sourceZ, float& referenceZ)
	{
		if (!body || !body->cdBody.shape || !std::isfinite(sourceZ)) return false;
		hkTransform before, after;
		before.rotation = body->motion.motionState.transform.rotation;
		after.rotation = rotation;
		before.translation = hkVector4(0, 0, 0, 0);
		after.translation = hkVector4(0, 0, 0, 0);
		hkDiagonal oldBounds, newBounds;
		body->cdBody.shape->GetSpaceDiagonal(&before, 0, &oldBounds);
		body->cdBody.shape->GetSpaceDiagonal(&after, 0, &newBounds);
		if (!std::isfinite(oldBounds.pt0.z) || !std::isfinite(oldBounds.pt1.z)
			|| !std::isfinite(newBounds.pt0.z) || !std::isfinite(newBounds.pt1.z)
			|| oldBounds.pt1.z <= oldBounds.pt0.z || newBounds.pt1.z <= newBounds.pt0.z)
			return false;
		//compare resting bottoms: a flipped offset hull moves its origin when righted on the same floor
		referenceZ = sourceZ + RestingBottom(before.rotation, oldBounds.pt0.z * kGameUnitsPerHavok)
			- RestingBottom(after.rotation, newBounds.pt0.z * kGameUnitsPerHavok);
		return std::isfinite(referenceZ);
	}

	static hkpRigidBody* RecoveryMappedBody(TESObjectREFR* veh)
	{
		//casts use body space; transformed wrappers need a separate placement contract
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(RecoveryProxy(), &wrapper, &root);
		if (!body || !wrapper || !PlayerCharacter::GetSingleton()) return nullptr;
		hkVector4 origin;
		hkQuaternion orientation;
		((bhkRigidBody*)wrapper)->GetPosition(&origin);
		((bhkRigidBody*)wrapper)->GetRotation(&orientation);
		const auto& p = body->motion.motionState.transform.translation;
		const auto& q = body->motion.motionState.sweptTransform.rotation1;
		float norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
		float error = fabsf(origin.x - p.x) + fabsf(origin.y - p.y) + fabsf(origin.z - p.z);
		float same = fabsf(orientation.x - q.x) + fabsf(orientation.y - q.y)
			+ fabsf(orientation.z - q.z) + fabsf(orientation.w - q.w);
		float opposite = fabsf(orientation.x + q.x) + fabsf(orientation.y + q.y)
			+ fabsf(orientation.z + q.z) + fabsf(orientation.w + q.w);
		float rotationError = (std::min)(same, opposite);
		if (!std::isfinite(error) || !std::isfinite(rotationError)
			|| !std::isfinite(norm) || fabsf(norm - 1) > 0.02f
			|| error > 0.001f || rotationError > 0.00001f) {
			Log("recovery: wrapper/body mapping unavailable for %08X", veh->refID);
			return nullptr;
		}
		return body;
	}

	TESObjectREFR* ReadRecoverySource(TESObjectREFR* veh, RecoveryPolicy::Pose& source,
		hkMatrix3x4& rotation, float& bottom)
	{
		auto body = RecoveryMappedBody(veh);
		if (!body || !body->cdBody.shape) return nullptr;
		const auto& transform = body->motion.motionState.transform;
		rotation = transform.rotation;
		source.x = transform.translation.x * kGameUnitsPerHavok;
		source.y = transform.translation.y * kGameUnitsPerHavok;
		source.z = transform.translation.z * kGameUnitsPerHavok;
		if (!RecoveryPolicy::Finite(source)) return nullptr;
		hkTransform relative = transform;
		relative.translation = hkVector4(0, 0, 0, 0);
		hkDiagonal bounds;
		//0xcfafbc calls this same native get-aabb slot with transform, tolerance, output.
		body->cdBody.shape->GetSpaceDiagonal(&relative, 0, &bounds);
		bottom = RestingBottom(rotation, bounds.pt0.z * kGameUnitsPerHavok);
		if (!std::isfinite(bottom) || !std::isfinite(bounds.pt1.z)
			|| bounds.pt1.z <= bounds.pt0.z) return nullptr;
		return RecoveryProxy();
	}

	static bool ManualTarget(TESObjectREFR* veh, const RecoveryPolicy::Pose& at,
		RecoveryPolicy::Pose& target, unsigned& budget, hkMatrix3x4* rightRotation = nullptr,
		FlightShell::Vec3* separate = nullptr, bool* clearanceOnly = nullptr, bool ownFootprint = false,
		RecoveryTarget* surfaceOut = nullptr, const char** quietReject = nullptr)
	{
		//a bulk search takes the reject stage back instead of a log line per candidate
		bool verbose = !quietReject;
		auto reject = [&](const char* stage) {
			if (quietReject) *quietReject = stage;
			else
				Log("recovery: target rejected %s ref %08X at %.1f/%.1f/%.1f heading %.3f right %u",
					stage, veh->refID, at.x, at.y, at.z, at.yaw, rightRotation ? 1u : 0u);
			return false;
		};
		if (!budget) return reject("budget");
		--budget;
		if (!RecoveryPolicy::Finite(at)) return reject("invalid-pose");
		auto body = RecoveryMappedBody(veh);
		if (!body) return reject("body-unavailable");
		RecoveryTarget surface;
		RecoverySearchStats stats;
		float maximumTilt = rightRotation ? RecoveryPlacement::kMaximumTilt : kRecoveryFallbackMaximumTilt;
		//a car being righted was driving this ground a moment ago, whatever its ruts
		float maximumRoughness = rightRotation ? kRecoveryFallbackMaximumRoughness * 2 : kRecoveryFallbackMaximumRoughness;
		if (!RecoverySurfaceAt(veh, PlayerCharacter::GetSingleton(), s_cfg, at.x, at.y,
				at.yaw, VehicleFilterInfo(veh, 37), surface, stats, maximumTilt,
				maximumRoughness, at.z, true, rightRotation != nullptr)) {
			//log the probes used for this decision, not a second survey at a different height
			const auto& trace = stats.nearestReject;
			if (trace.valid && verbose) {
				const auto& hit = trace.selectedHit;
				Log("recovery: surface rejected stage %s probe %s sample %d datum %.1f/%.1f/%.1f/%.1f/%.1f ground %.1f/%.1f/%.1f/%.1f/%.1f valid %u%u%u%u%u fit %.3f/%.3f rough %.1f",
					RecoveryRejectStageName(trace.stage), RecoveryProbeRejectName(trace.probe), trace.sample,
					trace.expected[0], trace.expected[1], trace.expected[2], trace.expected[3], trace.expected[4],
					trace.ground[0], trace.ground[1], trace.ground[2], trace.ground[3], trace.ground[4],
					trace.groundValid[0] ? 1u : 0u, trace.groundValid[1] ? 1u : 0u,
					trace.groundValid[2] ? 1u : 0u, trace.groundValid[3] ? 1u : 0u, trace.groundValid[4] ? 1u : 0u,
					trace.expectedFit.pitch, trace.expectedFit.roll, trace.expectedFit.roughness);
				if (hit.serial) Log("recovery: surface hit ref %08X base %08X layer %u type %u motion %u normal %.2f/%.2f/%.2f material %d busy %u budget %u invalid %u",
					hit.ownerRefID, hit.ownerBaseID, hit.layer, hit.collisionType, hit.motionType,
					hit.normal.x, hit.normal.y, hit.normal.z, hit.material, hit.busy, hit.budget, hit.invalid);
			}
			return reject("surface");
		}
		if (surfaceOut) *surfaceOut = surface;
		FlightShell::Vec3 lo, hi;
		if (!FlightQuery::ReadShapeAabb(RecoveryProxy(), lo, hi)) return reject("shape-bounds");
		float bottom = RestingBottom(lo.z);
		target = {at.x, at.y, surface.floor + 2 - bottom, at.yaw};
		if (rightRotation) {
			if (!RecoveryPlacement::GroundRotation(at.yaw, surface.pitch, surface.roll, rightRotation->cr)
				|| !RecoveryPlacement::SeatHeight(surface.planeHeight, surface.roughness,
					bottom, rightRotation->cr[2][2], target.z)) return reject("ground-attitude");
		}
		//the remembered support is not a licence to climb to a different floor
		float liftLimit = rightRotation ? (std::max)(35.0f, hi.z - bottom + 12) : 35;
		float heightReference = at.z;
		if (rightRotation && !RightingHeightReference(body, *rightRotation, at.z, heightReference))
			return reject("rotated-shape-bounds");
		float firstZ = target.z;
		FlightShell::CastResult result;
		//only a footprint the vehicle already occupies may be lifted clear of its floor
		unsigned attempts = rightRotation || ownFootprint ? 4 : 1;
		for (unsigned i = 0; i < attempts; ++i) {
			target.z = firstZ + i * (RecoveryPlacement::kExtraLift / 3);
			if (fabsf(target.z - heightReference) > liftLimit) {
				if (verbose) Log("recovery: height rejected target %.1f source %.1f rotated %.1f limit %.1f floor %.1f shapeZ %.1f/%.1f pitch/roll %.3f/%.3f",
					target.z, at.z, heightReference, liftLimit, surface.planeHeight, lo.z, hi.z, surface.pitch, surface.roll);
				return reject("height");
			}
			bool queried = RecoveryCast(veh, target, target, false, false, result, rightRotation);
			if (queried && !result.startOverlap && !result.hasObstruction && !result.trafficVeto) {
				if (rightRotation && verbose) Log("recovery: right target %.1f/%.1f/%.1f pitch/roll %.3f/%.3f rough %.1f extraLift %.1f originShift %.1f",
					target.x, target.y, target.z, surface.pitch, surface.roll, surface.roughness, target.z - firstZ, heightReference - at.z);
				return true;
			}
			if (verbose) Log("recovery: clearance rejected query %u z %.1f overlap %u obstruction %u traffic %08X mask %08X hits %u normal %.2f/%.2f/%.2f",
				queried ? 1u : 0u, target.z, result.startOverlap ? 1u : 0u,
				result.hasObstruction ? 1u : 0u, result.trafficRefID, result.rejectMask, result.hitCount,
				result.startNormal.x, result.startNormal.y, result.startNormal.z);
			if (separate && queried && result.startOverlap) *separate = result.startNormal;
			//only a small floor intersection can justify lifting; never escape a wall or traffic
			if (!queried || !RecoveryPlacement::CanLift(result)) break;
		}
		//the surface fit stands, only the clearance cast objected, target keeps the unlifted pose
		target.z = firstZ;
		if (clearanceOnly) *clearanceOnly = true;
		return reject("clearance");
	}

	//a ride lying against a wall has no room to stand up in place, walk the
	//target out along the obstruction normal. a ride bedded in rubble reports a
	//flat normal with steep hits beside it, so that walks back the way it came
	static bool WalkRightTarget(TESObjectREFR* veh, const RecoveryPolicy::Pose& source,
		const FlightShell::Vec3& obstruction, RecoveryPolicy::Pose& target, hkMatrix3x4& rotation)
	{
		FlightShell::Vec3 separate = obstruction;
		float nx = separate.x, ny = separate.y, n = sqrtf(nx * nx + ny * ny);
		float fx = sinf(source.yaw), fy = cosf(source.yaw);
		bool wall = std::isfinite(n) && n >= 0.3f;
		float dirs[4][2] = {{-fx, -fy}, {-fx, -fy}, {-fy, fx}, {fy, -fx}};
		float dist[4] = {60.0f, 120.0f, 60.0f, 60.0f};
		if (wall) {
			for (auto& d : dirs) {
				d[0] = nx / n;
				d[1] = ny / n;
			}
			dist[0] = 45.0f;
			dist[1] = 90.0f;
			dist[2] = 135.0f;
			dist[3] = 0;
		}
		for (unsigned i = 0; i < 4 && dist[i] > 0; ++i) {
			RecoveryPolicy::Pose shifted = source;
			shifted.x += dirs[i][0] * dist[i];
			shifted.y += dirs[i][1] * dist[i];
			unsigned budget = 1;
			if (ManualTarget(veh, shifted, target, budget, &rotation, &separate)) {
				Log("recovery: right target walked %.0f units %s", dist[i],
					wall ? "off the obstruction" : i < 2 ? "back along the heading"
														 : "to the side");
				return true;
			}
		}
		return false;
	}

	static void ResetRightedMountPresentation(TESObjectREFR* veh)
	{
		//righting moves the physical datum; the pre-righting world height is no
		//longer a stance to hold through suspension settlement
		s_hkMountAlignValid = s_hkWheelBaselinePending = false;
		s_hkMountVisualActive = false;
		s_hkMountTime = s_hkMountStableTime = s_hkMountVisualTime = 0;
		s_hkLeanTrim = s_hkPresZ = s_hkPresVel = s_hkPresPrevVz = 0;
		if (!s_cur->mountSuspension.restingWheelPose && !UsesSuspensionContactAuthority(s_cfg)) {
			s_hkWheelParkValid = false;
			s_cur->mountSuspension.hkRigDrop = -1;
			s_cur->mountSuspension.rigDropAuto = HavokBody::MountRigDrop(-1000.0f, s_cfg.rigDrop, false);
			ResetParkedPoseChannels(veh);
		}
		RoadSupportRuntime::DiscardDatum(s_cur->roadSupport, s_cur->springs);
		Log("mount right: discarded pre-righting presentation datum");
	}

	//the player stands a ride up facing the way they look
	static bool MountRiderHeading(bool unoccupied, float& heading)
	{
		if (!unoccupied && s_aiDriving) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !std::isfinite(pc->rotation.z)) return false;
		heading = pc->rotation.z;
		return true;
	}

	constexpr float kMountRightMaxSpeed = 0.75f;
	constexpr float kMountRightMaxAngularSpeed = 0.75f;

	MountRightResult RightVehicleForMount(TESObjectREFR* veh, bool unoccupied, float* standUp)
	{
		if (standUp) *standUp = NAN;
		if (!veh || !veh->parentCell || veh->refID != s_vehRefID
			|| (!unoccupied && (!s_driving || s_cur->passiveMotion)))
			return kMountRightFailed;
		TESObjectREFR* proxy = RecoveryProxy();
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = proxy ? (hkpRigidBody*)HkResolveBody(proxy, &wrapper, &root) : nullptr;
		if (!body || !wrapper || !root || !body->pWorld) return kMountRightFailed;
		const auto& transform = body->motion.motionState.transform;
		float matrix[9];
		for (unsigned r = 0; r < 3; ++r)
			for (unsigned c = 0; c < 3; ++c) matrix[r * 3 + c] = transform.rotation.cr[c][r];
		for (float value : matrix)
			if (!std::isfinite(value)) return kMountRightFailed;
		if (!HavokBody::MountRightingNeeded(matrix[8])) return kMountRightUnchanged;
		const auto& v = body->motion.linVelocity;
		const auto& a = body->motion.angVelocity;
		float scale = kHavokPerGameVel * 70;
		float speed = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z) / scale;
		float angular = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
		if (!std::isfinite(speed) || !std::isfinite(angular)
			|| speed > kMountRightMaxSpeed || angular > kMountRightMaxAngularSpeed) {
			Log("mount right: moving ref %08X speed %.2f angular %.2f", veh->refID, speed, angular);
			return kMountRightFailed;
		}
		const auto& p = transform.translation;
		RecoveryPolicy::Pose source = {p.x * kGameUnitsPerHavok, p.y * kGameUnitsPerHavok,
			p.z * kGameUnitsPerHavok, HavokBody::MountHeadingFromMatrix(matrix, s_heading)};
		float headings[2] = {source.yaw, source.yaw};
		unsigned headingCount = 1;
		if (MountRiderHeading(unoccupied, headings[0])) headingCount = 2;
		RecoveryPolicy::Pose target, inPlace[2];
		hkMatrix3x4 groundRotation, inPlaceRotation[2];
		bool inPlaceFits[2] = {};
		bool placed = false;
		for (unsigned h = 0; h < headingCount && !placed; ++h) {
			RecoveryPolicy::Pose facing = source;
			facing.yaw = headings[h];
			FlightShell::Vec3 separate;
			unsigned budget = 1;
			placed = ManualTarget(veh, facing, target, budget, &groundRotation, &separate, &inPlaceFits[h]);
			inPlace[h] = target;
			memcpy(&inPlaceRotation[h], &groundRotation, sizeof(groundRotation));
			if (!placed) placed = WalkRightTarget(veh, facing, separate, target, groundRotation);
		}
		//a still ride always stands up where it lies. the clearance cast guards teleport
		//recoveries, an upright shell brushing rubble is havok's to resolve
		for (unsigned h = 0; h < headingCount && !placed; ++h) {
			if (!inPlaceFits[h]) continue;
			target = inPlace[h];
			memcpy(&groundRotation, &inPlaceRotation[h], sizeof(groundRotation));
			placed = true;
			Log("mount right: no clear placement, standing %08X up in place", veh->refID);
		}
		//no probe agrees on the ground, but a still ride is lying on it: the lowest corner
		//of its own shape in its current attitude is the floor the upright shell sits on
		FlightShell::Vec3 lo, hi;
		if (!placed && FlightQuery::ReadShapeAabb(proxy, lo, hi)
			&& RecoveryPlacement::GroundRotation(source.yaw, 0, 0, groundRotation.cr)) {
			float floor = FLT_MAX;
			for (unsigned corner = 0; corner < 8; ++corner) {
				float cx = corner & 1 ? hi.x : lo.x, cy = corner & 2 ? hi.y : lo.y, cz = corner & 4 ? hi.z : lo.z;
				float z = source.z + matrix[6] * cx + matrix[7] * cy + matrix[8] * cz;
				if (z < floor) floor = z;
			}
			if (std::isfinite(floor)) {
				target = {source.x, source.y, floor + 2 - RestingBottom(lo.z), source.yaw};
				placed = true;
				Log("mount right: no surface fit, standing %08X up on its own footprint, floor %.1f",
					veh->refID, floor);
			}
		}
		if (!placed) return kMountRightFailed;
		if (standUp) *standUp = groundRotation.cr[2][2];
		//already standing on the ground the fit chose, a slope past the flat threshold is a stance
		float standing = transform.rotation.cr[2][0] * groundRotation.cr[2][0]
			+ transform.rotation.cr[2][1] * groundRotation.cr[2][1]
			+ transform.rotation.cr[2][2] * groundRotation.cr[2][2];
		if (std::isfinite(standing) && standing >= 0.9995f && fabsf(target.x - source.x) < 8
			&& fabsf(target.y - source.y) < 8 && fabsf(target.z - source.z) < 12) {
			Log("mount right: %08X already stands on its ground, up %.3f", veh->refID, matrix[8]);
			return kMountRightUnchanged;
		}
		if (headingCount > 1)
			Log("mount right: rider heading %.3f lying heading %.3f, standing on %s",
				headings[0], source.yaw, target.yaw == headings[0] ? "rider" : "lying");
		UInt32 vehicleID = veh->refID, proxyID = proxy->refID, cellID = veh->parentCell->refID;
		VehicleSessionState* bank = s_cur;
		bool driving = s_driving, passive = s_cur->passiveMotion;
		hkpRigidBody* expectedBody = body;
		auto refresh = [&]() {
			if (s_cur != bank || s_driving != driving || s_cur->passiveMotion != passive
				|| s_vehRefID != vehicleID || s_hkProxyID != proxyID)
				return false;
			veh = ResolveVehicleRef();
			proxy = RecoveryProxy();
			if (!veh || !proxy || !veh->parentCell || veh->parentCell->refID != cellID) return false;
			body = (hkpRigidBody*)HkResolveBody(proxy, &wrapper, &root);
			return body == expectedBody && wrapper && root;
		};
		if (!refresh()) return kMountRightFailed;
		hkQuaternion rotation;
		rotation = groundRotation;
		NiMatrix33 sceneRotation;
		for (unsigned r = 0; r < 3; ++r)
			for (unsigned c = 0; c < 3; ++c) sceneRotation.cr[r][c] = groundRotation.cr[c][r];
		NiVector3 angles = SceneWorldAngles(sceneRotation);
		NiVector3 at = {target.x, target.y, target.z};
		NiTransform inverseParent;
		if (root->m_parent) {
			float scale = root->m_parent->m_transformWorld.scale;
			if (!std::isfinite(scale) || scale <= 0.001f) return kMountRightFailed;
			root->m_parent->m_transformWorld.GetInverse(inverseParent);
		}
		if (veh->IsActor()) {
			TeleportActor((Actor*)veh, at);
			if (!refresh() || !veh->IsActor()) return kMountRightFailed;
			SetAngleZ((Actor*)veh, 0, 0, target.yaw);
			if (!refresh() || !veh->IsActor()) return kMountRightFailed;
			ResetWalkerChannels((Actor*)veh);
			ResetFallTime((Actor*)veh, GetCharCtrl((Actor*)veh));
		} else {
			veh->position = at;
			veh->rotation = angles;
		}
		proxy->position = at;
		proxy->rotation = angles;
		root->m_transformLocal.rotate = sceneRotation;
		root->LocalTranslate() = at;
		if (root->m_parent) {
			root->m_transformLocal.rotate = inverseParent.rotate;
			root->m_transformLocal.rotate.MultiplyMatrices(sceneRotation);
			root->LocalTranslate().SetPS((inverseParent.rotate * at.PS())
					* _mm_set_ps1(inverseParent.scale)
				+ inverseParent.translate.PS());
		}
		UpdateSceneObject((UInt8*)root);
		if (!refresh()) return kMountRightFailed;
		hkVector4 position(at.x / kGameUnitsPerHavok, at.y / kGameUnitsPerHavok,
			at.z / kGameUnitsPerHavok, 0);
		((bhkRigidBody*)wrapper)->SetPositionAndRotation(&position, &rotation);
		if (!refresh()) return kMountRightFailed;
		hkVector4 zero(0, 0, 0, 0);
		body->motion.SetLinearVelocity(&zero);
		body->motion.SetAngularVelocity(&zero);
		s_fAlpha = s_heading = target.yaw;
		ResetDriveCommonState(veh);
		ResetDriveVelocity();
		ResetRightedMountPresentation(veh);
		s_hkRollover = HavokBody::PhysicalRolloverState();
		s_hkPrevCmdValid = s_hkPrevVzValid = false;
		s_impactBailoutPending = s_balanceBailoutPending = false;
		SeedDriveTracking(at);
		Log("mount right: applied ref %08X up %.2f target %.1f/%.1f/%.1f heading %.3f",
			vehicleID, matrix[8], at.x, at.y, at.z, target.yaw);
		return kMountRightApplied;
	}

	MountRightResult PrepareVehicleForMount(TESObjectREFR* veh)
	{
		if (!veh || !veh->parentCell || veh->IsDeleted() || veh->GetDisabled()) return kMountRightFailed;
		Config* profile = ProfileForVehicle(veh);
		if (!profile || !RightsOnEntry(*profile) || !OneBody::IsHull(veh->refID)) return kMountRightUnchanged;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(veh, &wrapper, &root);
		if (!body || !wrapper || !root || !body->pWorld) return kMountRightFailed;
		float up = body->motion.motionState.transform.rotation.cr[2][2];
		if (!std::isfinite(up)) return kMountRightFailed;
		if (!HavokBody::MountRightingNeeded(up)) {
			float visibleUp = root->WorldRotate().cr[2][2];
			if (!std::isfinite(visibleUp)) return kMountRightFailed;
			return HavokBody::MountRightingNeeded(visibleUp) ? kMountRightWaiting : kMountRightUnchanged;
		}
		const auto& v = body->motion.linVelocity;
		const auto& a = body->motion.angVelocity;
		float speed = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z) / (kHavokPerGameVel * 70);
		float angular = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
		if (!std::isfinite(speed) || !std::isfinite(angular)) return kMountRightFailed;
		if (speed > kMountRightMaxSpeed || angular > kMountRightMaxAngularSpeed) return kMountRightWaiting;
		//keep the coast's ownership until mounting commits. parked hulls only need a
		//temporary bank for the existing surface-fit and obstruction placement routine.
		std::unique_ptr<VehicleSessionState> parked;
		VehicleSessionState* bank = UnoccupiedCoastBank(veh->refID);
		if (!bank) {
			parked.reset(new (std::nothrow) VehicleSessionState());
			if (!parked) return kMountRightFailed;
			bank = parked.get();
			bank->cfg = *profile;
			bank->vehRefID = bank->hkProxyID = veh->refID;
			bank->heading = veh->rotation.z + 1.57079633f;
		}
		BankScope scope(bank);
		UInt32 id = veh->refID;
		float standUp = NAN;
		MountRightResult result = RightVehicleForMount(veh, true, &standUp);
		if (result != kMountRightApplied) return result;
		//the body publishes first; its scene root can follow on the next update.
		TESForm* form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESObjectREFR) return kMountRightFailed;
		veh = (TESObjectREFR*)form;
		if (veh->IsDeleted() || veh->GetDisabled() || !veh->parentCell) return kMountRightFailed;
		body = (hkpRigidBody*)HkResolveBody(veh, &wrapper, &root);
		float physicalUp = body ? body->motion.motionState.transform.rotation.cr[2][2] : NAN;
		float visibleUp = root ? root->WorldRotate().cr[2][2] : NAN;
		if (!body || !root || !std::isfinite(physicalUp) || !HavokBody::MountRighted(physicalUp, standUp)
			|| !std::isfinite(visibleUp)) {
			Log("mount right: post-move stance refused %08X body %p root %p physicalUp %.3f visibleUp %.3f standUp %.3f",
				id, body, root, physicalUp, visibleUp, standUp);
			return kMountRightFailed;
		}
		if (!HavokBody::MountRighted(visibleUp, standUp)) {
			Log("mount right: physical stance ready %08X, scene awaiting sync visibleUp %.3f", id, visibleUp);
			return kMountRightSceneWaiting;
		}
		return result;
	}

	bool MountRightWaits(TESObjectREFR* veh)
	{
		Config* profile = veh && veh->parentCell ? ProfileForVehicle(veh) : nullptr;
		if (!profile || !RightsOnEntry(*profile) || !OneBody::IsHull(veh->refID)) return false;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(veh, &wrapper, &root);
		if (!body || !HavokBody::MountRightingNeeded(body->motion.motionState.transform.rotation.cr[2][2])) return false;
		const auto& v = body->motion.linVelocity;
		const auto& a = body->motion.angVelocity;
		float speed = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z) / (kHavokPerGameVel * 70);
		float angular = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
		return !(speed <= kMountRightMaxSpeed && angular <= kMountRightMaxAngularSpeed);
	}

	//a reseat frees a car caught by its attitude, a hump under the middle is the snag itself
	bool SeatRecoverySpot(TESObjectREFR* veh, const RecoveryPolicy::Pose& at, bool inPlace,
		hkMatrix3x4& rotation, StuckRecovery::Fit& fit, const char*& rejected)
	{
		unsigned budget = 1;
		RecoveryTarget surface;
		rejected = nullptr;
		if (!ManualTarget(veh, at, fit.target, budget, &rotation, nullptr, nullptr, false, &surface, &rejected))
			return false;
		fit.pitch = surface.pitch;
		fit.roll = surface.roll;
		fit.roughness = surface.roughness;
		//a twisted footprint rests on its high diagonal, the low wheels hang twice the residual
		if (!s_cfg.bicycle && 2 * surface.wheelResidual > StuckRecovery::WheelReach(s_cfg)) {
			rejected = "wheel-reach";
			return false;
		}
		float water = 0;
		if (ProbeWaterHeight({at.x, at.y, surface.planeHeight}, veh->parentCell, water)
			&& water - surface.planeHeight > StuckRecovery::kMaximumWaterDepth) {
			rejected = "water";
			return false;
		}
		float datum = 0;
		UInt8 source = kRecoveryFloorNone;
		fit.offNavmesh = !RecoveryFloorAtDetailed(veh, at.x, at.y, surface.planeHeight, &datum, &source)
			|| source != kRecoveryFloorNavmesh || !(fabsf(datum - surface.planeHeight) <= kRecoveryFloorTolerance);
		if (!inPlace) return true;
		auto body = RecoveryMappedBody(veh);
		if (!body) {
			rejected = "body-unavailable";
			return false;
		}
		const float* up = body->motion.motionState.transform.rotation.cr[2];
		float turn = up[0] * rotation.cr[2][0] + up[1] * rotation.cr[2][1] + up[2] * rotation.cr[2][2];
		if (!StuckRecovery::SeatHelps(turn, fit.target.z - at.z, surface.centreRise)) {
			rejected = "seat-unhelpful";
			return false;
		}
		return true;
	}

	static bool PlanManualRecovery(TESObjectREFR* veh, RecoveryPolicy::Decision decision,
		RecoveryPolicy::Pose& target, unsigned& index, hkMatrix3x4* rightRotation = nullptr,
		bool* escaped = nullptr, bool* seated = nullptr)
	{
		if (escaped) *escaped = false;
		if (seated) *seated = false;
		auto& state = s_cur->recovery;
		unsigned budget = 32;
		if (decision.action == RecoveryPolicy::Action::Reset) {
			target = state.latest.pose;
			return true;
		}
		if (decision.action == RecoveryPolicy::Action::Right) {
			hkMatrix3x4 rotation;
			hkMatrix3x4& right = rightRotation ? *rightRotation : rotation;
			FlightShell::Vec3 separate;
			return ManualTarget(veh, state.latest.pose, target, budget, &right, &separate)
				|| WalkRightTarget(veh, state.latest.pose, separate, target, right);
		}
		if (decision.reason == RecoveryPolicy::Reason::Stuck) {
			hkMatrix3x4 rotation;
			bool inPlace = false;
			if (!FindStuckRecovery(veh, state, target, rightRotation ? *rightRotation : rotation, inPlace))
				return false;
			if (escaped) *escaped = true;
			if (seated) *seated = inPlace;
			index = UINT_MAX;
			return true;
		}
		//a car falling through the world goes back to the newest place it stood
		for (unsigned i = 0; i < state.count; ++i) {
			if (!RecoveryPolicy::UsableTrail(state, i)) break;
			if (ManualTarget(veh, state.trail[i].pose, target, budget)) {
				index = i;
				return true;
			}
		}
		return false;
	}

	UInt32 PlayerRecoveryVehicle()
	{
		if (!s_playerSession.driving || s_playerSession.transition.phase) return 0;
		auto ride = RideControls::RideFor(s_playerSession.cfg);
		return RideControls::DefaultLayout(ride, RideControls::Mode::Riding).present[(unsigned)RideControls::Action::Recover]
			? s_playerSession.vehRefID
			: 0;
	}

	bool RequestPlayerRecovery(UInt32 expectedVehicle)
	{
		if (!expectedVehicle || PlayerRecoveryVehicle() != expectedVehicle) return false;
		BankScope scope(&s_playerSession);
		return RequestManualRecovery();
	}

	bool RequestManualRecovery()
	{
		if (!s_driving || s_mountPhase || s_aiDriving) return false;
		if (s_slowmoOn) {
			CornerMessage("Finish the slow-motion action before recovering.");
			return false;
		}
		if (s_recoveryCooldown > 0) {
			if (!s_recoveryCooldownNotice) {
				CornerMessage("Recovery is cooling down.");
				s_recoveryCooldownNotice = true;
			}
			return false;
		}
		if (s_cfg.boat) {
			CornerMessage("Boat recovery is not available. Use reverse to back off the bank.");
			return false;
		}
		if (s_mountPhase || s_aiDriving) return false;
		TESObjectREFR* veh = ResolveVehicleRef();
		auto& state = s_cur->recovery;
		auto live = ReadManualRecovery(veh, 0, true);
		auto decision = RecoveryPolicy::Classify(state, live);
		if (decision.action == RecoveryPolicy::Action::None) {
			bool arm = decision.reason == RecoveryPolicy::Reason::Healthy
				|| decision.reason == RecoveryPolicy::Reason::Settling;
			if (arm) state.armed = RecoveryPolicy::kArmSeconds;
			CornerMessage(arm ? "Try driving out. Recovery follows if you stay stuck." : RecoveryNotice(decision.reason));
			Log("recovery: denied reason %u speed %.2f vz %.2f support %u up %.2f angular %.2f settled %.2f still %.2f effort %.2f forward/reverse %.2f/%.2f brake %u powered %u transient %u progress %.1f reset %u",
				(unsigned)decision.reason, live.speed, live.vertical, live.supported ? 1u : 0u,
				live.up, live.angular, state.settled, state.still, state.demand,
				state.forwardTime, state.reverseTime, live.braked ? 1u : 0u,
				live.powered ? 1u : 0u, live.transient ? 1u : 0u,
				RecoveryPolicy::Distance(live.pose, state.anchor), state.resetTried ? 1u : 0u);
			return false;
		}
		if (!PlanManualRecovery(veh, decision, state.target, state.targetIndex)) {
			CornerMessage("Could not find a safe recovery pose here.");
			Log("recovery: no validated manual target reason %u", (unsigned)decision.reason);
			return false;
		}
		state.pending = decision;
		state.requestPose = live.pose;
		s_cur->hopper.charge = 0;
		return BeginRecovery(RecoveryPolicy::Cause::Manual);
	}

	static bool CommitManualRecovery(TESObjectREFR* veh)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead() || VehicleHealth(veh->refID) <= 0) return false;
		auto& state = s_cur->recovery;
		auto live = ReadManualRecovery(veh, 0.1f, true);
		auto decision = RecoveryPolicy::Classify(state, live);
		bool emergency = decision.reason == RecoveryPolicy::Reason::Void
			|| decision.reason == RecoveryPolicy::Reason::Invalid;
		float driftLimit = decision.action == RecoveryPolicy::Action::Backtrack
			? 7.0f
			: RecoveryPolicy::kProgressDistance;
		if (decision.action != state.pending.action || decision.reason != state.pending.reason
			|| decision.action == RecoveryPolicy::Action::None
			|| (!emergency && RecoveryPolicy::Distance(live.pose, state.requestPose) > driftLimit)) {
			CornerMessage("Recovery cancelled: vehicle state changed.");
			Log("recovery: cancelled pending %u/%u live %u/%u speed %.2f vz %.2f drift %.1f effort %.2f",
				(unsigned)state.pending.action, (unsigned)state.pending.reason,
				(unsigned)decision.action, (unsigned)decision.reason, live.speed, live.vertical,
				RecoveryPolicy::Distance(live.pose, state.requestPose), state.demand);
			state.pending = {};
			return false;
		}
		RecoveryPolicy::Pose target;
		hkMatrix3x4 rightRotation;
		unsigned index = 0;
		bool escaped = false, seated = false;
		//the fade owns only values; body pointers and collision proof are acquired now
		if (!PlanManualRecovery(veh, decision, target, index, &rightRotation, &escaped, &seated)) {
			CornerMessage("Recovery cancelled: the destination is no longer safe.");
			state.pending = {};
			return false;
		}
		TESObjectREFR* proxy = RecoveryProxy();
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = proxy ? (hkpRigidBody*)HkResolveBody(proxy, &wrapper, &root) : nullptr;
		if (!body || !wrapper || !root) {
			Log("recovery: commit aborted before the move, body unavailable");
			return false;
		}
		UInt32 vehicleID = veh->refID, proxyID = proxy->refID;
		hkpRigidBody* expectedBody = body;
		VehicleSessionState* bank = s_cur;
		//an exterior move may cross a cell border, only leaving the worldspace is a different place
		auto refresh = [&](const char* stage) {
			const char* why = nullptr;
			if (s_cur != bank || !s_driving || s_mountPhase != 3 || s_vehRefID != vehicleID
				|| s_hkProxyID != proxyID || s_cur->recoveryCause != RecoveryPolicy::Cause::Manual)
				why = "session changed";
			else if (!(veh = ResolveVehicleRef()) || !(proxy = RecoveryProxy()) || !veh->parentCell)
				why = "vehicle unavailable";
			else {
				TESObjectCELL* cell = veh->parentCell;
				TESWorldSpace* world = cell->IsInterior() ? nullptr : cell->worldSpace;
				UInt32 worldID = world ? world->refID : 0;
				if (live.world ? worldID != live.world : cell->refID != live.cell)
					why = "left the place";
				else {
					body = (hkpRigidBody*)HkResolveBody(proxy, &wrapper, &root);
					if (!body || body != expectedBody || !wrapper || !root) why = "body changed";
				}
			}
			if (why)
				Log("recovery: commit aborted %s %s cell %08X/%08X", stage, why,
					veh && veh->parentCell ? veh->parentCell->refID : 0, live.cell);
			return !why;
		};
		hkVector4 position;
		hkQuaternion rotation;
		if (decision.action == RecoveryPolicy::Action::Reset) {
			((bhkRigidBody*)wrapper)->GetPosition(&position);
			((bhkRigidBody*)wrapper)->GetRotation(&rotation);
			float norm = rotation.x * rotation.x + rotation.y * rotation.y
				+ rotation.z * rotation.z + rotation.w * rotation.w;
			if (!std::isfinite(position.x) || !std::isfinite(position.y)
				|| !std::isfinite(position.z) || !std::isfinite(position.w)
				|| !std::isfinite(norm) || fabsf(norm - 1) > 0.02f) {
				CornerMessage("Vehicle physics pose is invalid; recovery cancelled.");
				return false;
			}
			//native reseat updates broadphase/island state without choosing a new pose
			((bhkRigidBody*)wrapper)->SetPositionAndRotation(&position, &rotation);
			if (!refresh("reset")) return false;
			if (veh->IsActor()) ResetWalkerChannels((Actor*)veh);
		} else {
			position = hkVector4(target.x / kGameUnitsPerHavok, target.y / kGameUnitsPerHavok,
				target.z / kGameUnitsPerHavok, 0);
			float yaw = target.yaw - 1.57079633f;
			rotation = hkQuaternion(0, 0, sinf(yaw * 0.5f), cosf(yaw * 0.5f));
			NiVector3 angles = {0, 0, yaw};
			if (decision.action == RecoveryPolicy::Action::Right || escaped) {
				rotation = rightRotation;
				NiMatrix33 matrix;
				for (unsigned r = 0; r < 3; ++r)
					for (unsigned c = 0; c < 3; ++c) matrix.cr[r][c] = rightRotation.cr[c][r];
				angles = SceneWorldAngles(matrix);
			}
			NiVector3 at = {target.x, target.y, target.z};
			if (veh->IsActor()) {
				TeleportActor((Actor*)veh, at);
				if (!refresh("teleport") || !veh->IsActor()) return false;
				SetAngleZ((Actor*)veh, 0, 0, target.yaw);
				if (!refresh("turn") || !veh->IsActor()) return false;
				ResetWalkerChannels((Actor*)veh);
				ResetFallTime((Actor*)veh, GetCharCtrl((Actor*)veh));
			} else {
				veh->position = at;
				veh->rotation = angles;
			}
			proxy->position = at;
			proxy->rotation = angles;
			((bhkRigidBody*)wrapper)->SetPositionAndRotation(&position, &rotation);
			if (!refresh("body")) return false;
			UpdateSceneObject((UInt8*)root);
			if (!refresh("scene")) return false;
			s_fAlpha = s_heading = target.yaw;
			ResetDriveCommonState(veh);
		}
		hkVector4 zero(0, 0, 0, 0);
		body->motion.SetLinearVelocity(&zero);
		body->motion.SetAngularVelocity(&zero);
		ResetDriveVelocity();
		SeedDriveTracking(veh->position);
		s_cur->recoveryNearGround = s_cur->recoveryNoFloor = false;
		s_cur->contacts.recoveryGroundFrame = 0;
		s_cur->recoveryProbeTimer = 0;
		s_recoveryCooldown = (std::max)(0.0f, s_cfg.recoveryCooldown);
		s_recoveryCooldownNotice = false;
		RecoveryPolicy::Committed(state, decision.action, live.pose, target);
		ResetRecoveryCamera();
		CornerMessage(decision.action == RecoveryPolicy::Action::Reset
				? "Vehicle physics reset in place. Try driving again."
				: "Vehicle recovered.");
		Log("recovery: committed action %u reason %u trail %u seat %u target %.1f/%.1f/%.1f",
			(unsigned)decision.action, (unsigned)decision.reason, index, seated ? 1u : 0u, target.x, target.y,
			target.z);
		return true;
	}

	//the drive state a relocated vehicle starts from, nothing of where it was carries over
	static void SettleRelocatedVehicle(TESObjectREFR* veh, const NiVector3& at, float yaw)
	{
		Actor* actor = veh->IsActor() ? (Actor*)veh : nullptr;
		s_fAlpha = s_heading = yaw;
		//the body must follow a reset or the per-frame warp drags the vehicle straight
		//back to the crash site
		if (s_hkProxyID && actor) ReplaceDriveProxy(actor);
		ResetDriveCommonState(veh);
		ResetDriveVelocity();
		SeedDriveTracking(at);
		ResetRecoveryCamera();
		s_cur->drivetrain.tireLoadFront = s_cur->drivetrain.tireLoadLeft = 0.5f;
		s_cur->drivetrain.tireUseFront = s_cur->drivetrain.tireUseRear = 0;
		s_lastTireFx = s_lastTireFy = 0;
		s_cur->drivetrain.driveWheelMS = 0;
		s_cur->drivetrain.clutch = 1.0f;
		s_tripCooldown = 2.0f;
		s_dbgTripScore = 0;
		s_fBodyZ = 0;
		s_iStuck = false;
		s_fVertTimer = 0;
		s_dbgAirTethers = s_dbgRoadPost = s_dbgLandCapture = 0;
		s_dbgRoadPlane = s_dbgRoadGap = 0;
		s_dbgRoadGapFrames = 0;
		s_railDistance = 0;
		for (int w = 0; w < 4; w++) s_railBlend[w] = 0;
		s_railWasActive = false;
		s_dbgRailAmp = 0;
		s_dbgRailFrames = 0;
		//the datum belongs to where the vehicle was, not where it just landed
		s_planePitchPrev = s_planeRollPrev = 0;
		s_tpPrev = s_trPrev = 0;
	}

	bool RelocateDrivenVehicle(TESObjectREFR* veh, const NiVector3& at, float yaw, float pitch, float roll)
	{
		if (!veh || !OneBody::IsHull(veh->refID) || !OneBody::Relocate(veh, at, yaw, pitch, roll)) return false;
		s_cur->recovery = RecoveryPolicy::State();
		SettleRelocatedVehicle(veh, at, yaw);
		return true;
	}

	bool RecoverVehicle(float leastShift)
	{
		TESObjectREFR* veh = ResolveVehicleRef();
		if (!veh) return false;
		if (!s_aiDriving && s_cur->recoveryCause == RecoveryPolicy::Cause::Manual) {
			CommitManualRecovery(veh);
			return true;
		}
		Actor* actor = veh->IsActor() ? (Actor*)veh : nullptr;
		RecoveryTarget target;
		if (!FindRecoveryTarget(veh, target, leastShift)) {
			s_rolloverRecoveryArmed = false;
			s_rolloverRecovering = false;
			if (!s_aiDriving) CornerMessage("No clear recovery area found.");
			Log("sim: no clear traversable recovery area within 500 units");
			return false;
		}
		s_cur->recovery = RecoveryPolicy::State();
		NiVector3 rp = target.position;
		if (actor) {
			TeleportActor(actor, rp);
			SetAngleZ(actor, 0, 0, target.yaw);
			ResetWalkerChannels(actor);
			ResetFallTime(actor, GetCharCtrl(actor));
		} else if (!OneBody::Relocate(veh, rp, target.yaw)) {
			if (!s_aiDriving) CornerMessage("Vehicle recovery failed.");
			Log("sim: onebody recovery relocation failed for %08X", veh->refID);
			return false;
		}
		SettleRelocatedVehicle(veh, rp, target.yaw);
		if (!s_aiDriving) CornerMessage("Vehicle recovered.");
		Log("sim: recovered %.1f units to flat ground pitch %.2f roll %.2f rough %.1f",
			target.distance, target.pitch, target.roll, target.roughness);
		if (target.raisedFloor)
			Log("sim: recovery raised surface xy %.1f/%.1f centre %.1f->%.1f delta %.1f/%.1f normal %.3f surfaces %u owner %08X/%08X layer %u material %d",
				target.position.x, target.position.y, target.raisedExpectedCentre,
				target.raisedCollisionCentre, target.raisedMinimum,
				target.raisedMaximum, target.raisedMinimumNormal,
				(UInt32)target.raisedSurfaces, target.raisedOwnerRefID,
				target.raisedOwnerBaseID, target.raisedLayer, target.raisedMaterial);
		return true;
	}

	constexpr float kTravelFloorReach = 2000.0f;

	void ResetAfterPlayerTravel(TESObjectREFR* veh, PlayerCharacter* pc)
	{
		s_cur->recovery = RecoveryPolicy::State();
		float heading = s_heading;
		bool hull = OneBody::IsHull(veh->refID);
		if (hull) HkDespawnProxy();
		//the arrival can leave the player lifted above a ground that has not finished loading,
		//so the vehicle lands on the floor found under the player rather than at his height
		float rise = 20.0f;
		float floor = 0;
		if (RecoveryFloorAt(pc, pc->position.x, pc->position.y, pc->position.z, &floor)
			&& std::isfinite(floor) && fabsf(floor - pc->position.z) < kTravelFloorReach) {
			rise = floor + 20.0f - pc->position.z;
			Log("sim: travel follow floor %.1f under player z %.1f", floor, pc->position.z);
		} else Log("sim: travel follow found no floor under player z %.1f", pc->position.z);
		MoveToRef(veh, pc, 0, 0, rise);
		Actor* actor = veh->IsActor() ? (Actor*)veh : nullptr;
		if (actor) {
			SetAngleZ(actor, 0, 0, heading);
			ResetWalkerChannels(actor);
			ResetFallTime(actor, GetCharCtrl(actor));
		} else {
			veh->rotation.x = veh->rotation.y = 0;
			veh->rotation.z = heading - 1.57079633f;
			OneBody::Relocate(veh, veh->position, heading);
			HkSpawnProxy(veh, false);
		}
		ResetDriveCommonState(veh);
		ResetDriveVelocity();
		SeedDriveTracking(veh->position);
		//the hull lands on the floor, as far under the rider as the engine left him above it, his seat is wherever it stands
		s_cur->riderSeat = DrivingSeat::State();
		s_fAlpha = s_heading = heading;
		s_cur->planarMotion.prevSpeedCmd = 0;
		DrivingCameraMotion::SetTrajectory(heading, false);
		DrivingCameraMotion::ResetDirector();
		ReleaseSlowmo();
		for (int w = 0; w < 4; w++) {
			float rest = w < 2 ? s_cfg.restLenF : s_cfg.restLenR;
			float rad = w < 2 ? s_cfg.wheelRadF : s_cfg.wheelRadR;
			s_cur->springs.fWheelXl[w] = -rest + 58.0f - rad;
		}
		s_prevVehZ = veh->position.z;
		s_fBodyZ = veh->position.z;
		DrivingCameraMotion::ResetInitialization();
		if (actor) SetVehicleLifeState(actor, Actor::kLifeState_Restrained);
		Log("sim: vehicle followed player travel to cell %08X", pc->parentCell ? pc->parentCell->refID : 0);
	}
}

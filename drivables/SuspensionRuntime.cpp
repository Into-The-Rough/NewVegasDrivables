#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "SuspensionRuntime.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "PuncturedTyre.h"
#include "Tyres.h"
#include "Log.h"
#include "dynamics/HavokBody.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/TyreDeformation.h"
#include <cmath>

namespace Drivables { UInt32 DrivablesFrame(); }

namespace Drivables::SuspensionRuntime
{
	static const char* const kSuspensionShadowWheel[4] = {
		"FL", "FR", "RL", "RR" };

	struct SuspensionShadowState
	{
		UInt32 refID = 0, baseID = 0, mount = 0, solveFrame = 0;
		float stableTime = 0, renderLogTimer = 0;
		bool mountCaptured = false;
		SuspensionContactShadow::Previous previous[4];
		WheelFrame wheel[4];
		float lastRequired[4] = {};
		bool lastValid[4] = {};
		UInt32 perfFrames = 0, perfRays = 0, perfCandidates = 0, perfSolved = 0;
		UInt32 perfBudget = 0, perfBusy = 0, perfInvalid = 0;
		double perfMicros = 0, perfMaxMicros = 0;
		float authorityRender[4] = {};
		bool authorityRenderValid[4] = {};
		float authorityLogTimer = 0, envelopeLogTimer = 0;
		float bumpLogTimer = 0, bumpQuietTime = 0, bumpViolationCooldown = 0;
		float coupledWithheldCooldown = 0;
		float wrenchLogTimer = 0, wrenchViolationCooldown = 0;
		float bumpPeakDepth = 0, bumpPeakVz = 0;
		float envelopeViolationCooldown = 0;
		UInt32 authorityFrames = 0, authorityFallbacks = 0, envelopeViolations = 0;
		UInt32 bumpEpisode = 0, bumpPeakFrame = 0;
		HavokBody::SuspensionBumpFrame bumpPeak;
		bool bumpEpisodeActive = false;
	};

	struct SuspensionShadowMountArchive
	{
		bool valid = false;
		UInt32 refID = 0, baseID = 0, mount = 0;
		NiVector3 shell = {};
		float required[4] = {};
		SuspensionContactShadow::Identity identity[4];
	};

	static SuspensionShadowState s_suspensionShadow;
	static SuspensionShadowMountArchive s_suspensionShadowMount[8];
	static UInt32 s_suspensionShadowMountNext = 0;
	static UInt32 s_suspensionShadowSerial = 0;
	static double s_suspensionShadowQpcMicros = 0;
	constexpr UInt32 kSuspensionPerfWindowFrames = 375;

	static const char* SuspensionShadowSurfaceName(
		SuspensionContactShadow::SurfaceClass surface)
	{
		using namespace SuspensionContactShadow;
		if (surface == kLandscapeSupport) return "land";
		if (surface == kStaticSupport) return "static";
		if (surface == kDynamicObstacle) return "dynamic";
		if (surface == kSteepObstacle) return "steep";
		if (surface == kRejectedSelf) return "self";
		if (surface == kRejectedOccupant) return "occupant";
		if (surface == kInvalid) return "invalid";
		return "none";
	}

	void Reset(TESObjectREFR* veh)
	{
		s_suspensionShadow = SuspensionShadowState();
		s_suspensionShadow.refID = veh ? veh->refID : 0;
		s_suspensionShadow.baseID = veh && veh->baseForm ? veh->baseForm->refID : 0;
		s_suspensionShadow.mount = ++s_suspensionShadowSerial;
	}

	static SuspensionShadowMountArchive* SuspensionShadowArchive(UInt32 refID)
	{
		for (SuspensionShadowMountArchive& archive : s_suspensionShadowMount)
			if (archive.valid && archive.refID == refID) return &archive;
		SuspensionShadowMountArchive& archive =
			s_suspensionShadowMount[s_suspensionShadowMountNext++ & 7];
		archive = SuspensionShadowMountArchive();
		return &archive;
	}

	static void SuspensionShadowAccumulateTrace(const GroundContactTrace& trace)
	{
		SuspensionShadowState& state = s_suspensionShadow;
		state.perfRays++;
		state.perfCandidates += trace.candidates;
		state.perfBudget += trace.budget;
		state.perfBusy += trace.busy;
		state.perfInvalid += trace.invalid;
	}

	static bool SuspensionShadowSample(TESObjectREFR* veh, PlayerCharacter* pc,
		const SceneQueries::Context& query,
		UInt32 filterInfo, const SuspensionContactShadow::Vec3& pointAtZero,
		const SuspensionContactShadow::Vec3& droopPerUnit, float predictedLength,
		float axleZ, SuspensionContactShadow::Sample sample,
		SuspensionContactShadow::Candidate& candidate)
	{
		using namespace SuspensionContactShadow;
		candidate = Candidate();
		candidate.sample = sample;
		candidate.rayPoint = Add(pointAtZero, Scale(droopPerUnit, predictedLength));
		GroundProbePolicy policy;
		policy.suspensionShadow = true;
		policy.axleZ = axleZ;
		float groundZ = 0;
		int material = -1;
		GroundContactTrace trace;
		//shadow queries own their counters; legacy hkGA keeps its old contract
		GroundQueryStats sharedStats = SceneQueries::Stats();
		UInt32 sharedRejects = SceneQueries::RejectCount();
		bool hit = SceneQueries::ProbeGroundSelected(query,
			{ { candidate.rayPoint.x, candidate.rayPoint.y, candidate.rayPoint.z }, filterInfo, veh, pc, &policy },
			{ &groundZ, &material, nullptr, nullptr, nullptr, nullptr, &trace });
		SceneQueries::RestoreTelemetry(sharedStats, sharedRejects);
		SuspensionShadowAccumulateTrace(trace);
		if (!hit || (trace.surfaceClass != kLandscapeSupport
			&& trace.surfaceClass != kStaticSupport))
			return false;
		candidate.hitPoint = { candidate.rayPoint.x, candidate.rayPoint.y, groundZ };
		Vec3 normal = { trace.normal.x, trace.normal.y, trace.normal.z };
		if (!SolveRequiredLength(pointAtZero, droopPerUnit, candidate.hitPoint,
			normal, candidate.requiredLength, candidate.contactPoint,
			candidate.normal, candidate.normalTravelPerUnit))
			return false;
		candidate.identity.ownerRefID = trace.ownerRefID;
		candidate.identity.ownerBaseID = trace.ownerBaseID;
		candidate.identity.layer = trace.layer;
		candidate.identity.material = material;
		candidate.identity.surface =
			(SuspensionContactShadow::SurfaceClass)trace.surfaceClass;
		candidate.collisionType = trace.collisionType;
		candidate.motionType = trace.motionType;
		candidate.valid = true;
		return true;
	}

	static void SuspensionShadowLogMount(TESObjectREFR* veh, NiAVObject* root)
	{
		using namespace SuspensionContactShadow;
		SuspensionShadowState& state = s_suspensionShadow;
		SuspensionShadowMountArchive* archive = SuspensionShadowArchive(veh->refID);
		const NiVector3& shell = root->m_transformWorld.translate;
		if (archive->valid) {
			float dx = shell.x - archive->shell.x;
			float dy = shell.y - archive->shell.y;
			float dz = shell.z - archive->shell.z;
			float distance = sqrtf(dx * dx + dy * dy);
			float delta[4], maximum = 0;
			UInt32 sameClass = 0, sameIdentity = 0;
			for (int w = 0; w < 4; w++) {
				delta[w] = state.wheel[w].contact.requiredLength - archive->required[w];
				if (fabsf(delta[w]) > maximum) maximum = fabsf(delta[w]);
				if (state.wheel[w].contact.identity.surface == archive->identity[w].surface)
					sameClass |= 1u << w;
				if (SameIdentity(state.wheel[w].contact.identity, archive->identity[w]))
					sameIdentity |= 1u << w;
			}
			bool comparable = distance < 25.0f && fabsf(dz) < 10.0f;
			Log("susp-shadow-repeat: ref %08X base %08X mount %u prev %u comparable %u poseD %.2f/%.2f dL %.2f/%.2f/%.2f/%.2f max %.2f class %X identity %X",
				veh->refID, state.baseID, state.mount, archive->mount,
				comparable ? 1 : 0, distance, dz,
				delta[0], delta[1], delta[2], delta[3], maximum,
				sameClass, sameIdentity);
		}
		else {
			Log("susp-shadow-mount: ref %08X base %08X mount %u baseline L %.2f/%.2f/%.2f/%.2f class %s/%s/%s/%s",
				veh->refID, state.baseID, state.mount,
				state.wheel[0].contact.requiredLength,
				state.wheel[1].contact.requiredLength,
				state.wheel[2].contact.requiredLength,
				state.wheel[3].contact.requiredLength,
				SuspensionShadowSurfaceName(state.wheel[0].contact.identity.surface),
				SuspensionShadowSurfaceName(state.wheel[1].contact.identity.surface),
				SuspensionShadowSurfaceName(state.wheel[2].contact.identity.surface),
				SuspensionShadowSurfaceName(state.wheel[3].contact.identity.surface));
		}
		archive->valid = true;
		archive->refID = veh->refID;
		archive->baseID = state.baseID;
		archive->mount = state.mount;
		archive->shell = shell;
		for (int w = 0; w < 4; w++) {
			archive->required[w] = state.wheel[w].contact.requiredLength;
			archive->identity[w] = state.wheel[w].contact.identity;
		}
		state.mountCaptured = true;
	}

	void Update(TESObjectREFR* veh, PlayerCharacter* pc, const Config& c,
		const SceneQueries::Context& query, UInt32 filterInfo, float dt, const SampleInput& input)
	{
		using namespace SuspensionContactShadow;
		if (!input.eligible) {
			if (veh && s_suspensionShadow.refID == veh->refID) {
				s_suspensionShadow.solveFrame = 0;
				for (int w = 0; w < 4; w++) {
					s_suspensionShadow.previous[w] = Previous();
					s_suspensionShadow.lastValid[w] = false;
				}
				s_suspensionShadow.stableTime = 0;
			}
			return;
		}
		if (s_suspensionShadow.refID != veh->refID)
			Reset(veh);
		SuspensionShadowState& state = s_suspensionShadow;
		state.solveFrame = 0;
		const float* matrix = &input.root->m_transformWorld.rotate.cr[0][0];
		float scale = input.root->m_transformWorld.scale;
		if (!Finite(scale) || scale <= 0.01f) return;
		for (int i = 0; i < 9; i++) if (!Finite(matrix[i])) return;
		Vec3 shell = { input.root->m_transformWorld.translate.x,
			input.root->m_transformWorld.translate.y,
			input.root->m_transformWorld.translate.z };
		if (!Finite(shell)) return;
		LARGE_INTEGER qpcStart, qpcEnd;
		QueryPerformanceCounter(&qpcStart);
		if (s_suspensionShadowQpcMicros == 0) {
			LARGE_INTEGER frequency;
			if (QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0)
				s_suspensionShadowQpcMicros = 1000000.0 / (double)frequency.QuadPart;
		}
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		float halfTrack = EffectiveDynamicsHalfTrack(c);
		Vec3 droop = DroopPerUnit(matrix, scale);
		bool allValid = true;
		float largestStep = 0;
		for (int w = 0; w < 4; w++) {
			WheelFrame& wheel = state.wheel[w];
			wheel = WheelFrame();
			float radius = w < 2 ? c.wheelRadF : c.wheelRadR;
			float halfWidth = w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR;
			float rest = w < 2 ? c.restLenF : c.restLenR;
			float maximumCompression = SuspensionCompressionLimit(c, w);
			float maximumDroop = SuspensionDroopLimit(c, w);
			float forward = w < 2 ? front : -rear;
			float axleHalfTrack = AxleHalfTrack(w, halfTrack,
				c.suspensionHalfTrackF, c.suspensionHalfTrackR);
			float left = (w & 1) ? -axleHalfTrack : axleHalfTrack;
			Vec3 hardpoint = { forward, left, rest + radius };
			Vec3 hardpointWorld = TransformPoint(shell, matrix, scale, hardpoint);
			float predicted = Finite(input.springLength[w]) ? input.springLength[w] : rest;
			Vec3 predictedCentre = Add(hardpointWorld, Scale(droop, predicted));
			Vec3 localSample[kSampleCount];
			float longitudinal = TyrePatch::HalfLength(radius, c.hkPatchFraction);
			float steer = w < 2 && Finite(input.frontSteer[w])
				? input.frontSteer[w] : 0;
			Candidate candidates[kSampleCount];
			if (!BuildLocalSamples(radius, halfWidth, longitudinal, steer, localSample)) {
				allValid = false;
				state.previous[w] = Previous();
				state.lastValid[w] = false;
				continue;
			}
			for (int sample = 0; sample < kSampleCount; sample++) {
				Vec3 localPoint = Add(hardpoint, localSample[sample]);
				Vec3 pointAtZero = TransformPoint(shell, matrix, scale, localPoint);
				SuspensionShadowSample(veh, pc, query, filterInfo, pointAtZero,
					droop, predicted, predictedCentre.z, (Sample)sample,
					candidates[sample]);
			}
			Selection selected = Select(candidates, kSampleCount, state.previous[w]);
			if (selected.index < 0) {
				allValid = false;
				state.previous[w] = Previous();
				state.lastValid[w] = false;
				continue;
			}
			wheel.valid = true;
			wheel.contact = candidates[selected.index];
			wheel.travel = SolvePhysicalTravel(wheel.contact.requiredLength, rest,
				maximumCompression, maximumDroop);
			wheel.solvedCentre = Add(hardpointWorld,
				Scale(droop, wheel.travel.clampedLength));
			state.previous[w].valid = true;
			state.previous[w].sample = wheel.contact.sample;
			state.previous[w].identity = wheel.contact.identity;
			if (state.lastValid[w]) {
				float step = fabsf(wheel.contact.requiredLength - state.lastRequired[w]);
				if (step > largestStep) largestStep = step;
			}
			else allValid = false;
			state.lastRequired[w] = wheel.contact.requiredLength;
			state.lastValid[w] = true;
			state.perfSolved++;
		}
		state.solveFrame = DrivablesFrame();
		QueryPerformanceCounter(&qpcEnd);
		double micros = s_suspensionShadowQpcMicros > 0
			? (double)(qpcEnd.QuadPart - qpcStart.QuadPart) * s_suspensionShadowQpcMicros : 0;
		state.perfFrames++;
		state.perfMicros += micros;
		if (micros > state.perfMaxMicros) state.perfMaxMicros = micros;
		if (state.perfFrames >= kSuspensionPerfWindowFrames) {
			Log("susp-shadow-perf: ref %08X mount %u frames %u attempts %u candidates %u solved %u us %.1f/%.1f budget %u busy %u invalid %u",
				veh->refID, state.mount, state.perfFrames, state.perfRays,
				state.perfCandidates, state.perfSolved,
				state.perfFrames ? state.perfMicros / state.perfFrames : 0,
				state.perfMaxMicros, state.perfBudget, state.perfBusy, state.perfInvalid);
			state.perfFrames = state.perfRays = state.perfCandidates = state.perfSolved = 0;
			state.perfBudget = state.perfBusy = state.perfInvalid = 0;
			state.perfMicros = state.perfMaxMicros = 0;
		}
		bool still = input.still;
		for (int w = 0; w < 4; w++)
			still = still && state.wheel[w].valid && input.support[w] > 0.99f;
		if (still && allValid && largestStep <= 0.25f) state.stableTime += dt;
		else state.stableTime = 0;
		if (!state.mountCaptured && state.stableTime >= 0.75f)
			SuspensionShadowLogMount(veh, input.root);
	}

	bool Ready(TESObjectREFR* veh, const Config& c)
	{
		if (!veh || !UsesSuspensionContactAuthority(c)
			|| s_suspensionShadow.refID != veh->refID
			|| s_suspensionShadow.baseID != (veh->baseForm ? veh->baseForm->refID : 0)
			|| s_suspensionShadow.solveFrame != DrivablesFrame())
			return false;
		for (int w = 0; w < 4; w++)
			if (!s_suspensionShadow.wheel[w].valid
				|| !s_suspensionShadow.wheel[w].travel.valid)
				return false;
		return true;
	}

	static void LogSuspensionBump(TESObjectREFR* veh,
		const SuspensionShadowState& state, const Config& c, const char* sample)
	{
		const HavokBody::SuspensionBumpFrame& frame = state.bumpPeak;
		float work = frame.work[0] + frame.work[1]
			+ frame.work[2] + frame.work[3];
		Log("susp-bumpstop: ref %08X base %08X mount %u episode %u frame %u peakFrame %u sample %s coupled %u valid %u feasible %u hard %u withheld %u plane %.3f/%.3f/%.3f target %.3f/%.3f/%.3f/%.3f gain %.3f/%.3f/%.3f/%.3f rise %.3f/%.3f/%u raw %.3f/%.3f/%.3f/%.3f soft %.2f/%.2f hard %.2f/%.2f depth %.3f/%.3f/%.3f/%.3f rate %.3f/%.3f/%.3f/%.3f springN %.0f/%.0f/%.0f/%.0f dampN %.0f/%.0f/%.0f/%.0f bumpN %.0f/%.0f/%.0f/%.0f appliedBumpN %.0f/%.0f/%.0f/%.0f cornerN %.0f/%.0f/%.0f/%.0f workJ %.1f/%.1f/%.1f/%.1f sum %.1f totalN %.0f limitN %.0f scale %.3f/%.3f limited %u/%u/%u heave %u dW %.4f/%.4f speed %.3f/%.3f vz %.3f",
			veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
			state.mount, state.bumpEpisode, DrivablesFrame(), state.bumpPeakFrame,
			sample,
			frame.coupled ? 1 : 0, frame.coupledValid ? 1 : 0,
			frame.coupledFeasible ? 1 : 0,
			frame.coupledHardTarget ? 1 : 0, frame.coupledWithheld ? 1 : 0,
			frame.coupledHeave, frame.coupledPitch, frame.coupledRoll,
			frame.coupledCorner[0], frame.coupledCorner[1],
			frame.coupledCorner[2], frame.coupledCorner[3],
			frame.bodyTravelGain[0], frame.bodyTravelGain[1],
			frame.bodyTravelGain[2], frame.bodyTravelGain[3],
			frame.coupledRiseScale, frame.coupledRiseTarget,
			frame.riseLimited ? 1 : 0,
			frame.rawDepth[0], frame.rawDepth[1],
			frame.rawDepth[2], frame.rawDepth[3],
			c.wheelBumpStartF, c.wheelBumpStartR,
			c.wheelTravelUpF, c.wheelTravelUpR,
			frame.depth[0], frame.depth[1], frame.depth[2], frame.depth[3],
			frame.rate[0], frame.rate[1], frame.rate[2], frame.rate[3],
			frame.springForce[0], frame.springForce[1],
			frame.springForce[2], frame.springForce[3],
			frame.dampingForce[0], frame.dampingForce[1],
			frame.dampingForce[2], frame.dampingForce[3],
			frame.requestedBumpForce[0], frame.requestedBumpForce[1],
			frame.requestedBumpForce[2], frame.requestedBumpForce[3],
			frame.appliedBumpForce[0], frame.appliedBumpForce[1],
			frame.appliedBumpForce[2], frame.appliedBumpForce[3],
			frame.appliedForce[0], frame.appliedForce[1],
			frame.appliedForce[2], frame.appliedForce[3],
			frame.work[0], frame.work[1], frame.work[2], frame.work[3], work,
			frame.totalForce, frame.forceLimit, frame.bodyScale, frame.angularScale,
			frame.cornerLimited ? 1 : 0, frame.bodyLimited ? 1 : 0,
			frame.angularLimited ? 1 : 0,
			frame.heavePreserved ? 1 : 0,
			frame.requestedAngularDelta, frame.appliedAngularDelta,
			frame.currentAngularSpeed, frame.predictedAngularSpeed,
			state.bumpPeakVz);
	}

	static void TraceSuspensionWrench(TESObjectREFR* veh,
		SuspensionShadowState& state, const HavokBody::SuspensionBumpFrame& frame,
		float dt)
	{
		state.wrenchLogTimer -= dt;
		state.wrenchViolationCooldown -= dt;
		if (!frame.wrenchEnabled) return;
		float maximumDelta = frame.angularAccelerationLimit * dt;
		float maximumSpeed = frame.currentAngularSpeed > frame.angularSpeedLimit
			? frame.currentAngularSpeed : frame.angularSpeedLimit;
		bool violation = !frame.wrenchValid
			|| !HavokBody::Finite(frame.totalForce)
			|| !HavokBody::Finite(frame.forceLimit)
			|| !HavokBody::Finite(frame.bodyScale)
			|| !HavokBody::Finite(frame.angularScale)
			|| !HavokBody::Finite(frame.appliedAngularDelta)
			|| !HavokBody::Finite(frame.predictedAngularSpeed)
			|| frame.forceLimit <= 0 || frame.totalForce > frame.forceLimit + 1.0f
			|| frame.bodyScale < 0 || frame.bodyScale > 1.0001f
			|| frame.angularScale < 0 || frame.angularScale > 1.0001f
			|| frame.appliedAngularDelta > maximumDelta + 0.0001f
			|| frame.predictedAngularSpeed > maximumSpeed + 0.0001f;
		if (violation && state.wrenchViolationCooldown <= 0) {
			state.wrenchViolationCooldown = 0.25f;
			Log("susp-wrench-violation: ref %08X base %08X mount %u frame %u valid %u force %.1f/%.1f scale %.4f/%.4f dW %.5f/%.5f speed %.4f/%.4f/%.4f",
				veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
				state.mount, DrivablesFrame(), frame.wrenchValid ? 1 : 0,
				frame.totalForce, frame.forceLimit, frame.bodyScale, frame.angularScale,
				frame.appliedAngularDelta, maximumDelta, frame.currentAngularSpeed,
				frame.predictedAngularSpeed, frame.angularSpeedLimit);
		}
		if (state.wrenchLogTimer > 0 || !frame.wrenchValid) return;
		state.wrenchLogTimer = frame.angularLimited ? 0.50f : 2.0f;
		constexpr float radiansToDegrees = 57.2957795f;
		Log("susp-wrench: ref %08X base %08X mount %u frame %u torque req %.0f/%.0f applied %.0f/%.0f scale %.3f/%.3f dW %.2f/%.2f cap %.2f deg speed %.1f/%.1f cap %.1f deg limited %u/%u/%u heave %u force %.0f/%.0f corners %.0f/%.0f/%.0f/%.0f",
			veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
			state.mount, DrivablesFrame(), frame.requestedTorqueX,
			frame.requestedTorqueY, frame.appliedTorqueX, frame.appliedTorqueY,
			frame.bodyScale, frame.angularScale,
			frame.requestedAngularDelta * radiansToDegrees,
			frame.appliedAngularDelta * radiansToDegrees,
			maximumDelta * radiansToDegrees,
			frame.currentAngularSpeed * radiansToDegrees,
			frame.predictedAngularSpeed * radiansToDegrees,
			frame.angularSpeedLimit * radiansToDegrees,
			frame.cornerLimited ? 1 : 0, frame.bodyLimited ? 1 : 0,
			frame.angularLimited ? 1 : 0, frame.heavePreserved ? 1 : 0,
			frame.totalForce, frame.forceLimit,
			frame.appliedForce[0], frame.appliedForce[1],
			frame.appliedForce[2], frame.appliedForce[3]);
	}

	static void ResetSuspensionBumpPeak(SuspensionShadowState& state)
	{
		state.bumpPeak = HavokBody::SuspensionBumpFrame();
		state.bumpPeakDepth = 0;
		state.bumpPeakVz = 0;
		state.bumpPeakFrame = 0;
	}

	static void CaptureSuspensionBumpPeak(SuspensionShadowState& state,
		const HavokBody::SuspensionBumpFrame& frame, float verticalSpeed)
	{
		float depth = frame.depth[0];
		if (frame.coupled) depth = frame.rawDepth[0];
		for (int w = 1; w < 4; w++) {
			float candidate = frame.coupled ? frame.rawDepth[w] : frame.depth[w];
			if (candidate > depth) depth = candidate;
		}
		if (state.bumpPeakFrame && depth < state.bumpPeakDepth) return;
		state.bumpPeak = frame;
		state.bumpPeakDepth = depth;
		state.bumpPeakVz = verticalSpeed;
		state.bumpPeakFrame = DrivablesFrame();
	}

	void TraceBump(TESObjectREFR* veh, const Config& c,
		const HavokBody::SuspensionBumpFrame& frame, const float* support, float verticalSpeed, float dt)
	{
		if (!veh || s_suspensionShadow.refID != veh->refID)
			return;
		SuspensionShadowState& state = s_suspensionShadow;
		TraceSuspensionWrench(veh, state, frame, dt);
		state.bumpViolationCooldown -= dt;
		state.coupledWithheldCooldown -= dt;
		bool active = false;
		bool forceViolation = false;
		float requestedBump = 0, appliedBump = 0;
		for (int w = 0; w < 4; w++) {
			if ((frame.coupled ? frame.rawDepth[w] : frame.depth[w]) > 0) active = true;
			requestedBump += frame.requestedBumpForce[w];
			appliedBump += frame.appliedBumpForce[w];
			if (frame.appliedBumpForce[w] < -0.01f
				|| (!frame.coupled && frame.appliedBumpForce[w]
					> frame.requestedBumpForce[w] + 0.5f))
				forceViolation = true;
		}
		if (frame.coupled && appliedBump > requestedBump + 1.0f)
			forceViolation = true;
		if (frame.coupled && active && (!frame.coupledValid
			|| !HavokBody::Finite(frame.coupledRiseScale)
			|| frame.coupledRiseScale < 0 || frame.coupledRiseScale > 1.0001f))
			forceViolation = true;
		if (frame.coupled && active && frame.coupledWithheld
			&& state.coupledWithheldCooldown <= 0) {
			state.coupledWithheldCooldown = 0.25f;
			Log("susp-coupled-withheld: ref %08X base %08X mount %u frame %u valid %u feasible %u hard %u support %.2f/%.2f/%.2f/%.2f raw %.2f/%.2f/%.2f/%.2f gain %.3f/%.3f/%.3f/%.3f plane %.2f/%.2f/%.2f",
				veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
				state.mount, DrivablesFrame(), frame.coupledValid ? 1 : 0,
				frame.coupledFeasible ? 1 : 0,
				frame.coupledHardTarget ? 1 : 0,
				support[0], support[1],
				support[2], support[3],
				frame.rawDepth[0], frame.rawDepth[1],
				frame.rawDepth[2], frame.rawDepth[3],
				frame.bodyTravelGain[0], frame.bodyTravelGain[1],
				frame.bodyTravelGain[2], frame.bodyTravelGain[3],
				frame.coupledHeave, frame.coupledPitch, frame.coupledRoll);
		}
		forceViolation = forceViolation || (active
			&& (!HavokBody::Finite(frame.totalForce)
				|| !HavokBody::Finite(frame.forceLimit)
				|| !HavokBody::Finite(frame.bodyScale)
				|| frame.forceLimit <= 0
				|| frame.totalForce > frame.forceLimit + 1.0f
				|| frame.bodyScale < 0 || frame.bodyScale > 1.0001f));
		if (forceViolation && state.bumpViolationCooldown <= 0) {
			state.bumpViolationCooldown = 0.25f;
			Log("susp-bumpstop-violation: ref %08X base %08X mount %u frame %u totalN %.1f limitN %.1f scale %.4f bump %.1f/%.1f/%.1f/%.1f applied %.1f/%.1f/%.1f/%.1f",
				veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
				state.mount, DrivablesFrame(), frame.totalForce, frame.forceLimit,
				frame.bodyScale,
				frame.requestedBumpForce[0], frame.requestedBumpForce[1],
				frame.requestedBumpForce[2], frame.requestedBumpForce[3],
				frame.appliedBumpForce[0], frame.appliedBumpForce[1],
				frame.appliedBumpForce[2], frame.appliedBumpForce[3]);
		}
		if (!frame.enabled || !active) {
			if (state.bumpEpisodeActive) {
				state.bumpQuietTime += dt;
				if (state.bumpQuietTime >= 0.20f) {
					if (state.bumpPeakFrame)
						LogSuspensionBump(veh, state, c, "end");
					state.bumpEpisodeActive = false;
					state.bumpLogTimer = 0;
					ResetSuspensionBumpPeak(state);
				}
			}
			return;
		}
		state.bumpQuietTime = 0;
		if (!state.bumpEpisodeActive) {
			state.bumpEpisodeActive = true;
			state.bumpEpisode++;
			state.bumpLogTimer = 1.0f;
			ResetSuspensionBumpPeak(state);
		}
		CaptureSuspensionBumpPeak(state, frame, verticalSpeed);
		state.bumpLogTimer -= dt;
		if (state.bumpLogTimer > 0) return;
		LogSuspensionBump(veh, state, c, "window");
		state.bumpLogTimer = 1.0f;
		ResetSuspensionBumpPeak(state);
	}

	bool Pose(TESObjectREFR* veh, UInt8* root, const Config& c,
		float dt, const WheelInput& input, SuspensionWheelVisualFrame& frame, const char*& failure)
	{
		using namespace SuspensionContactShadow;
		failure = "contact";
		if (!Ready(veh, c) || !root) return false;
		for (int w = 0; w < 4; w++)
			if (input.flat[w] > 0) { failure = "flat"; return false; }
		static const char* const expectedParentName[4] = {
			"SteerFL", "SteerFR", "RotControl", "RotControl" };
		NiAVObject* node[4] = {};
		NiNode* parent[4] = {};
		float requested[4] = {}, applied[4] = {};
		RenderTravelSolution limit[4];
		for (int w = 0; w < 4; w++) {
			node[w] = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, kWheelNames6[w]);
			parent[w] = node[w] ? node[w]->m_parent : nullptr;
			UInt8* expectedParent = ((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, expectedParentName[w]);
			if (!node[w] || !parent[w] || (UInt8*)parent[w] != expectedParent) {
				failure = "hierarchy";
				return false;
			}
			float parentScale = parent[w]->m_transformWorld.scale;
			const NiMatrix33& rotation = parent[w]->m_transformWorld.rotate;
			if (!Finite(parentScale) || fabsf(parentScale) < 0.001f) {
				failure = "scale";
				return false;
			}
			for (int i = 0; i < 9; i++)
				if (!Finite((&rotation.cr[0][0])[i])) {
					failure = "rotation";
					return false;
				}
			const Vec3& solved = s_suspensionShadow.wheel[w].solvedCentre;
			if (!Finite(solved)) { failure = "target"; return false; }
			NiVector3 worldDelta = {
				solved.x - parent[w]->m_transformWorld.translate.x,
				solved.y - parent[w]->m_transformWorld.translate.y,
				solved.z - parent[w]->m_transformWorld.translate.z
			};
			NiVector3 targetLocal = WorldDeltaToLocal(parent[w], worldDelta);
			float dx = targetLocal.x - node[w]->m_transformLocal.translate.x;
			float dy = targetLocal.y - node[w]->m_transformLocal.translate.y;
			if (!Finite(targetLocal.x) || !Finite(targetLocal.y) || !Finite(targetLocal.z)
				|| dx * dx + dy * dy > 1.0f) {
				failure = "reprojection";
				return false;
			}
			float restZ = RestZ((UInt8*)node[w], kWheelNames6[w]);
			requested[w] = targetLocal.z - restZ;
			float well = w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
			float droop = SuspensionRenderDroopLimit(c, w);
			limit[w] = ClampRenderTravel(requested[w], well, droop);
			if (!limit[w].valid) { failure = "limit"; return false; }
			if (!s_suspensionShadow.authorityRenderValid[w])
				applied[w] = limit[w].applied;
			else {
				float current = s_suspensionShadow.authorityRender[w];
				if (current > well) current = well;
				else if (current < -droop) current = -droop;
				applied[w] = AdvanceRenderTravel(current, limit[w].applied, 120.0f, dt);
			}
		}
		frame = SuspensionWheelVisualFrame();
		for (int w = 0; w < 4; w++) {
			s_suspensionShadow.authorityRender[w] = applied[w];
			s_suspensionShadow.authorityRenderValid[w] = true;
			frame.rawTravel[w] = requested[w];
			frame.appliedTravel[w] = applied[w];
			frame.travelCap[w] = w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
			frame.node[w] = NodeWheel(root, kWheelNames6[w],
				w < 2 ? input.frontAngle : input.rearAngle, applied[w]);
			if (!frame.node[w]) { failure = "publish"; return false; }
			frame.hit[w] = input.hit[w];
			frame.ground[w] = input.ground[w];
			frame.support[w] = input.support[w];
		}
		s_suspensionShadow.authorityFrames++;
		if (s_suspensionShadow.authorityLogTimer > 0) {
			s_suspensionShadow.authorityLogTimer -= dt;
			if (s_suspensionShadow.authorityLogTimer < 0)
				s_suspensionShadow.authorityLogTimer = 0;
		}
		failure = nullptr;
		return true;
	}

	void TraceEnvelope(TESObjectREFR* veh, UInt8* root, const Config& c,
		const SuspensionWheelVisualFrame& visual, bool authorityPose,
		const char* authorityFailure, float dt, const float* flatness,
		const float* reachSupport, const float* reachExcess)
	{
		using namespace SuspensionContactShadow;
		if (!veh || !root
			|| s_suspensionShadow.refID != veh->refID
			|| c.wheelTravelDownF < 0 || c.wheelTravelDownR < 0)
			return;
		SuspensionShadowState& state = s_suspensionShadow;
		state.envelopeLogTimer -= dt;
		state.envelopeViolationCooldown -= dt;
		bool periodic = state.envelopeLogTimer <= 0;
		if (periodic) state.envelopeLogTimer = 2.0f;
		float commanded[4] = {}, actual[4] = {}, poseError[4] = {}, flatOffset[4] = {};
		RenderTravelInvariant invariant[4];
		bool violation[4] = {};
		bool anyViolation = false;
		for (int w = 0; w < 4; w++) {
			commanded[w] = visual.appliedTravel[w] + visual.groundCorrection[w]
				+ visual.presentationCorrection[w];
			NiAVObject* node = (NiAVObject*)visual.node[w];
			if (!node) {
				violation[w] = anyViolation = true;
				state.envelopeViolations++;
				actual[w] = poseError[w] = -999.0f;
				continue;
			}
			float flat = flatness[w];
			if (flat > 0)
				flatOffset[w] = TyreDeformation::StanceDrop(w < 2 ? c.wheelRadF : c.wheelRadR,
					flat, FlatStanceLimit(c));
			if (flat > 0)
				if (NiNode* rig = PuncturedTyre::Find(node))
					flatOffset[w] = PuncturedTyre::Drop(rig, flat);
			float restZ = RestZ((UInt8*)node, kWheelNames6[w]);
			float maximumCompression = w < 2
				? c.wheelTravelUpF : c.wheelTravelUpR;
			float maximumDroop = SuspensionRenderDroopLimit(c, w);
			invariant[w] = VerifyRenderTravel(node->m_transformLocal.translate.z,
				restZ, flatOffset[w], commanded[w], maximumCompression,
				maximumDroop, 0.02f);
			actual[w] = invariant[w].normalizedTravel;
			poseError[w] = invariant[w].poseError;
			violation[w] = !invariant[w].valid || !invariant[w].withinBounds
				|| !invariant[w].poseMatches;
			if (violation[w]) {
				anyViolation = true;
				state.envelopeViolations++;
			}
		}
		const char* path = authorityPose ? "authority" : "fallback";
		const char* reason = authorityPose ? "none"
			: (authorityFailure ? authorityFailure : "disabled");
		if (periodic)
			Log("wheeltravel: ref %08X base %08X mount %u frame %u path %s/%s raw %.2f/%.2f/%.2f/%.2f cmd %.2f/%.2f/%.2f/%.2f actual %.2f/%.2f/%.2f/%.2f up %.2f/%.2f down %.2f/%.2f support %.2f/%.2f/%.2f/%.2f reach %.2f/%.2f/%.2f/%.2f excess %.2f/%.2f/%.2f/%.2f flat %.2f/%.2f/%.2f/%.2f poseErr %.3f/%.3f/%.3f/%.3f violations %u",
				veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
				state.mount, DrivablesFrame(), path, reason,
				visual.rawTravel[0], visual.rawTravel[1],
				visual.rawTravel[2], visual.rawTravel[3],
				commanded[0], commanded[1], commanded[2], commanded[3],
				actual[0], actual[1], actual[2], actual[3],
				c.wheelTravelUpF, c.wheelTravelUpR,
				c.wheelTravelDownF, c.wheelTravelDownR,
				visual.support[0], visual.support[1], visual.support[2], visual.support[3],
				reachSupport[0], reachSupport[1],
				reachSupport[2], reachSupport[3],
				reachExcess[0], reachExcess[1],
				reachExcess[2], reachExcess[3],
				flatOffset[0], flatOffset[1], flatOffset[2], flatOffset[3],
				poseError[0], poseError[1], poseError[2], poseError[3],
				state.envelopeViolations);
		if (!anyViolation || state.envelopeViolationCooldown > 0) return;
		state.envelopeViolationCooldown = 0.25f;
		for (int w = 0; w < 4; w++) {
			if (!violation[w]) continue;
			Log("wheeltravel-violation: ref %08X base %08X mount %u frame %u path %s/%s w %s raw/cmd/actual %.3f/%.3f/%.3f limit %.3f/%.3f poseErr %.3f flat %.3f support/reach/excess %.3f/%.3f/%.3f",
				veh->refID, veh->baseForm ? veh->baseForm->refID : 0,
				state.mount, DrivablesFrame(), path, reason, kWheelNames6[w],
				visual.rawTravel[w], commanded[w], actual[w],
				-SuspensionRenderDroopLimit(c, w),
				w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR,
				poseError[w], flatOffset[w], visual.support[w],
				reachSupport[w], reachExcess[w]);
		}
	}

	void TraceRender(TESObjectREFR* veh, const Config& c,
		const SuspensionWheelVisualFrame& visual, const float postClearance[4],
		const bool postValid[4], float dt, const float* flatness, const RenderOffsets& offsets)
	{
		using namespace SuspensionContactShadow;
		SuspensionShadowState& state = s_suspensionShadow;
		if (!veh || !c.suspensionRenderShadow || state.refID != veh->refID
			|| state.baseID != (veh->baseForm ? veh->baseForm->refID : 0))
			return;
		state.renderLogTimer -= dt;
		if (state.renderLogTimer > 0) return;
		state.renderLogTimer = 5.0f;
		UInt32 frame = DrivablesFrame();
		if (state.solveFrame != frame) {
			Log("susp-shadow-render-frame: ref %08X base %08X mount %u unavailable stale solve/current %u/%u",
				veh->refID, state.baseID, state.mount, state.solveFrame, frame);
			return;
		}
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		UInt8* lean = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
			root, "##DrvLean");
		NiAVObject* leanObject = (NiAVObject*)lean;
		Log("susp-shadow-render-frame: ref %08X base %08X mount %u frame %u lean %p local/world %.2f/%.2f scale %.4f rigDrop %.2f trim/heave %.2f/%.2f",
			veh->refID, state.baseID, state.mount, frame, lean,
			leanObject ? leanObject->m_transformLocal.translate.z : -999.0f,
			leanObject ? leanObject->m_transformWorld.translate.z : -999.0f,
			leanObject ? leanObject->m_transformWorld.scale : 0,
			offsets.rigDrop, offsets.leanTrim, offsets.heave);
		static const char* const wheelName[4] = {
			"WheelFL", "WheelFR", "WheelRL", "WheelRR" };
		static const char* const parentName[4] = {
			"SteerFL", "SteerFR", "RotControl", "RotControl" };
		for (int w = 0; w < 4; w++) {
			const WheelFrame& shadow = state.wheel[w];
			NiAVObject* node = (NiAVObject*)visual.node[w];
			NiNode* parent = node ? node->m_parent : nullptr;
			if (!shadow.valid || !shadow.travel.valid || !node || !parent) {
				Log("susp-shadow-render: ref %08X base %08X mount %u w %s unavailable contact/node/parent %u/%p/%p",
					veh->refID, state.baseID, state.mount, kSuspensionShadowWheel[w],
					shadow.valid ? 1 : 0, node, parent);
				continue;
			}
			const Vec3& solved = shadow.solvedCentre;
			float parentScale = parent->m_transformWorld.scale;
			const NiMatrix33& parentRotation = parent->m_transformWorld.rotate;
			bool transformValid = Finite(solved) && Finite(parentScale)
				&& fabsf(parentScale) >= 0.001f;
			for (int i = 0; i < 9 && transformValid; i++)
				transformValid = Finite((&parentRotation.cr[0][0])[i]);
			if (!transformValid) {
				Log("susp-shadow-render: ref %08X base %08X mount %u w %s invalid parent transform scale %.4f",
					veh->refID, state.baseID, state.mount,
					kSuspensionShadowWheel[w], parentScale);
				continue;
			}
			NiVector3 worldDelta = {
				solved.x - parent->m_transformWorld.translate.x,
				solved.y - parent->m_transformWorld.translate.y,
				solved.z - parent->m_transformWorld.translate.z
			};
			NiVector3 targetLocal = WorldDeltaToLocal(parent, worldDelta);
			const NiVector3& currentLocal = node->m_transformLocal.translate;
			float restZ = RestZ((UInt8*)node, wheelName[w]);
			float parentTravel = targetLocal.z - restZ;
			float actualTravel = currentLocal.z - restZ;
			float localDx = targetLocal.x - currentLocal.x;
			float localDy = targetLocal.y - currentLocal.y;
			float xyError = sqrtf(localDx * localDx + localDy * localDy);
			Vec3 projected = TransformPoint({
				parent->m_transformWorld.translate.x,
				parent->m_transformWorld.translate.y,
				parent->m_transformWorld.translate.z },
				&parentRotation.cr[0][0], parentScale,
				{ currentLocal.x, currentLocal.y, targetLocal.z });
			float projectDx = projected.x - solved.x;
			float projectDy = projected.y - solved.y;
			float projectDz = projected.z - solved.z;
			float projectError = sqrtf(projectDx * projectDx
				+ projectDy * projectDy + projectDz * projectDz);
			float actualDx = node->m_transformWorld.translate.x - solved.x;
			float actualDy = node->m_transformWorld.translate.y - solved.y;
			float actualDz = node->m_transformWorld.translate.z - solved.z;
			float actualError = sqrtf(actualDx * actualDx
				+ actualDy * actualDy + actualDz * actualDz);
			float signedSurface = -(shadow.travel.clampedLength
				- shadow.contact.requiredLength) * shadow.contact.normalTravelPerUnit;
			float surfaceGap = signedSurface > 0 ? signedSurface : 0;
			float surfacePenetration = signedSurface < 0 ? -signedSurface : 0;
			float flat = flatness[w];
			UInt8* expectedParent = ((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, parentName[w]);
			Log("susp-shadow-render: ref %08X base %08X mount %u w %s node/parent/expected %p/%p/%p ok %u targetW %.2f/%.2f/%.2f targetL %.3f/%.3f/%.3f restL %.3f/%.3f/%.3f travel direct/parent/actual/cap %.3f/%.3f/%.3f/%.3f error xy/project/actual %.3f/%.3f/%.3f axis %.4f/%.4f/%.4f scale %.4f flat %.3f limit pen/gap %.3f/%.3f surface gap/pen %.3f/%.3f guard %u/%.3f",
				veh->refID, state.baseID, state.mount, kSuspensionShadowWheel[w],
				node, parent, expectedParent, (UInt8*)parent == expectedParent ? 1 : 0,
				solved.x, solved.y, solved.z,
				targetLocal.x, targetLocal.y, targetLocal.z,
				currentLocal.x, currentLocal.y, restZ,
				shadow.travel.renderTravel, parentTravel, actualTravel,
				visual.travelCap[w], xyError, projectError, actualError,
				parentRotation.cr[0][2] * parentScale,
				parentRotation.cr[1][2] * parentScale,
				parentRotation.cr[2][2] * parentScale, parentScale,
				flat, shadow.travel.unresolvedLength,
				shadow.travel.unreachableGapLength, surfaceGap, surfacePenetration,
				postValid && postValid[w] ? 1 : 0,
				postClearance && postValid && postValid[w] ? postClearance[w] : -999.0f);
		}
	}

	void Fallback(TESObjectREFR* veh, const char* authorityFailure, float dt)
	{
		s_suspensionShadow.authorityFallbacks++;
		for (int w = 0; w < 4; w++)
			s_suspensionShadow.authorityRenderValid[w] = false;
		s_suspensionShadow.authorityLogTimer -= dt;
		if (s_suspensionShadow.authorityLogTimer <= 0) {
			s_suspensionShadow.authorityLogTimer = 1.0f;
			Log("susp-authority: ref %08X frame %u legacy fallback %s active %u fallback %u",
				veh->refID, DrivablesFrame(),
				authorityFailure ? authorityFailure : "disabled",
				s_suspensionShadow.authorityFrames,
				s_suspensionShadow.authorityFallbacks);
		}
	}

	const WheelFrame& Wheel(unsigned wheel) { return s_suspensionShadow.wheel[wheel]; }
}

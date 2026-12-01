#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "HoverGlideRuntime.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>
namespace Drivables::HoverGlideRuntime
{
	Gate Advance(HoverGlide::State& state, TESObjectREFR* veh, PlayerCharacter* pc,
		const Config& c, const SceneQueries::Context& queries, UInt32 filterInfo, Frame frame)
	{
		auto ray = [&](float x0, float y0, float z0, float x1, float y1, float z1,
			UInt32 filter, float* fraction, UInt32* actor = nullptr,
			TESObjectREFR** owner = nullptr, int* material = nullptr, UInt8** body = nullptr) {
			return SceneQueries::ProbeRay({queries.driveBody, 0, nullptr},
				{{x0,y0,z0},{x1,y1,z1},filter}, {fraction,actor,owner,material,body});
		};
		auto ground = [&](float x, float y, float z, UInt32 filter, float* height,
			int* material, TESForm** base, TESObjectREFR* ignoreA, TESObjectREFR* ignoreB,
			UInt32* owner, UInt8** body, NiVector3* normal) {
			return SceneQueries::ProbeGroundSelected(queries,
				{{x,y,z},filter,ignoreA,ignoreB}, {height,material,base,owner,body,normal});
		};

		Gate gate;
		if (!c.hoverBike) return gate;
		HoverGlide::Age(state, frame.dt);
		bool reversed = HoverGlide::SetDirection(state, frame.direction);
		if (reversed && (state.phase != HoverGlide::kPhaseClear || state.loggedCandidate)) {
			Log("hoverglide: abort reverse");
			HoverGlide::Abort(state);
			state.loggedCandidate = false;
		}
		bool activeFlight = HoverGlide::FlightWindowActive(state);
		bool supportedStart = frame.supported
			&& frame.height >= c.hoverHeight - 6.0f;
		bool enabled = frame.enabled
			&& (activeFlight || supportedStart);
		if (!enabled) {
			if (state.phase != HoverGlide::kPhaseClear || state.loggedCandidate)
				Log("hoverglide: abort unsupported");
			HoverGlide::Abort(state);
			state.loggedCandidate = false;
			return gate;
		}

		float frontDistance = EffectiveDynamicsFrontDistance(c);
		float rearDistance = EffectiveDynamicsRearDistance(c);
		float frontGround = (frame.ground[0] + frame.ground[1]) * 0.5f;
		float rearGround = (frame.ground[2] + frame.ground[3]) * 0.5f;
		float roadCentre = (frontGround + rearGround) * 0.5f
			- tanf(frame.planePitch) * (frontDistance - rearDistance) * 0.5f;
		if (!HoverGlide::Finite(roadCentre) || !HoverGlide::Finite(frame.planePitch)
			|| !HoverGlide::Finite(frame.planeRoll)) {
			if (state.phase != HoverGlide::kPhaseClear || state.loggedCandidate)
				Log("hoverglide: abort road-plane");
			HoverGlide::Abort(state);
			state.loggedCandidate = false;
			return gate;
		}

		float horizontalSpeed = sqrtf(frame.forwardSpeed * frame.forwardSpeed + frame.leftSpeed * frame.leftSpeed);
		if (!HoverGlide::Finite(horizontalSpeed)
			|| !HoverGlide::Finite(c.probeHalfWidth)
			|| !HoverGlide::Finite(c.probeFwdX)
			|| !HoverGlide::Finite(c.probeRearX)) {
			if (state.phase != HoverGlide::kPhaseClear || state.loggedCandidate)
				Log("hoverglide: abort invalid-input");
			HoverGlide::Abort(state);
			state.loggedCandidate = false;
			return gate;
		}
		HoverGlide::AdvanceDistance(state, horizontalSpeed * 70.0f * frame.dt);
		float preview = HoverGlide::Clamp(140.0f + horizontalSpeed * 70.0f * 0.28f,
			180.0f, 800.0f);
		float halfWidth = HoverGlide::Clamp(c.probeHalfWidth, 0.0f, 180.0f);
		int column = HoverGlide::NextColumn(state);
		float left = halfWidth * (1.0f - column);
		float travelX = frame.sinHeading * state.direction;
		float travelY = frame.cosHeading * state.direction;
		float leftX = -frame.cosHeading;
		float leftY = frame.sinHeading;
		float bumper = state.direction > 0 ? c.probeFwdX : -c.probeRearX;
		bumper = HoverGlide::Clamp(bumper, 0.0f, 250.0f);
		float localStart = state.direction * bumper;
		float localEnd = state.direction * (bumper + preview);
		float toeHeight = frame.height - 8.0f;
		float startRoad = HoverGlide::PredictRoadZ(roadCentre,
			frame.planePitch, frame.planeRoll, localStart, left);
		float endRoad = HoverGlide::PredictRoadZ(roadCentre,
			frame.planePitch, frame.planeRoll, localEnd, left);
		float x0 = veh->position.x + travelX * bumper + leftX * left;
		float y0 = veh->position.y + travelY * bumper + leftY * left;
		float x1 = x0 + travelX * preview;
		float y1 = y0 + travelY * preview;
		float fraction = 1.0f;
		UInt32 actorRefID = 0;
		TESObjectREFR* faceOwner = nullptr;
		UInt8* faceBody = nullptr;
		bool toeHit = ray(x0, y0, startRoad + toeHeight,
			x1, y1, endRoad + toeHeight, filterInfo, &fraction,
			&actorRefID, &faceOwner, nullptr, &faceBody);
		HoverGlide::Observation observation;
		observation.toeHit = toeHit;
		observation.valid = !toeHit || (HoverGlide::Finite(fraction)
			&& fraction >= 0 && fraction <= 1.0f);
		observation.actor = actorRefID != 0;
		observation.currentHover = frame.height;
		float hitDistance = toeHit && observation.valid ? fraction * preview : 0;
		UInt32 faceRefID = faceOwner ? faceOwner->refID : actorRefID;
		constexpr int kEnvelopeSamples = 4;
		const float envelopeOffset[kEnvelopeSamples] = { 2.0f, 24.0f, 52.0f, 88.0f };
		float envelopeX[kEnvelopeSamples] = {};
		float envelopeY[kEnvelopeSamples] = {};
		float envelopeRoad[kEnvelopeSamples] = {};
		float envelopeTop[kEnvelopeSamples] = {};
		HoverGlide::HeightEnvelope envelope;
		UInt32 sameGeometrySamples = 0;
		if (toeHit && observation.valid && !observation.actor) {
			for (int i = 0; i < kEnvelopeSamples; i++) {
				float distance = hitDistance + envelopeOffset[i];
				float forward = state.direction * (bumper + distance);
				envelopeX[i] = x0 + travelX * distance;
				envelopeY[i] = y0 + travelY * distance;
				envelopeRoad[i] = HoverGlide::PredictRoadZ(roadCentre,
					frame.planePitch, frame.planeRoll, forward, left);
				float sampleZ = 0;
				UInt32 sampleRefID = 0;
				UInt8* sampleBody = nullptr;
				NiVector3 sampleNormal = { 0, 0, 0 };
				bool sampleHit = ground(envelopeX[i], envelopeY[i],
					envelopeRoad[i] + 96.0f, filterInfo, &sampleZ,
					nullptr, nullptr, veh, pc, &sampleRefID, &sampleBody,
					&sampleNormal);
				envelopeTop[i] = sampleZ;
				HoverGlide::AddHeightSample(envelope, sampleHit,
					envelopeRoad[i], sampleZ, sampleNormal.z);
				bool sameGeometry = (faceRefID || sampleRefID)
					? faceRefID && sampleRefID && faceRefID == sampleRefID
					: faceBody && sampleBody && faceBody == sampleBody;
				if (sampleHit && sameGeometry) sameGeometrySamples++;
			}
			observation.topHit = HoverGlide::HeightEnvelopeReady(
				envelope, kEnvelopeSamples);
			observation.roadZ = envelope.peakRoadZ;
			observation.topZ = envelope.peakTopZ;
			observation.normalZ = envelope.peakNormalZ;
			HoverGlide::Classification preliminary = HoverGlide::Classify(observation);
			if (preliminary.decision == HoverGlide::kGlide && preliminary.extraLift > 0) {
				NiAVObject* root = (NiAVObject*)GetVehicleNode(veh);
				float currentTop = veh->position.z + 160.0f;
				if (root && root->m_kWorldBound)
					currentTop = root->m_kWorldBound->center.z + root->m_kWorldBound->radius;
				for (int i = 0; i < kEnvelopeSamples; i++) {
					float candidateTop = currentTop + envelopeRoad[i] - roadCentre;
					if (!HoverGlide::Finite(candidateTop)
						|| !HoverGlide::Finite(envelopeTop[i])) {
						observation.valid = false;
						break;
					}
					float clearanceFrom = 0;
					float clearanceTo = 0;
					//the measured obstacle owns everything through its top; starting at the
					//unraised roof made a tall ramp collide with its own ceiling ray
					if (!HoverGlide::AddedHeightClearanceBand(candidateTop,
						envelopeTop[i], preliminary.extraLift,
						clearanceFrom, clearanceTo))
						continue;
					float ceilingFraction = 1.0f;
					if (ray(envelopeX[i], envelopeY[i], clearanceFrom,
						envelopeX[i], envelopeY[i], clearanceTo,
						filterInfo, &ceilingFraction)) {
						observation.ceilingBlocked = true;
						break;
					}
				}
			}
		}
		HoverGlide::Classification result = HoverGlide::Classify(observation);
		bool retained = HoverGlide::RetainsCommittedTraversal(state, result);
		HoverGlide::Classification controlResult = result;
		if (retained) controlResult = HoverGlide::Classification();
		HoverGlide::Store(state, column, controlResult, faceRefID, hitDistance);
		HoverGlide::Classification sweep = HoverGlide::Aggregate(state);
		gate.sweep = sweep;
		gate.currentGlide = result.decision == HoverGlide::kGlide
			&& gate.sweep.decision == HoverGlide::kGlide
			&& fabsf(hitDistance - sweep.distance) <= HoverGlide::kColumnDistanceBand;
		gate.currentBlock = controlResult.decision == HoverGlide::kBlock
			&& controlResult.reason != HoverGlide::kReasonActor;
		gate.column = column;
		gate.distance = hitDistance;
		gate.hitX = x0 + travelX * hitDistance;
		gate.hitY = y0 + travelY * hitDistance;
		gate.refID = faceRefID;
		gate.body = faceBody;
		if (gate.currentGlide) {
			float requiredTravel = state.travel + hitDistance
				+ frontDistance + rearDistance + 32.0f;
			if (requiredTravel > state.holdUntilTravel)
				state.holdUntilTravel = requiredTravel;
		}
		if (sweep.decision == HoverGlide::kGlide) {
			float requiredRate = HoverGlide::RequiredRiseRate(sweep.extraLift,
				horizontalSpeed * 70.0f, sweep.distance);
			if (state.targetLift <= 0 || requiredRate > state.riseRate)
				state.riseRate = requiredRate;
		}
		HoverGlide::Phase oldPhase = state.phase;
		float oldLift = state.lift;
		bool underVehicle = state.targetLift > 0
			&& state.travel < state.holdUntilTravel;
		HoverGlide::AdvanceVirtualLift(state, sweep, underVehicle, true,
			horizontalSpeed, frame.dt, state.riseRate);
		if (oldPhase == HoverGlide::kPhaseClear
			&& state.phase == HoverGlide::kPhaseRising)
			Log("hoverglide: lift begin target %.1f hold %.1f rate %.1f active 1",
				state.targetLift, state.holdUntilTravel, state.riseRate);
		if (toeHit) {
			bool changed = !state.loggedCandidate || state.lastLoggedRefID != faceRefID
				|| state.lastLoggedDecision != result.decision
				|| state.lastLoggedReason != result.reason;
			if (changed || state.logCooldown <= 0) {
				if (faceRefID)
					Log("hoverglide: acquire dir %.0f col %d toe %.1f face %08X",
						state.direction, column, hitDistance, faceRefID);
				else
					Log("hoverglide: acquire dir %.0f col %d toe %.1f body %p",
						state.direction, column, hitDistance, faceBody);
				Log("hoverglide: classify envelope %u/%u top %.1f road %.1f rise %.1f normal %.2f same %u ceiling %u result %s reason %s retained %u sweep %s band %.1f lift %.1f",
					envelope.samples, (UInt32)kEnvelopeSamples,
					observation.topHit ? observation.topZ : 0.0f,
					observation.topHit ? observation.roadZ : 0.0f,
					result.rise, observation.topHit ? observation.normalZ : 0.0f,
					sameGeometrySamples,
					observation.ceilingBlocked ? 1u : 0u,
					HoverGlide::DecisionName(result.decision),
					HoverGlide::ReasonName(result.reason),
					retained ? 1u : 0u,
					HoverGlide::DecisionName(sweep.decision), sweep.distance, state.lift);
				state.lastLoggedRefID = faceRefID;
				state.lastLoggedDecision = result.decision;
				state.lastLoggedReason = result.reason;
				state.logCooldown = 0.5f;
				state.loggedCandidate = true;
			}
		}
		if (oldPhase != HoverGlide::kPhaseRelease
			&& oldPhase != HoverGlide::kPhaseSettling
			&& (state.phase == HoverGlide::kPhaseRelease
				|| state.phase == HoverGlide::kPhaseSettling))
			Log("hoverglide: release lift %.1f travel %.1f hold %.1f clear %.2f active 1",
				oldLift, state.travel, state.holdUntilTravel, state.clearTime);
		if (!toeHit && sweep.decision == HoverGlide::kClear
			&& state.phase == HoverGlide::kPhaseClear)
			state.loggedCandidate = false;
		return gate;
	}
}

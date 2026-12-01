#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "ContactSampling.h"
#include "Config.h"
#include "Log.h"
#include "CarCrush.h"
#include "TrackBeltSupport.h"
#include "VehicleProfiles.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/NativeTyreContact.h"
#include <cmath>

namespace Drivables::ContactSampling
{
	constexpr UInt32 kForm_MetroExtRailsStrait01 = 0x0006253C;

	static bool VehicleSurface(TESObjectREFR* ref)
	{
		return CarCrush::IsBound(ref->refID) || IsWorkerVehicleBase(ref->baseForm);
	}

	constexpr float kProbeOriginLimit = 90.0f;
	//game units a spring may stand above the rigid tyre's lowest point on a vehicle, past it the hull meets the face
	constexpr float kVehicleStepSlop = 4.0f;

	//lowest point of the body-fixed tyre hull, its centre sits a radius above the root plane
	static float TyreHullBottom(const NiTransform& world, float forward, float side, float radius, float halfWidth)
	{
		NiVector3 centre(world.rotate.MultiplyVector(_mm_set_ps(0, radius * world.scale,
			-side * world.scale, forward * world.scale)));
		NiVector3 axis(world.rotate.MultiplyVector(_mm_set_ps(0, 0, 1, 0)));
		float tilt = std::fabs(axis.z) < 1 ? std::fabs(axis.z) : 1.0f;
		return world.translate.z + centre.z
			- (radius * std::sqrt(1 - tilt * tilt) + halfWidth * tilt) * world.scale;
	}

	//bound the probe lever so a bad previous contact plane cannot run away
	static float ProbeLean(float tangent, float lever)
	{
		float offset = tangent * lever;
		if (!std::isfinite(offset)) return 0;
		if (offset > kProbeOriginLimit) return kProbeOriginLimit;
		if (offset < -kProbeOriginLimit) return -kProbeOriginLimit;
		return offset;
	}

	static bool IsRailTrackForm(TESForm* base)
	{
		if (!base) return false;
		if (base->refID == kForm_MetroExtRailsStrait01) return true;
		const char* edid = base->GetEditorID();
		if (!edid) return false;
		return !_strnicmp(edid, "MetroExtRails", 13) || !_strnicmp(edid, "NVRrailsExt", 11);
	}

	void UpdatePlane(State& state, SuspensionContactFrame& frame,
		const Config& config, float front, float rear, float halfTrack)
	{
		float wheelbase = front + rear;
		float track = halfTrack * 2.0f;
		frame.planePitch = atanf(((frame.ground[0] + frame.ground[1])
			- (frame.ground[2] + frame.ground[3])) * 0.5f / wheelbase);
		frame.planeRoll = config.bicycle ? 0
			: -atanf(((frame.ground[1] + frame.ground[3])
				- (frame.ground[0] + frame.ground[2])) * 0.5f / track);
		frame.contactPitch = frame.planePitch;
		frame.contactRoll = frame.planeRoll;
		if (frame.contactPitch > 0.80f) frame.contactPitch = 0.80f;
		else if (frame.contactPitch < -0.80f) frame.contactPitch = -0.80f;
		if (frame.contactRoll > 0.80f) frame.contactRoll = 0.80f;
		else if (frame.contactRoll < -0.80f) frame.contactRoll = -0.80f;
		state.planePitchPrev = frame.contactPitch;
		state.planeRollPrev = frame.contactRoll;
		float terrainPitch = frame.planePitch;
		float terrainRoll = frame.planeRoll;
		if (terrainPitch > 0.45f) terrainPitch = 0.45f;
		else if (terrainPitch < -0.45f) terrainPitch = -0.45f;
		if (terrainRoll > 0.45f) terrainRoll = 0.45f;
		else if (terrainRoll < -0.45f) terrainRoll = -0.45f;
		state.tpPrev = terrainPitch;
		state.trPrev = terrainRoll;
	}

	void Sample(State& state, TESObjectREFR* veh, TESObjectREFR* ignore,
		const Config& c, UInt32 filterInfo, SuspensionContactFrame& frame,
		const Placement& placement, Statistics statistics, const Services& services)
	{
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		float halfTrack = c.bicycle ? 0
			: EffectiveDynamicsHalfTrack(c);
		float sinA = sinf(placement.heading), cosA = cosf(placement.heading);
		NiTransform world;
		bool bodyPose = false;
		if (c.tracked || c.nativeTyreCollision) if (auto root = veh->GetRefNiNode()) {
			world = root->m_transformWorld;
			world.scale = root->m_transformWorld.scale; //sdk assignment copies only rotation and translation
			bodyPose = true;
		}
		NiTransform hullPose;
		bool tyreHulls = false;
		if (c.monsterTruck) if (auto root = veh->GetRefNiNode()) {
			hullPose = root->m_transformWorld;
			hullPose.scale = root->m_transformWorld.scale;
			tyreHulls = std::isfinite(hullPose.scale) && hullPose.scale > 0;
		}
		for (int w = 0; w < 4; w++) {
			frame.side[w] = (w == 0 || w == 2) ? -halfTrack : halfTrack;
			if (c.nativeTyreCollision) {
				float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, halfTrack,
					c.suspensionHalfTrackF, c.suspensionHalfTrackR);
				frame.side[w] = (w & 1) ? axleHalf : -axleHalf;
			}
			frame.forward[w] = w < 2 ? front : -rear;
		}
		frame.tandemSide[0] = frame.tandemSide[2] = -halfTrack;
		frame.tandemSide[1] = frame.tandemSide[3] = halfTrack;
		frame.tandemForward[0] = frame.tandemForward[1] = c.probeRearX;
		frame.tandemForward[2] = frame.tandemForward[3] = c.probeRear2X;
		bool tandemRail[4] = {};
		TESForm* railBase = nullptr;
		int ordinaryPatches = c.tandemRear ? 2 : 4;
		bool traceWheelGround = placement.traceWheelGround;
		GroundContactTrace patchTrace[kMaxSamples];
		if (c.dynamicsTrace) {
			memset(state.wheelProbeCount, 0, sizeof(state.wheelProbeCount));
			memset(state.wheelProbeOwner, 0, sizeof(state.wheelProbeOwner));
			memset(state.wheelProbeBody, 0, sizeof(state.wheelProbeBody));
			memset(state.wheelProbeZ, 0, sizeof(state.wheelProbeZ));
			memset(state.wheelProbeHit, 0, sizeof(state.wheelProbeHit));
		}
		for (int w = 0; w < ordinaryPatches; w++) {
			if (c.nativeTyreCollision && (!bodyPose || !std::isfinite(world.scale) || world.scale <= 0)) {
				state.fPhHit[w] = frame.hit[w] = false;
				frame.ground[w] = placement.previousGround[w];
				statistics.misses++;
				continue;
			}
			float anchor = w < 2 ? placement.frontAnchor : placement.rearAnchor;
			float cx = veh->position.x + sinA * frame.forward[w] + cosA * frame.side[w];
			float cy = veh->position.y + cosA * frame.forward[w] - sinA * frame.side[w];
			float origin = veh->position.z + anchor
				+ ProbeLean(tanf(state.planePitchPrev), frame.forward[w])
				- ProbeLean(tanf(state.planeRollPrev), frame.side[w]);
			TESForm* groundBase = nullptr;
			float patchOff[kMaxSamples] = {};
			float patchZ[kMaxSamples], footprintZ[kMaxSamples];
			bool patchHit[kMaxSamples];
			UInt8* patchBody[kMaxSamples] = {};
			GroundProbePolicy wheelPolicy;
			wheelPolicy.visualWheelSupport = c.motorcycle != 0;
			wheelPolicy.axleSupport = c.tracked != 0 || c.nativeTyreCollision || c.monsterTruck || c.hopper;
			//an overhead surface cannot support a tyre, even when the long probe crosses it
			wheelPolicy.axleZ = origin - (w < 2 ? c.restLenF : c.restLenR);
			if (c.monsterTruck) {
				//a tyre stands on a vehicle no higher than its rigid hull reaches, the climb owns taller faces
				wheelPolicy.vehicleReach = true;
				wheelPolicy.vehicleReachZ = wheelPolicy.axleZ - (w < 2 ? c.wheelRadF : c.wheelRadR)
					+ (std::max)(0.0f, w < 2 ? c.springCompressionF : c.springCompressionR);
				if (tyreHulls)
					wheelPolicy.vehicleReachZ = TyreHullBottom(hullPose, frame.forward[w], frame.side[w],
						w < 2 ? c.wheelRadF : c.wheelRadR, w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR)
						+ kVehicleStepSlop;
				wheelPolicy.isVehicleRef = VehicleSurface;
			}
			int samples = TyrePatch::Offsets(TyrePatch::HalfLength(
				w < 2 ? c.wheelRadF : c.wheelRadR, c.hkPatchFraction),
				(int)c.hkPatchSamples, patchOff);
			if (c.nativeTyreCollision) samples = NativeTyreContact::kSamples;
			int nativeSample = -1;
			float nativeGap = 0;
			if (c.dynamicsTrace) state.wheelProbeCount[w] = samples;
			for (int sample = 0; sample < samples; sample++) {
				float tyreBottom = 0, rise = 0;
				NiVector3 probe{cx + sinA * patchOff[sample], cy + cosA * patchOff[sample], origin};
				if (bodyPose) {
					NiVector3 local{(frame.forward[w] + patchOff[sample]) * world.scale,
						-frame.side[w] * world.scale, (anchor - (w < 2 ? c.restLenF : c.restLenR)) * world.scale};
					if (c.nativeTyreCollision) {
						local.x = frame.forward[w] * world.scale;
						local.z = (w < 2 ? c.wheelRadF : c.wheelRadR) * world.scale;
					}
					NiVector3 axle(world.rotate.MultiplyVector(_mm_set_ps(0, local.z, local.y, local.x)));
					axle.x += world.translate.x; axle.y += world.translate.y; axle.z += world.translate.z;
					wheelPolicy.axleZ = axle.z;
					probe = {axle.x, axle.y, axle.z + (w < 2 ? c.restLenF : c.restLenR)};
					if (c.nativeTyreCollision) {
						NiVector3 axis(world.rotate.MultiplyVector(_mm_set_ps(0, 0, 1, 0)));
						auto offset = NativeTyreContact::Offset(axis.x, axis.y, axis.z,
							w < 2 ? c.wheelRadF : c.wheelRadR,
							w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR, world.scale, sample);
						if (!offset.valid) { patchHit[sample] = false; patchZ[sample] = 0; continue; }
						probe.x += offset.x; probe.y += offset.y;
						tyreBottom = axle.z + offset.z;
					} else if (c.tracked) {
						//a road wheel meets a face along the hull's own down axis, its footprint lies on the running face
						NiVector3 face(world.rotate.MultiplyVector(_mm_set_ps(0,
							TrackBeltStops::kSupportFaceZ * world.scale, local.y, local.x)));
						NiVector3 along(world.rotate.MultiplyVector(_mm_set_ps(0, 0, 0, patchOff[sample] * world.scale)));
						probe.x = face.x + world.translate.x;
						probe.y = face.y + world.translate.y;
						rise = along.z;
					}
				}
				UInt32* owner = c.dynamicsTrace
					? &state.wheelProbeOwner[w][sample] : nullptr;
				patchHit[sample] = SceneQueries::ProbeGroundSelected(services.queryContext(),
					{ probe, filterInfo, veh, ignore, (c.motorcycle || c.tracked || c.nativeTyreCollision || c.monsterTruck || c.hopper) ? &wheelPolicy : nullptr },
					{ &patchZ[sample], sample == 0 ? &frame.material[w] : nullptr,
						sample == 0 ? &groundBase : nullptr, owner, &patchBody[sample], nullptr,
						(traceWheelGround || c.nativeTyreCollision) ? &patchTrace[sample] : nullptr });
				if (c.tracked) footprintZ[sample] = patchHit[sample] ? patchZ[sample] - rise : 0;
				if (c.nativeTyreCollision && patchHit[sample]) {
					float gap = (tyreBottom - patchZ[sample]) / world.scale;
					if (std::isfinite(gap) && (nativeSample < 0 || gap < nativeGap)) {
						nativeSample = sample;
						nativeGap = gap;
					}
				}
				if (c.dynamicsTrace) {
					state.wheelProbeBody[w][sample] = patchBody[sample];
					state.wheelProbeHit[w][sample] = patchHit[sample];
					state.wheelProbeZ[w][sample] = patchHit[sample] ? patchZ[sample] : 0;
				}
			}
			int contactSample = -1;
			frame.ground[w] = TyrePatch::Envelope(c.tracked ? footprintZ : patchZ, patchHit, samples,
				placement.previousGround[w], &frame.hit[w], &contactSample);
			if (c.nativeTyreCollision) {
				contactSample = nativeSample;
				frame.hit[w] = nativeSample >= 0;
				frame.nativeTyreGap[w] = nativeGap;
				if (frame.hit[w]) frame.ground[w] = patchZ[nativeSample];
			}
			float positiveGround = 0, negativeGround = 0;
			bool positiveHit = false, negativeHit = false;
			for (int sample = 0; sample < samples; sample++) {
				if (!patchHit[sample] || patchOff[sample] == 0) continue;
				bool positive = patchOff[sample] > 0;
				float& sideGround = positive ? positiveGround : negativeGround;
				bool& sideHit = positive ? positiveHit : negativeHit;
				if (!sideHit || patchZ[sample] > sideGround) sideGround = patchZ[sample];
				sideHit = true;
			}
			frame.footprintDirection[w] = TyrePatch::HigherEdgeDirection(
				positiveGround, positiveHit, negativeGround, negativeHit, 0.05f);
			if (c.nativeTyreCollision) frame.footprintDirection[w] = nativeSample == 1 ? 1.f : nativeSample == 2 ? -1.f : 0;
			if (contactSample >= 0) {
				frame.body[w] = patchBody[contactSample];
				if (traceWheelGround || c.nativeTyreCollision) {
					frame.groundTrace[w] = patchTrace[contactSample];
					if (contactSample == 0) frame.groundTrace[w].material = frame.material[w];
					else SceneQueries::ResolveGroundTraceMaterial(frame.groundTrace[w]);
					if (c.nativeTyreCollision) frame.material[w] = frame.groundTrace[w].material;
				}
			}
			float step = TyrePatch::StepMagnitude(frame.ground[w], placement.previousGround[w]);
			if (step > statistics.maxGroundStep) statistics.maxGroundStep = step;
			frame.rail[w] = frame.hit[w] && IsRailTrackForm(groundBase);
			if (frame.rail[w] && !railBase) railBase = groundBase;
			state.fPhHit[w] = frame.hit[w];
			if (!frame.hit[w]) {
				frame.ground[w] = placement.previousGround[w];
				statistics.misses++;
			}
		}
		if (c.tracked) TrackBeltSupport::Sample(veh, ignore, c, filterInfo, bodyPose ? &world : nullptr, services.queryContext());
		if (c.tandemRear) {
			for (int wheel = 0; wheel < 4; wheel++) {
				float cx = veh->position.x + sinA * frame.tandemForward[wheel]
					+ cosA * frame.tandemSide[wheel];
				float cy = veh->position.y + cosA * frame.tandemForward[wheel]
					- sinA * frame.tandemSide[wheel];
				float origin = veh->position.z + placement.rearAnchor
					+ ProbeLean(tanf(state.planePitchPrev), frame.tandemForward[wheel])
					- ProbeLean(tanf(state.planeRollPrev), frame.tandemSide[wheel]);
				GroundProbePolicy wheelPolicy;
				wheelPolicy.axleSupport = c.tracked != 0;
				wheelPolicy.axleZ = origin - c.restLenR;
				if (bodyPose) {
					NiVector3 local{frame.tandemForward[wheel] * world.scale, -frame.tandemSide[wheel] * world.scale,
						(placement.rearAnchor - c.restLenR) * world.scale};
					NiVector3 axle(world.rotate.MultiplyVector(_mm_set_ps(0, local.z, local.y, local.x)));
					axle.x += world.translate.x; axle.y += world.translate.y; axle.z += world.translate.z;
					cx = axle.x; cy = axle.y; origin = axle.z + c.restLenR; wheelPolicy.axleZ = axle.z;
				}
				TESForm* groundBase = nullptr;
				state.tandemPhHit[wheel] = SceneQueries::ProbeGroundSelected(services.queryContext(),
					{ { cx, cy, origin }, filterInfo, veh, ignore, c.tracked ? &wheelPolicy : nullptr },
					{ &state.tandemGndZ[wheel], &frame.tandemMaterial[wheel], &groundBase,
						nullptr, &frame.tandemBody[wheel] });
				tandemRail[wheel] = state.tandemPhHit[wheel] && IsRailTrackForm(groundBase);
				if (tandemRail[wheel] && !railBase) railBase = groundBase;
				if (!state.tandemPhHit[wheel]) statistics.misses++;
			}
			for (int side = 0; side < 2; side++) {
				int patch = side + 2;
				frame.hit[patch] = DrivingDynamics::TandemBogieHeight(
					state.tandemPhHit[side], state.tandemGndZ[side],
					state.tandemPhHit[side + 2], state.tandemGndZ[side + 2],
					frame.ground[patch]);
				frame.rail[patch] = tandemRail[side] || tandemRail[side + 2];
				int first = frame.tandemMaterial[side];
				int second = frame.tandemMaterial[side + 2];
				if (first < 0) frame.material[patch] = second;
				else if (second < 0) frame.material[patch] = first;
				else frame.material[patch] = services.materialFriction(first)
					<= services.materialFriction(second) ? first : second;
				state.fPhHit[patch] = frame.hit[patch];
				if (!frame.hit[patch]) {
					frame.ground[patch] = placement.previousGround[patch];
					statistics.misses++;
				}
			}
		}
		frame.railActive = frame.rail[0] || frame.rail[1]
			|| frame.rail[2] || frame.rail[3];
		if (frame.railActive && !state.railWasActive && railBase) {
			const char* edid = railBase->GetEditorID();
			Log("sim: rail track %08X (%s)", railBase->refID, edid ? edid : "");
		}
		state.railWasActive = frame.railActive;
		UpdatePlane(state, frame, c, front, rear, halfTrack);
	}
}

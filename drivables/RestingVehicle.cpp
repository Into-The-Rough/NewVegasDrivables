#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "Config.h"
#include "RestingVehicle.h"
#include "RestingVehicleAccess.h"
#include "PuncturedTyre.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "OneBody.h"
#include "Log.h"
#include "dynamics/HavokBody.h"
#include "dynamics/RestingSuspension.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/ParkedTyre.h"
#include "HavokBodyApi.h"
#include "VehicleBailout.h"
#include "MaterialApi.h"
#include "WheelSurfaceRuntime.h"
#include <map>
#include <cmath>
#include <cfloat>
#include <cstring>

namespace Drivables
{
	Config* ProfileForForm(UInt32 baseFormID);
	float Remap(float v, float inA, float inB, float outA, float outB);
}

namespace Drivables::RestingVehicle
{
	static bool ProbeParkedSupport(float x, float y, float z, UInt32 filter,
		float* ground, TESObjectREFR* vehicle, bool wheelClearance = false)
	{
		GroundProbePolicy policy;
		policy.parkedSupport = true;
		//embedded spawns can have ground above the old axle; final wheel checks cannot
		policy.axleZ = wheelClearance ? z : FLT_MAX;
		return SceneQueries::ProbeGroundSelected(QueryContext(),
			{ { x, y, z }, filter, vehicle, PlayerCharacter::GetSingleton(), &policy }, { ground });
	}

	constexpr UInt32 kTransformInvert = 0x4B4880;
	struct SavedPose
	{
		float position[3] = {}, matrix[9] = {}, travel[6] = {}, ground[6] = {};
		float leanZ = 0;
		UInt32 signature = 0, count = 0, mask = 0;
		float leanX = 0, leanY = 0, lift = 0;
	};
	static_assert(offsetof(SavedPose, leanX) == 112 && sizeof(SavedPose) == 124, "resting pose v1/v2 record");
	constexpr UInt32 kSavedLimit = 512;
	constexpr float kBumpedOwnLoadLimit = 1.5f;	//spring load over the hull's weight that marks an outside load
	static std::map<UInt32, SavedPose> s_poses;
	struct RejectedPose { SavedPose pose; float radius[6] = {}; bool recovery = false; };
	static std::map<UInt32, RejectedPose> s_unsupported;

	static bool SameSupport(const SavedPose& a, const SavedPose& b)
	{
		if (a.signature != b.signature || a.count != b.count || a.mask != b.mask) return false;
		if (fabsf(a.leanZ - b.leanZ) >= 0.01f) return false;
		if (fabsf(a.leanX - b.leanX) >= 0.01f || fabsf(a.leanY - b.leanY) >= 0.01f) return false;
		for (int i = 0; i < 3; i++) if (fabsf(a.position[i] - b.position[i]) >= 0.5f) return false;
		for (int i = 0; i < 9; i++) if (fabsf(a.matrix[i] - b.matrix[i]) >= 0.005f) return false;
		for (UInt32 i = 0; i < a.count; i++)
			if (fabsf(a.ground[i] - b.ground[i]) >= 0.5f
				|| fabsf(a.travel[i] - b.travel[i]) >= 0.01f) return false;
		return true;
	}

	bool Eligible(const Config& c)
	{
		return c.oneBody && c.havokDrive && UsesWheelWidthGuard(c)
			&& !c.hoverBike && !c.livingMount && !c.deckPropulsion && !c.trailer
			&& !UsesSuspensionContactAuthority(c)
			&& c.dynamicsFrontDistance > 0.5f && c.dynamicsRearDistance > 0.5f
			&& c.dynamicsHalfTrack > 0.5f;
	}

	float Droop(const Config& c, int wheel)
	{
		float configured = wheel < 2 ? c.wheelTravelDownF : c.wheelTravelDownR;
		if (configured >= 0) return configured;
		//legacy WheelUp is an absolute presentation coordinate, not a travel distance
		float neutral = -(wheel < 2 ? c.restLenF : c.restLenR) + 58
			- (wheel < 2 ? c.wheelRadF : c.wheelRadR);
		float reach = neutral - (wheel < 2 ? c.wheelUpF : c.wheelUpR);
		return reach > 0 ? reach : 0;
	}

	static bool Bind(TESObjectREFR* veh, const Config& c, NiAVObject*& root,
		NiAVObject* (&wheels)[6], float (&rest)[6], SavedPose& pose)
	{
		root = veh ? (NiAVObject*)GetVehicleNode(veh) : nullptr;
		if (!root || !Eligible(c) || !veh->parentCell) return false;
		if (root->m_parent) {
			const NiTransform& parent = root->m_parent->m_transformWorld;
			if (!std::isfinite(parent.scale) || parent.scale < 0.001f) return false;
			for (int i = 0; i < 9; i++) if (!std::isfinite(((float*)&parent.rotate)[i])) return false;
			if (!std::isfinite(parent.translate.x) || !std::isfinite(parent.translate.y)
				|| !std::isfinite(parent.translate.z)) return false;
		}
		//the physical spring coordinates are unscaled game units
		if (!std::isfinite(root->m_transformWorld.scale)
			|| fabsf(root->m_transformWorld.scale - 1) > 0.001f) return false;
		pose.count = c.tandemRear ? 6 : 4;
		pose.mask = TyreMask(veh->refID);
		pose.signature = 2166136261u;
		auto hash = [&](float value) {
			UInt32 bits; memcpy(&bits, &value, sizeof(bits));
			pose.signature = (pose.signature ^ bits) * 16777619u;
		};
		float profile[] = { c.restLenF, c.restLenR, c.wheelRadF, c.wheelRadR,
			c.wheelHalfWidthF, c.wheelHalfWidthR, c.wheelTravelUpF, c.wheelTravelUpR,
			c.wheelTravelDownF, c.wheelTravelDownR, c.wheelUpF, c.wheelUpR, c.travelF, c.travelR,
			c.dynamicsFrontDistance, c.dynamicsRearDistance,
			c.dynamicsHalfTrack, c.suspensionHalfTrackF, c.suspensionHalfTrackR,
			c.probeRearX, c.probeRear2X, c.rideFrequencyHz, c.hkPitchTrim,
			c.hkTravelGain, c.hkPatchFraction, float(c.hkPatchSamples), c.hkSuspCapG, c.mass,
			c.wheelPresentationCap };
		for (float value : profile) {
			if (!std::isfinite(value)) return false;
			hash(value);
		}
		for (UInt32 w = 0; w < pose.count; w++) {
			wheels[w] = (NiAVObject*)FindWheelNode((UInt8*)root, kWheelNames6[w]);
			if (!wheels[w] || !wheels[w]->m_parent
				|| !PuncturedTyre::WheelRest(wheels[w], rest[w])) return false;
			hash(rest[w]);
			pose.travel[w] = wheels[w]->LocalTranslate().z
				+ PuncturedTyre::CurrentDrop(wheels[w]) - rest[w];
			if (!std::isfinite(pose.travel[w])) return false;
		}
		memcpy(pose.position, &root->m_transformWorld.translate, sizeof(pose.position));
		memcpy(pose.matrix, &root->WorldRotate(), sizeof(pose.matrix));
		NiAVObject* lean = (NiAVObject*)FindWheelNode((UInt8*)root, "##DrvLean");
		if (lean) {
			pose.leanZ = lean->LocalTranslate().z;
			pose.leanX = lean->LocalTranslate().x; pose.leanY = lean->LocalTranslate().y;
			if (!CurrentLift(veh->refID, pose.lift)) {
				auto prior = s_poses.find(veh->refID);
				if (prior != s_poses.end() && fabsf(prior->second.leanZ - pose.leanZ) < 0.01f
					&& fabsf(prior->second.leanX - pose.leanX) < 0.01f
					&& fabsf(prior->second.leanY - pose.leanY) < 0.01f) pose.lift = prior->second.lift;
			}
		}
		if (!std::isfinite(pose.leanZ) || fabsf(pose.leanZ) > 60 || !std::isfinite(pose.leanX)
			|| fabsf(pose.leanX) > 60 || !std::isfinite(pose.leanY) || fabsf(pose.leanY) > 60) {
			Log("resting: %08X lean %.3f/%.3f/%.3f out of range", veh->refID, pose.leanX, pose.leanY, pose.leanZ);
			return false;
		}
		for (float v : pose.position) if (!std::isfinite(v)) return false;
		for (float v : pose.matrix) if (!std::isfinite(v)) return false;
		return fabsf(pose.position[0]) < 4096000 && fabsf(pose.position[1]) < 4096000;
	}

	struct GroundSample { NiVector3 point, normal; int material = 0; };
	static bool Ground(TESObjectREFR* veh, const Config& c, SavedPose& pose,
		UInt32* mask = nullptr, bool parked = false, GroundSample* samples = nullptr)
	{
		if (mask) *mask = 0;
		float heading = atan2f(pose.matrix[0], pose.matrix[3]);
		float s = sinf(heading), co = cosf(heading);
		float half = c.dynamicsHalfTrack;
		UInt32 filter = VehicleFilterInfo(veh, 37);
		for (UInt32 w = 0; w < pose.count; w++) {
			float forward = w < 2 ? c.dynamicsFrontDistance
				: c.tandemRear ? (w < 4 ? c.probeRearX : c.probeRear2X)
				: -c.dynamicsRearDistance;
			float side = (w & 1) ? half : -half;
			float offsets[TyrePatch::kMaxSamples], heights[TyrePatch::kMaxSamples];
			GroundSample details[TyrePatch::kMaxSamples];
			bool hits[TyrePatch::kMaxSamples];
			int n = c.tandemRear && w >= 2 ? 1 : TyrePatch::Offsets(
				TyrePatch::HalfLength(w < 2 ? c.wheelRadF : c.wheelRadR, c.hkPatchFraction),
				(int)c.hkPatchSamples, offsets);
			if (c.tandemRear && w >= 2) offsets[0] = 0;
			for (int i = 0; i < n; i++) {
				float x = pose.position[0] + s * (forward + offsets[i]) + co * side;
				float y = pose.position[1] + co * (forward + offsets[i]) - s * side;
				if (!std::isfinite(x) || !std::isfinite(y)
					|| fabsf(x) >= 4096000 || fabsf(y) >= 4096000) return false;
				hits[i] = parked
					? ProbeParkedSupport(x, y, pose.position[2] + 80, filter, &heights[i], veh)
					: SceneQueries::ProbeGroundSelected(QueryContext(),
						{ { x, y, pose.position[2] + 80 }, filter, veh, PlayerCharacter::GetSingleton(), nullptr },
						{ &heights[i], samples ? &details[i].material : nullptr, nullptr, nullptr,
							nullptr, samples ? &details[i].normal : nullptr, nullptr });
				if (samples && hits[i]) details[i].point = {x, y, heights[i]};
			}
			bool hit = false;
			pose.ground[w] = TyrePatch::Envelope(heights, hits, n, 0, &hit);
			if (samples) {
				samples[w] = {};
				float distance = FLT_MAX;
				for (int i = 0; i < n; ++i) if (hits[i] && fabsf(heights[i] - pose.ground[w]) < distance) {
					distance = fabsf(heights[i] - pose.ground[w]); samples[w] = details[i];
				}
			}
			if (mask) { if (hit) *mask |= 1u << w; }
			else if (!hit) return false;
		}
		return true;
	}

	bool SupportBumped(TESObjectREFR* veh, const Config& c, BumpedSupport& state, float dt)
	{
		state.grounded = 0; state.normalImpulse = state.brakeImpulse = 0;
		struct QuietGuard { BumpedSupport& state; bool complete = false;
			~QuietGuard() { if (!complete) state.quiet = 0; } } quietGuard{state};
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.1f) { state.valid = 0; return false; }
		NiAVObject* root = nullptr; NiAVObject* wheels[6]; float rest[6]; SavedPose pose;
		if (!Bind(veh, c, root, wheels, rest, pose) || pose.matrix[8] < 0.55f) {
			state.valid = 0; return false;
		}
		UInt8* wrapper = nullptr; NiAVObject* bodyRoot = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(veh, &wrapper, &bodyRoot);
		if (!body || !wrapper || bodyRoot != root || !body->pWorld
			|| body->motion.type < hkpMotion::kMotionType_Dynamic
			|| body->motion.type > hkpMotion::kMotionType_Box) { state.valid = 0; return false; }
		if (state.root != reinterpret_cast<std::uintptr_t>(root) || state.body != reinterpret_cast<std::uintptr_t>(body)) {
			state = BumpedSupport(); state.root = reinterpret_cast<std::uintptr_t>(root);
			state.body = reinterpret_cast<std::uintptr_t>(body);
		}
		float inverseMass = body->motion.bodyMassInv;
		if (!std::isfinite(inverseMass) || inverseMass <= 0) return false;
		UInt32 hits = 0;
		GroundSample contacts[6];
		if (!Ground(veh, c, pose, &hits, false, contacts)) { state.valid = 0; return false; }
		hkVector4 com;
		((bhkRigidBody*)wrapper)->GetCenterOfMassLoc(&com);
		float cx = com.x * kGameUnitsPerHavok, cy = com.y * kGameUnitsPerHavok;
		if (!std::isfinite(cx) || !std::isfinite(cy)) return false;
		float mass = 1 / inverseMass;
		float omega = 6.2831853f * (c.rideFrequencyHz > 0.05f ? c.rideFrequencyHz : 1.8f);
		float damping = c.rideDampingRatio > 0.05f ? c.rideDampingRatio : 0.30f;
		float capHi = c.hkSuspCapG > 0.5f ? c.hkSuspCapG : 4;
		float capLo = capHi < 2.2f ? capHi : 2.2f;
		float speed = std::hypot(body->motion.linVelocity.x, body->motion.linVelocity.y)
			/ (HavokBody::kVelScale * s_hkImpScale);
		float cap = Remap(speed, 150, 1000, capLo, capHi);
		float vertical = 0, tx = 0, ty = 0;
		float units = HavokBody::kVelScale * 70 * s_hkImpScale;
		if (!std::isfinite(units) || units <= 0) return false;
		//sample after the last physics step, before this frame's gravity-balancing impulse
		const auto& linear = body->motion.linVelocity;
		const auto& angular = body->motion.angVelocity;
		state.speed = std::sqrt(linear.x*linear.x + linear.y*linear.y + linear.z*linear.z) / units;
		state.angularSpeed = std::sqrt(angular.x*angular.x + angular.y*angular.y + angular.z*angular.z);
		for (int w = 0; w < 4; w++) {
			bool hit = (hits & (1u << w)) != 0;
			float ground = pose.ground[w];
			if (c.tandemRear && w >= 2) {
				hit &= (hits & (1u << (w + 2))) != 0;
				ground = (ground + pose.ground[w + 2]) * 0.5f;
			}
			float x = w < 2 ? c.dynamicsFrontDistance : -c.dynamicsRearDistance;
			float half = SuspensionContactShadow::AxleHalfTrack(w, c.dynamicsHalfTrack,
				c.suspensionHalfTrackF, c.suspensionHalfTrackR);
			float y = (w & 1) ? -half : half;
			float travel = (w < 2 ? c.travelF : c.travelR) / 70;
			if (travel < 0.05f) travel = 0.05f;
			float raw = (ground - pose.position[2] - pose.matrix[6] * x - pose.matrix[7] * y) / 70;
			//unsupported wheels must not pull the hull toward terrain below their reach
			if (!hit || raw < -2 * travel) { state.valid &= ~(1u << w); state.rate[w] = 0; continue; }
			float u = DrivingDynamics::Clamp(raw, -2 * travel, travel);
			float rate = (state.valid & (1u << w)) && dt > 0.001f
				? DrivingDynamics::Clamp((u - state.compression[w]) / dt, -3, 3) : 0;
			state.compression[w] = u; state.valid |= 1u << w;
			state.rate[w] += (rate - state.rate[w]) * (dt / (dt + 0.04f));
			HavokBody::SuspensionCornerForceInput input;
			input.cornerMass = RestingSuspension::CornerMass(mass, c.dynamicsFrontDistance,
				c.dynamicsRearDistance, cx, c.hkPitchTrim, w < 2);
			input.angularFrequency = omega; input.dampingRatio = damping;
			input.compressionM = u; input.compressionRate = state.rate[w]; input.support = 1;
			auto force = HavokBody::SolveSuspensionCornerForce(input);
			if (!force.valid) continue;
			float impulse = HavokBody::SuspensionImpulse(force.force, dt, input.cornerMass, cap) * s_hkImpScale;
			float lx, ly;
			HavokBody::LeverWorld(pose.matrix, x - cx, y - cy, &lx, &ly);
			vertical += impulse; tx += ly * impulse; ty -= lx * impulse;
			GroundSample contact = contacts[w];
			if (c.tandemRear && w >= 2) {
				contact.point = {(contact.point.x + contacts[w+2].point.x) * .5f,
					(contact.point.y + contacts[w+2].point.y) * .5f, ground};
				contact.normal = {(contact.normal.x + contacts[w+2].normal.x) * .5f,
					(contact.normal.y + contacts[w+2].normal.y) * .5f,
					(contact.normal.z + contacts[w+2].normal.z) * .5f};
			}
			float normal[3];
			if (impulse <= 0 || !HavokBody::NormalizeSuspensionAxis(&contact.normal.x, normal) || normal[2] < .55f) continue;
			state.grounded |= 1u << w; state.normalImpulse += impulse;
			hkVector4 point(contact.point.x / kGameUnitsPerHavok, contact.point.y / kGameUnitsPerHavok,
				contact.point.z / kGameUnitsPerHavok, 0);
			//sphere getprojectedpointvelocity reverses angular velocity; use the existing v + w cross r primitive
			const auto& center = body->motion.motionState.sweptTransform.centerOfMass1;
			auto pointVelocity = VehicleBailout::ExitPointVelocity({linear.x, linear.y, linear.z},
				{angular.x, angular.y, angular.z}, {point.x - center.x, point.y - center.y, point.z - center.z});
			float tangentLength = std::hypot(normal[0], normal[2]);
			hkVector4 tangent(normal[2] / tangentLength, 0, -normal[0] / tangentLength, 0);
			hkVector4 across(normal[1] * tangent.z, normal[2] * tangent.x - normal[0] * tangent.z,
				-normal[1] * tangent.x, 0);
			float alongSpeed = pointVelocity.x * tangent.x + pointVelocity.y * tangent.y + pointVelocity.z * tangent.z;
			float acrossSpeed = pointVelocity.x * across.x + pointVelocity.y * across.y + pointVelocity.z * across.z;
			float slip = std::hypot(alongSpeed, acrossSpeed);
			if (!std::isfinite(slip) || slip <= .0001f) continue;
			hkVector4 direction(-(tangent.x * alongSpeed + across.x * acrossSpeed) / slip,
				-(tangent.y * alongSpeed + across.y * acrossSpeed) / slip,
				-(tangent.z * alongSpeed + across.z * acrossSpeed) / slip, 0);
			float ignoredVelocity, inverse;
			body->motion.GetProjectedPointVelocity(&point, &direction, &ignoredVelocity, &inverse);
			float grip = WheelSurfaceRuntime::Friction(c, SurfaceClass(contact.material));
			float brake = ParkedTyre::Impulse(-slip, inverse, impulse * normal[2], input.cornerMass, dt, units, grip);
			if (brake > 0) {
				hkVector4 braking(direction.x * brake, direction.y * brake, direction.z * brake, 0);
				body->motion.ApplyPointImpulse(&braking, &point);
				state.brakeImpulse += brake;
			}
		}
		HkApplySuspensionImpulse(wrapper, vertical, tx * c.hkLeverScale, ty * c.hkLeverScale);
		state.applied |= vertical > 0;
		unsigned supports = 0; for (unsigned w = 0; w < 4; ++w) supports += (state.grounded >> w) & 1;
		//springs carrying well over the hull's own weight mean something rests on it, never park that pose
		float weight = mass * 9.81f * dt * units;
		bool supported = supports >= 3 && state.normalImpulse >= weight * .5f
			&& state.normalImpulse <= weight * kBumpedOwnLoadLimit;
		state.quiet = ParkedTyre::Rest(state.quiet, dt, state.speed, state.angularSpeed, supported);
		quietGuard.complete = true;
		return true;
	}

	bool RetainBumpedPose(TESObjectREFR* veh, const Config& c)
	{
		NiAVObject* root = nullptr; NiAVObject* wheels[6]; float rest[6]; SavedPose pose;
		if (!Bind(veh, c, root, wheels, rest, pose)) return false;
		NiVector3 position = root->m_transformWorld.translate;
		NiVector3 angles = SceneWorldAngles(root->WorldRotate());
		ThisCall<UInt32>(kAddr_SetLocationOnReference, veh, &position);
		ThisCall<UInt32>(kAddr_SetAngleOnReference, veh, angles.x, angles.y, angles.z);
		return true;
	}

	static void Store(UInt32 id, const SavedPose& pose)
	{
		if (s_poses.size() < kSavedLimit || s_poses.count(id)) s_poses[id] = pose;
	}

	bool CaptureParked(TESObjectREFR* veh)
	{
		Config* c = veh ? ProfileForForm(OneBody::ProfileFormForHull(veh->refID)) : nullptr;
		NiAVObject* root = nullptr; NiAVObject* wheels[6]; float rest[6]; SavedPose pose;
		if (!c || !Bind(veh, *c, root, wheels, rest, pose) || !Ground(veh, *c, pose)) return false;
		Store(veh->refID, pose);
		return true;
	}

	bool SettleParked(TESObjectREFR* veh, const Config& c, SettleResult* result, bool recoverDatum)
	{
		if (result) *result = SettleResult::Deferred;
		NiAVObject* root = nullptr; NiAVObject* wheels[6]; float rest[6]; SavedPose pose;
		if (!Bind(veh, c, root, wheels, rest, pose) || pose.matrix[8] < 0.80f) return false;
		const UInt32 refID = veh->refID;
		UInt8* worldObject = nullptr; NiAVObject* bodyRoot = nullptr;
		UInt8* body = HkResolveBody(veh, &worldObject, &bodyRoot);
		if (!body || !worldObject || bodyRoot != root) return false;
		hkpRigidBody* rigid = (hkpRigidBody*)body;
		if (rigid->motion.type != hkpMotion::kMotionType_KeyframedRigid) return false;
		if (!Ground(veh, c, pose, nullptr, true)) return false;
		auto rejected = s_unsupported.find(refID);
		RejectedPose request;
		request.pose = pose;
		request.recovery = recoverDatum;
		bool same = rejected != s_unsupported.end() && rejected->second.recovery == recoverDatum
			&& SameSupport(rejected->second.pose, pose);
		for (UInt32 w = 0; w < pose.count; w++) {
			request.radius[w] = PuncturedTyre::SupportRadius(wheels[w], w < 2 ? c.wheelRadF : c.wheelRadR, 0);
			if (same && fabsf(request.radius[w] - rejected->second.radius[w]) >= 0.01f) same = false;
		}
		if (same) {
			if (result) *result = SettleResult::Unchanged;
			return false;
		}
		auto unsupported = [&]() {
			if (s_unsupported.size() < kSavedLimit || rejected != s_unsupported.end())
				s_unsupported[refID] = request;
			if (result) *result = SettleResult::Unsupported;
			return false;
		};
		auto saved = s_poses.find(veh->refID);
		bool restore = saved != s_poses.end() && saved->second.signature == pose.signature
			&& saved->second.count == pose.count && saved->second.mask == pose.mask;
		if (restore) {
			for (int i = 0; i < 3; i++)
				restore &= fabsf(saved->second.position[i] - pose.position[i]) < 0.5f;
			for (int i = 0; i < 9; i++)
				restore &= fabsf(saved->second.matrix[i] - pose.matrix[i]) < 0.005f;
			for (UInt32 w = 0; w < pose.count; w++) {
				restore &= fabsf(saved->second.ground[w] - pose.ground[w]) < 0.5f;
				restore &= saved->second.travel[w] >= -Droop(c, w)
					&& saved->second.travel[w] <= (w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR);
			}
		}
		if (restore) for (UInt32 w = 0; w < pose.count; w++) {
			NiAVObject* wheel = wheels[w];
			const float* parent = &wheel->m_parent->WorldRotate().cr[0][0];
			const float* wm = &wheel->WorldRotate().cr[0][0];
			float travel = (saved->second.travel[w] - pose.travel[w])
				* wheel->m_parent->m_transformWorld.scale;
			float leanDelta = saved->second.leanZ - pose.leanZ;
			float leanX = saved->second.leanX - pose.leanX, leanY = saved->second.leanY - pose.leanY;
			NiVector3 centre = wheel->m_transformWorld.translate;
			centre.x += parent[2] * travel + pose.matrix[2] * leanDelta + pose.matrix[0] * leanX + pose.matrix[1] * leanY;
			centre.y += parent[5] * travel + pose.matrix[5] * leanDelta + pose.matrix[3] * leanX + pose.matrix[4] * leanY;
			centre.z += parent[8] * travel + pose.matrix[8] * leanDelta + pose.matrix[6] * leanX + pose.matrix[7] * leanY;
			if (!std::isfinite(centre.x) || !std::isfinite(centre.y) || !std::isfinite(centre.z)) return false;
			float radius = PuncturedTyre::SupportRadius(wheel, w < 2 ? c.wheelRadF : c.wheelRadR, 0);
			for (int side = -1; side <= 1; side++) {
				auto support = HavokBody::WheelCylinderSupportOffset(wm[1], wm[4], wm[7], radius,
					w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR, wheel->m_transformWorld.scale, float(side));
				if (!support.valid) return false;
				float ground = 0;
				if (!ProbeParkedSupport(centre.x + support.x, centre.y + support.y,
					centre.z, VehicleFilterInfo(veh, 37), &ground, veh, true)) return false;
				restore &= centre.z + support.z - ground >= (side ? 1.0f : 0) - 0.01f;
			}
		}
		NiMatrix33 targetMatrix(root->WorldRotate());
		NiVector3 position = root->m_transformWorld.translate;
		if (restore) pose = saved->second;
		else {
			float massInv = rigid->motion.bodyMassInv;
			if (massInv <= 0 && rigid->motion.savedMotion)
				massInv = rigid->motion.savedMotion->bodyMassInv;
			if (!std::isfinite(massInv) || massInv <= 0) return false;
			float mass = 1 / massInv;
			hkVector4 com;
			((bhkRigidBody*)worldObject)->GetCenterOfMassLoc(&com);
			float cx = com.x * kGameUnitsPerHavok, cy = com.y * kGameUnitsPerHavok;
			if (!(cx > -150 && cx < 150 && cy > -150 && cy < 150)) cx = cy = 0;
			float front = c.dynamicsFrontDistance, rear = c.dynamicsRearDistance;
			float half = c.dynamicsHalfTrack;
			RestingSuspension::Corner corners[4];
			for (int w = 0; w < 4; w++) {
				auto& corner = corners[w];
				corner.x = w < 2 ? front : -rear;
				float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, half,
					c.suspensionHalfTrackF, c.suspensionHalfTrackR);
				corner.y = (w & 1) ? -axleHalf : axleHalf;
				corner.ground = c.tandemRear && w >= 2
					? (pose.ground[w] + pose.ground[w + 2]) * 0.5f : pose.ground[w];
				corner.mass = RestingSuspension::CornerMass(mass, front, rear, cx, c.hkPitchTrim, w < 2);
				corner.travel = w < 2 ? c.travelF : c.travelR;
			}
			RestingSuspension::Pose solved;
			float frequency = c.rideFrequencyHz > 0.05f ? c.rideFrequencyHz : 1.8f;
			float cap = c.hkSuspCapG > 0.5f ? c.hkSuspCapG : 4;
			if (cap > 2.2f) cap = 2.2f;
			RestingSuspension::Diagnostic diagnostic;
			if (!RestingSuspension::Solve(corners, mass, cx, cy, frequency, cap, solved, &diagnostic)) {
				Log("resting: %08X unsupported %s wheel %d value %.3f range %.3f..%.3f ground %.2f/%.2f/%.2f/%.2f com %.2f/%.2f",
					refID, RestingSuspension::FailureName(diagnostic.reason), diagnostic.wheel,
					diagnostic.value, diagnostic.low, diagnostic.high,
					corners[0].ground, corners[1].ground, corners[2].ground, corners[3].ground, cx, cy);
				return unsupported();
			}
			float delta = solved.z - position.z;
			//recovery still needs every fixed support and the final wheel clearance transaction
			constexpr float kSettleCorrection = 12, kRecoveryCorrection = 64;
			float limit = recoverDatum ? kRecoveryCorrection : kSettleCorrection;
			if (!std::isfinite(delta) || fabsf(delta) > limit) {
				Log("resting: %08X datum correction %.2f exceeds %.2f", refID, delta, limit);
				return unsupported();
			}
			float target[9];
			if (!RestingSuspension::Matrix(atan2f(pose.matrix[0], pose.matrix[3]), solved, target)) return false;
			memcpy(&targetMatrix, target, sizeof(target)); position.z = solved.z;
			using namespace SuspensionContactShadow;
			NiTransform inverse;
			ThisCall<void>(kTransformInvert, &root->m_transformWorld, &inverse);
			Vec3 inversePosition = { inverse.translate.x, inverse.translate.y, inverse.translate.z };
			NiVector3 oldLift = WorldDeltaToLocal(root, { 0, 0, pose.lift });
			Vec3 centres[6], axes[6];
			float minimum = 0;
			for (UInt32 w = 0; w < pose.count; w++) {
				NiAVObject* wheel = wheels[w];
				const NiVector3& wp = wheel->m_transformWorld.translate;
				Vec3 local = TransformPoint(inversePosition, &inverse.rotate.cr[0][0], inverse.scale,
					{ wp.x, wp.y, wp.z });
				Vec3 travelAxis = Scale(DroopPerUnit(&wheel->m_parent->WorldRotate().cr[0][0],
					wheel->m_parent->m_transformWorld.scale), -1);
				Vec3 localAxis = TransformPoint({}, &inverse.rotate.cr[0][0], inverse.scale, travelAxis);
				local = Add(local, Scale(localAxis, -pose.travel[w]));
				local = Add(local, { -oldLift.x, -oldLift.y, -oldLift.z });
				Vec3 centre = TransformPoint({ position.x, position.y, position.z }, target, 1, local);
				const float* wm = &wheel->WorldRotate().cr[0][0];
				Vec3 axis = TransformPoint({}, &inverse.rotate.cr[0][0], 1, { wm[1], wm[4], wm[7] });
				axis = TransformPoint({}, target, 1, axis);
				travelAxis = TransformPoint({}, target, 1, localAxis);
				if (!Finite(centre) || !Finite(travelAxis)
					|| travelAxis.z < 0.75f || travelAxis.z > 1.05f) return false;
				float radius = PuncturedTyre::SupportRadius(wheel, w < 2 ? c.wheelRadF : c.wheelRadR, 0);
				float width = w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR;
				float up = w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
				float down = Droop(c, w);
				float travel = 0;
				bool clear = false;
				//travel changes xy on a slope: accept only a rechecked final contact point
				for (int pass = 0; pass < 6; pass++) {
					float required = -FLT_MAX;
					Vec3 moved = Add(centre, Scale(travelAxis, travel));
					for (int side = -1; side <= 1; side++) {
						auto support = HavokBody::WheelCylinderSupportOffset(axis.x, axis.y, axis.z,
							radius, width, wheel->m_transformWorld.scale, float(side));
						if (!support.valid) return false;
						float ground = 0;
						if (!ProbeParkedSupport(moved.x + support.x, moved.y + support.y,
							moved.z, VehicleFilterInfo(veh, 37), &ground, veh, true)) return false;
						float needed = (ground + (side ? 1.0f : 0) - centre.z - support.z) / travelAxis.z;
						if (needed > required) required = needed;
					}
					if (!std::isfinite(required)) return unsupported();
					float next = DrivingDynamics::Clamp(required, -down, up);
					if (pass && (required <= travel + 0.01f || travel >= up)
						&& fabsf(next - travel) < 0.05f) {
						float clearance = (travel - required) * travelAxis.z;
						if (clearance < minimum) minimum = clearance;
						clear = true; break;
					}
					travel = next;
				}
				if (!clear) return false;
				pose.travel[w] = travel;
				centres[w] = Add(centre, Scale(travelAxis, travel));
				axes[w] = axis;
			}
			//keep the mechanical equilibrium; share the driving render-only clearance cap
			if (minimum >= -0.01f) minimum = 0;
			float lift = HavokBody::WheelChassisLift(0, minimum, c.wheelPresentationCap, 0, true);
			if (minimum + lift < -0.01f) {
				Log("resting: %08X clearance needs %.2f lift, cap %.2f", refID, -minimum, lift);
				return unsupported();
			}
			if (lift > 0) for (UInt32 w = 0; w < pose.count; w++) {
				float radius = PuncturedTyre::SupportRadius(wheels[w], w < 2 ? c.wheelRadF : c.wheelRadR, 0);
				for (int side = -1; side <= 1; side++) {
					auto support = HavokBody::WheelCylinderSupportOffset(axes[w].x, axes[w].y, axes[w].z,
						radius, w < 2 ? c.wheelHalfWidthF : c.wheelHalfWidthR,
						wheels[w]->m_transformWorld.scale, float(side));
					if (!support.valid) return false;
					float ground = 0;
					if (!ProbeParkedSupport(centres[w].x + support.x, centres[w].y + support.y,
						centres[w].z + lift, VehicleFilterInfo(veh, 37), &ground, veh, true)) return false;
					if (centres[w].z + lift + support.z - ground < (side ? 1.0f : 0) - 0.01f)
						return unsupported();
				}
			}
			NiTransform solvedWorld = root->m_transformWorld, inverseSolved;
			solvedWorld.rotate = targetMatrix;
			ThisCall<void>(kTransformInvert, &solvedWorld, &inverseSolved);
			Vec3 newLift = TransformPoint({}, &inverseSolved.rotate.cr[0][0], inverseSolved.scale, { 0, 0, lift });
			pose.leanX += newLift.x - oldLift.x;
			pose.leanY += newLift.y - oldLift.y;
			pose.leanZ += newLift.z - oldLift.z;
			pose.lift = lift;
			memcpy(pose.position, &position, sizeof(pose.position));
			memcpy(pose.matrix, &targetMatrix, sizeof(pose.matrix));
		}
		NiAVObject* lean = (NiAVObject*)FindWheelNode((UInt8*)root, "##DrvLean");
		if (!lean && (fabsf(pose.leanZ) + fabsf(pose.leanX) + fabsf(pose.leanY)) > 0.001f) {
			NiAVObject* chassis = (NiAVObject*)FindWheelNode((UInt8*)root, "Bip01");
			if (!chassis || chassis->m_parent != root) return false;
			lean = (NiAVObject*)SpliceNode((UInt8*)root, "Bip01", "##DrvLean");
			if (!lean) return false;
		}
		if (lean && lean->m_parent != root) {
			Log("resting: %08X lean parent %p is not the root %p", refID, lean->m_parent, root);
			return false;
		}
		//all contacts and limits are validated before the parked owner publishes anything
		if (lean) lean->LocalTranslate() = { pose.leanX, pose.leanY, pose.leanZ };
		for (UInt32 w = 0; w < pose.count; w++)
			wheels[w]->LocalTranslate().z = rest[w] + pose.travel[w] - PuncturedTyre::CurrentDrop(wheels[w]);
		if (!restore) {
			NiVector3 angles = SceneWorldAngles(targetMatrix);
			ThisCall<UInt32>(kAddr_SetLocationOnReference, veh, &position);
			ThisCall<UInt32>(kAddr_SetAngleOnReference, veh, angles.x, angles.y, angles.z);
			root->m_transformLocal.rotate = targetMatrix;
			root->LocalTranslate() = position;
			if (root->m_parent) {
				NiTransform inverse;
				ThisCall<void>(kTransformInvert, &root->m_parent->m_transformWorld, &inverse);
				ThisCall<void>(kAddr_MatrixMultiply, &inverse.rotate,
					&root->m_transformLocal.rotate, &targetMatrix);
				auto local = SuspensionContactShadow::TransformPoint(
					{ inverse.translate.x, inverse.translate.y, inverse.translate.z },
					&inverse.rotate.cr[0][0], inverse.scale, { position.x, position.y, position.z });
				root->LocalTranslate() = NiVector3(local.x, local.y, local.z);
			}
		}
		UpdateSceneObject((UInt8*)root);
		//keyframed publication must also replace the transform the native wake will read
		hkVector4 hkPosition(position.x / kGameUnitsPerHavok,
			position.y / kGameUnitsPerHavok, position.z / kGameUnitsPerHavok, 0);
		auto rotation = HavokBody::RotationFromMatrix(&targetMatrix.cr[0][0]);
		hkQuaternion hkRotation(rotation.x, rotation.y, rotation.z, rotation.w);
		((bhkRigidBody*)worldObject)->SetPositionAndRotation(&hkPosition, &hkRotation);
		InvalidateTyreVisual(refID);
		Store(refID, pose);
		s_unsupported.erase(refID);
		if (result) *result = SettleResult::Settled;
		Log("resting: %08X %s z %.3f travel %.2f/%.2f/%.2f/%.2f/%.2f/%.2f lift %.3f",
			refID, restore ? "restored" : "solved", position.z,
			pose.travel[0], pose.travel[1], pose.travel[2], pose.travel[3], pose.travel[4], pose.travel[5], pose.lift);
		return true;
	}

	bool ReadMountPose(TESObjectREFR* veh, const Config& config, MountPose& result)
	{
		NiAVObject* root = nullptr; NiAVObject* wheels[6]; float rest[6]; SavedPose pose;
		if (!Bind(veh, config, root, wheels, rest, pose)) return false;
		result.root = root;
		result.count = pose.count;
		memcpy(result.travel, pose.travel, sizeof(result.travel));
		result.leanX = pose.leanX; result.leanY = pose.leanY; result.leanZ = pose.leanZ;
		result.lift = pose.lift;
		return true;
	}

	void Reset() { s_poses.clear(); s_unsupported.clear(); }
	void Forget(unsigned id) { s_poses.erase(id); s_unsupported.erase(id); }
	void Save(const NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DRST', 2)) return;
		ser->WriteRecord32((UInt32)s_poses.size());
		for (const auto& entry : s_poses) {
			ser->WriteRecord32(entry.first);
			ser->WriteRecordData(&entry.second, sizeof(SavedPose));
		}
	}
	void Load(const NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if ((version != 1 && version != 2) || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		UInt32 recordSize = version == 1 ? offsetof(SavedPose, leanX) : sizeof(SavedPose);
		if (count > kSavedLimit || length != 4 + count * (4 + recordSize)) return;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 old = ser->ReadRecord32(), id = 0;
			SavedPose pose;
			if (ser->ReadRecordData(&pose, recordSize) != recordSize) return;
			bool valid = (pose.count == 4 || pose.count == 6) && pose.mask < 64
				&& std::isfinite(pose.leanZ) && fabsf(pose.leanZ) <= 60;
			valid &= std::isfinite(pose.leanX) && fabsf(pose.leanX) <= 60
				&& std::isfinite(pose.leanY) && fabsf(pose.leanY) <= 60
				&& std::isfinite(pose.lift) && pose.lift >= 0 && pose.lift <= 12;
			for (float v : pose.position) valid &= std::isfinite(v);
			for (float v : pose.matrix) valid &= std::isfinite(v);
			for (float v : pose.travel) valid &= std::isfinite(v) && fabsf(v) <= 60;
			for (float v : pose.ground) valid &= std::isfinite(v);
			if (valid && ser->ResolveRefID(old, &id) && id) Store(id, pose);
		}
	}
}

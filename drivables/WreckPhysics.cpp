#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/WreckPhysics.h"
#include "drivables/CarCrush.h"
#include <cmath>
#include <cstring>

namespace Drivables::WreckPhysics
{
	constexpr UInt32 kPendingCapacity = 64;
	constexpr float kLoadTimeout = 2.0f;
	constexpr char kAssetMarker[] = "DrivablesDynamicWreck";

	struct Pending
	{
		UInt32 refID = 0;
		UInt32 baseID = 0;
		UInt32 cellID = 0;
		float elapsed = 0;
		Snapshot snapshot;
	};

	static Pending s_pending[kPendingCapacity];
	static UInt32 s_count = 0;
	static UInt32 s_generation = 0;
	static bool s_updating = false;

	static bool Finite(const float* values)
	{
		for (unsigned i = 0; i < 4; i++)
			if (!std::isfinite(values[i])) return false;
		return true;
	}

	Snapshot Capture(TESObjectREFR* vehicle)
	{
		Snapshot result;
		if (!vehicle || !vehicle->parentCell || !OneBody::IsHull(vehicle->refID)) return result;
		Config* profile = ProfileForVehicle(vehicle);
		if (!profile || !profile->oneBody || !HasCarStorage(*profile)
			|| !UsesTyreContact(*profile) || profile->hoverRigidFlight) return result;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		hkpRigidBody* body = (hkpRigidBody*)HkResolveBody(vehicle, &worldObj, &root);
		if (!body || !body->pWorld) return result;
		hkVector4 position;
		hkQuaternion rotation;
		bhkRigidBody* wrapper = (bhkRigidBody*)worldObj;
		wrapper->GetPosition(&position);
		wrapper->GetRotation(&rotation);
		memcpy(result.position, &position, sizeof(result.position));
		memcpy(result.rotation, &rotation, sizeof(result.rotation));
		memcpy(result.linear, &body->motion.linVelocity, sizeof(result.linear));
		memcpy(result.angular, &body->motion.angVelocity, sizeof(result.angular));
		float norm = rotation.x * rotation.x + rotation.y * rotation.y
			+ rotation.z * rotation.z + rotation.w * rotation.w;
		result.valid = Finite(result.position) && Finite(result.rotation)
			&& Finite(result.linear) && Finite(result.angular) && norm > 0.9f && norm < 1.1f;
		if (result.valid)
			Log("wreck physics: capture %08X pivot %.2f/%.2f/%.2f linear %.2f/%.2f/%.2f angular %.2f/%.2f/%.2f motion %u",
				vehicle->refID, position.x, position.y, position.z,
				result.linear[0], result.linear[1], result.linear[2],
				result.angular[0], result.angular[1], result.angular[2], body->motion.type);
		return result;
	}

	enum ApplyResult { kWaiting, kApplied, kRejected };

	static ApplyResult Apply(TESObjectREFR* wreck, const Snapshot& snapshot)
	{
		if (CarCrush::IsCrushed(wreck->refID) || CarCrush::IsClaiming(wreck->refID)) return kRejected;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		hkpRigidBody* body = (hkpRigidBody*)HkResolveBody(wreck, &worldObj, &root);
		if (!body || !body->pWorld) return kWaiting;
		if (!root->GetName() || strcmp(root->GetName(), kAssetMarker)
			|| body->motion.bodyMassInv <= 0
			|| body->motion.type == hkpMotion::kMotionType_FixedRigid
			|| body->motion.type == hkpMotion::kMotionType_KeyframedRigid) return kRejected;
		//the raw header accessor assumes all render buckets exist; the native getter can return null
		NiNode* dynamic = ThisCall<NiNode*>(0x5497A0, wreck->parentCell);
		if (!dynamic || !root->m_parent) return kWaiting;
		if (root->m_parent != dynamic) dynamic->AddObject(root, true);
		hkVector4 position(snapshot.position[0], snapshot.position[1], snapshot.position[2], 0);
		hkQuaternion rotation(snapshot.rotation[0], snapshot.rotation[1], snapshot.rotation[2], snapshot.rotation[3]);
		hkVector4 linear(snapshot.linear[0], snapshot.linear[1], snapshot.linear[2], 0);
		hkVector4 angular(snapshot.angular[0], snapshot.angular[1], snapshot.angular[2], 0);
		//the wrapper compensates bhkrigidbodyt's authored pivot offset in both directions
		((bhkRigidBody*)worldObj)->SetPositionAndRotation(&position, &rotation);
		body->motion.SetLinearVelocity(&linear);
		body->motion.SetAngularVelocity(&angular);
		body->UpdateMotion();
		UInt32 refID = wreck->refID;
		UInt32 motionType = body->motion.type;
		float inverseMass = body->motion.bodyMassInv;
		//notification can move the ref between cells and rebuild its collision
		root->m_collisionObject->CollisionObjTransformToTargetNode();
		Log("wreck physics: applied %08X motion %u invMass %.6f", refID, motionType, inverseMass);
		return kApplied;
	}

	void Begin(TESObjectREFR* wreck, const Snapshot& snapshot)
	{
		if (!snapshot.valid || !wreck || !wreck->baseForm || !wreck->parentCell) return;
		ApplyResult result = Apply(wreck, snapshot);
		if (result == kApplied) return;
		if (result == kRejected || s_count == kPendingCapacity) {
			Log("wreck physics: rejected %08X result %u pending %u", wreck->refID, result, s_count);
			return;
		}
		Pending& pending = s_pending[s_count++];
		pending = Pending();
		pending.refID = wreck->refID;
		pending.baseID = wreck->baseForm->refID;
		pending.cellID = wreck->parentCell->refID;
		pending.snapshot = snapshot;
		Log("wreck physics: waiting for %08X 3d", wreck->refID);
	}

	void Update(float dt)
	{
		if (s_updating || !std::isfinite(dt) || dt <= 0) return;
		s_updating = true;
		UInt32 generation = s_generation;
		for (UInt32 i = 0; i < s_count;) {
			Pending& pending = s_pending[i];
			pending.elapsed += dt;
			TESForm* form = LookupForm(pending.refID);
			TESObjectREFR* wreck = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			bool valid = wreck && !wreck->IsDeleted() && !wreck->GetDisabled() && wreck->baseForm
				&& wreck->baseForm->refID == pending.baseID && wreck->parentCell
				&& wreck->parentCell->refID == pending.cellID;
			Snapshot snapshot = pending.snapshot;
			ApplyResult result = valid && pending.elapsed < kLoadTimeout
				? Apply(wreck, snapshot) : kRejected;
			if (generation != s_generation) break;
			if (result == kWaiting) { i++; continue; }
			if (result == kRejected)
				Log("wreck physics: cancelled %08X after %.3fs", pending.refID, pending.elapsed);
			s_pending[i] = s_pending[--s_count];
		}
		s_updating = false;
	}

	void Reset()
	{
		s_count = 0;
		s_generation++;
	}
}

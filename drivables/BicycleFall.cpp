#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "drivables/SceneApi.h"
#include "drivables/BicycleFall.h"
#include "camera/RiderFirstPerson.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::BicycleFall
{
	static const char* const kBones[] = {
		"Bip01 NonAccum", "Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
		"Bip01 Neck", "Bip01 Neck1", "Bip01 Head",
		"Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand",
		"Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 R Forearm", "Bip01 R Hand",
		"Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 L Toe0",
		"Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot", "Bip01 R Toe0"
	};
	static_assert(sizeof kBones / sizeof *kBones == kPoseCapacity);
	static NiAVObject* Find(NiNode* root, unsigned index)
	{
		NiFixedString name = NiFixedString::Intern(kBones[index]);
		return root->GetObjectByName(&name);
	}
	static bool Finite(const hkVector4& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}
	bool CapturePose(Actor* actor, NiNode* ridingRoot, Pose& pose)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || root != ridingRoot) return false;
		NiAVObject* nonAccum = Find(root, 0);
		if (!nonAccum || !nonAccum->m_parent || !std::isfinite(nonAccum->m_transformWorld.scale)
			|| nonAccum->m_transformWorld.scale <= 0) return false;
		pose.root = root;
		pose.world = nonAccum->m_transformWorld;
		pose.world.scale = nonAccum->m_transformWorld.scale;
		for (unsigned i = 0; i < kPoseCapacity; ++i) {
			NiAVObject* node = Find(root, i);
			pose.present[i] = node != nullptr;
			if (!node) continue;
			pose.local[i] = node->m_transformLocal;
			//a first-person hide is the view's, the pose keeps the bone's own scale
			pose.local[i].scale = RiderFirstPerson::VisibleScale(node);
		}
		return true;
	}

	bool Capture(Actor* actor, NiNode* ridingRoot, hkpRigidBody* vehicle, Pose& pose)
	{
		if (!vehicle || !CapturePose(actor, ridingRoot, pose)) return false;
		const hkpMotion& motion = vehicle->motion;
		pose.linear = motion.linVelocity;
		pose.angular = motion.angVelocity;
		pose.centre = motion.motionState.sweptTransform.centerOfMass1;
		return Finite(pose.linear) && Finite(pose.angular) && Finite(pose.centre);
	}
	bool Restore(Actor* actor, const Pose& pose)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || root != pose.root) return false;
		NiAVObject* nonAccum = Find(root, 0);
		if (!nonAccum || !nonAccum->m_parent) return false;
		NiTransform& parent = nonAccum->m_parent->m_transformWorld;
		if (!std::isfinite(parent.scale) || parent.scale <= 0) return false;
		for (unsigned i = 1; i < kPoseCapacity; ++i) {
			NiAVObject* node = pose.present[i] ? Find(root, i) : nullptr;
			if (!node) continue;
			node->m_transformLocal = pose.local[i];
			node->m_transformLocal.scale = pose.local[i].scale;
		}
		//the ride pivot is now neutral. bake its last world pose into the native root
		//once, before PushActorAway samples the skeleton for the ragdoll.
		NiTransform inverse;
		parent.GetInverse(inverse);
		nonAccum->LocalTranslate().SetPS((inverse.rotate * pose.world.translate.PS())
			* _mm_set_ps1(inverse.scale) + inverse.translate.PS());
		NiMatrix33 rotation;
		rotation = inverse.rotate;
		rotation.MultiplyMatrices(pose.world.rotate);
		nonAccum->LocalRotate() = rotation;
		nonAccum->m_transformLocal.scale = pose.world.scale * inverse.scale;
		UpdateSceneObject((UInt8*)nonAccum);
		return true;
	}
	unsigned InheritMotion(Actor* actor, const Pose& pose)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || root != pose.root || !(actor->GetHasKnockedState() || actor->GetDead())) return 0;
		unsigned count = 0;
		for (unsigned i = 0; i < kPoseCapacity; ++i) {
			NiAVObject* node = Find(root, i);
			bhkNiCollisionObject* collision = node ? node->m_collisionObject : nullptr;
			bhkRigidBody* wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
			hkpRigidBody* body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
			if (!body || !body->IsMobile()) continue;
			const hkVector4& centre = body->motion.motionState.sweptTransform.centerOfMass1;
			if (!Finite(centre)) continue;
			float x = centre.x - pose.centre.x, y = centre.y - pose.centre.y, z = centre.z - pose.centre.z;
			hkVector4 velocity(pose.linear.x + pose.angular.y*z - pose.angular.z*y,
				pose.linear.y + pose.angular.z*x - pose.angular.x*z,
				pose.linear.z + pose.angular.x*y - pose.angular.y*x, 0);
			body->motion.SetLinearVelocity(&velocity);
			hkVector4 angular = pose.angular;
			body->motion.SetAngularVelocity(&angular);
			body->UpdateMotion();
			++count;
		}
		Log("bicycle fall: inherited native motion on %u bodies, velocity %.3f/%.3f/%.3f",
			count, pose.linear.x, pose.linear.y, pose.linear.z);
		return count;
	}
	static bool Bounds(hkpWorldObject* object, hkMotionState& motion, hkDiagonal& bounds)
	{
		if (!object || !object->cdBody.shape) return false;
		object->cdBody.shape->GetSpaceDiagonal(&motion.transform, 0, &bounds);
		return Finite(bounds.pt0) && Finite(bounds.pt1)
			&& bounds.pt1.x >= bounds.pt0.x && bounds.pt1.y >= bounds.pt0.y
			&& bounds.pt1.z >= bounds.pt0.z;
	}
	static bool Apart(const hkDiagonal& a, const hkDiagonal& b)
	{
		return a.pt1.x < b.pt0.x || b.pt1.x < a.pt0.x
			|| a.pt1.y < b.pt0.y || b.pt1.y < a.pt0.y
			|| a.pt1.z < b.pt0.z || b.pt1.z < a.pt0.z;
	}
	bool Separated(Actor* actor, hkpRigidBody* vehicle, bhkCharacterController* controller)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || !vehicle) return false;
		hkDiagonal hull;
		if (!Bounds(vehicle, vehicle->motion.motionState, hull)) return false;
		unsigned checked = 0;
		for (unsigned i = 0; i < kPoseCapacity; ++i) {
			NiAVObject* node = Find(root, i);
			bhkNiCollisionObject* collision = node ? node->m_collisionObject : nullptr;
			bhkRigidBody* wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
			hkpRigidBody* body = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
			if (!body) continue;
			hkDiagonal bounds;
			if (!Bounds(body, body->motion.motionState, bounds) || !Apart(hull, bounds)) return false;
			++checked;
		}
		//the walking capsule can still overlap after the visible ragdoll clears.
		if (controller && controller->chrPhantom && controller->chrPhantom->refObject) {
			auto phantom = (hkpShapePhantom*)controller->chrPhantom->refObject;
			hkDiagonal bounds;
			if (!Bounds(phantom, phantom->motionState, bounds) || !Apart(hull, bounds)) return false;
			++checked;
		}
		return checked != 0;
	}
}

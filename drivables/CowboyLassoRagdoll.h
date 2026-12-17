#pragma once

#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "internal/netimmerse.h"
#include "internal/RagdollSpring.h"
#include "dynamics/ContactFilter.h"
#include "CowboyLassoPolicy.h"
#include <cmath>

namespace Drivables::CowboyLasso::Ragdoll {
	inline bool DynamicBody(hkpRigidBody* body)
	{
		return body && body->pWorld
			&& (body->layerType & 0x7F) == ContactFilter::kLayerDeadBiped
			&& !(body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)
			&& std::isfinite(body->motion.bodyMassInv) && body->motion.bodyMassInv > 0
			&& body->motion.type != hkpMotion::kMotionType_FixedRigid
			&& body->motion.type != hkpMotion::kMotionType_KeyframedRigid;
	}

	inline hkpRigidBody* BodyOnBone(Actor* actor, NiFixedString& name)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		NiAVObject* node = root ? root->GetObjectByName(&name) : nullptr;
		bhkNiCollisionObject* col = node ? node->m_collisionObject : nullptr;
		bhkWorldObject* wrap = col ? col->worldObj : nullptr;
		hkpRigidBody* body = wrap ? (hkpRigidBody*)wrap->refObject : nullptr;
		return body && body->collisionType == 1 ? body : nullptr;
	}

	inline hkpRigidBody* PelvisBody(Actor* actor)
	{
		static NiFixedString name = NiFixedString::Intern("Bip01 Pelvis");
		return BodyOnBone(actor, name);
	}

	inline hkpRigidBody* FindRagdollTorso(Actor* actor)
	{
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 Spine2"),
			NiFixedString::Intern("Bip01 Spine1"),
			NiFixedString::Intern("Bip01 Spine"),
			NiFixedString::Intern("Bip01 Pelvis"),
			NiFixedString::Intern("Bip01 Neck"),
			NiFixedString::Intern("Spine2"),
			NiFixedString::Intern("Spine1"),
			NiFixedString::Intern("Spine"),
			NiFixedString::Intern("Pelvis"),
			NiFixedString::Intern("Neck"),
			NiFixedString::Intern("Bip01 NonAccum"),
			NiFixedString::Intern("NonAccum"),
		};
		for (auto& name : names) {
			hkpRigidBody* body = BodyOnBone(actor, name);
			if (DynamicBody(body)) return body;
		}
		return nullptr;
	}

	inline void ClampUpwardSpike(Actor* actor, float maxUp, float maxHoriz)
	{
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 Pelvis"),
			NiFixedString::Intern("Bip01 Spine"),
			NiFixedString::Intern("Bip01 Spine1"),
			NiFixedString::Intern("Bip01 Spine2"),
			NiFixedString::Intern("Bip01 Neck"),
			NiFixedString::Intern("Bip01 Head"),
			NiFixedString::Intern("Bip01 L UpperArm"),
			NiFixedString::Intern("Bip01 L Forearm"),
			NiFixedString::Intern("Bip01 L Hand"),
			NiFixedString::Intern("Bip01 R UpperArm"),
			NiFixedString::Intern("Bip01 R Forearm"),
			NiFixedString::Intern("Bip01 R Hand"),
			NiFixedString::Intern("Bip01 L Thigh"),
			NiFixedString::Intern("Bip01 L Calf"),
			NiFixedString::Intern("Bip01 L Foot"),
			NiFixedString::Intern("Bip01 R Thigh"),
			NiFixedString::Intern("Bip01 R Calf"),
			NiFixedString::Intern("Bip01 R Foot"),
		};
		for (auto& name : names) {
			hkpRigidBody* rb = BodyOnBone(actor, name);
			if (!DynamicBody(rb) || !RagdollSpring::WritableWorld(rb)) continue;
			hkVector4 v = rb->motion.linVelocity;
			if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) continue;
			bool changed = false;
			//leave falling velocity untouched
			if (v.z > maxUp) {
				v.z = maxUp;
				changed = true;
			}
			float hspd = std::sqrt(v.x * v.x + v.y * v.y);
			if (hspd > maxHoriz && hspd > 0.001f) {
				float s = maxHoriz / hspd;
				v.x *= s;
				v.y *= s;
				changed = true;
			}
			if (changed) {
				v.w = 0;
				rb->motion.SetLinearVelocity(&v);
				rb->UpdateMotion();
			}
		}
	}

	inline void ApplyReelingAssist(Actor* actor, hkpRigidBody* torso,
		float toX, float toY, float targetSpeed, float dt,
		bool tapKick, bool grounded, float uphillRise)
	{
		if (!actor || !DynamicBody(torso)) return;
		hkVector4 vel = torso->motion.linVelocity;
		if (!std::isfinite(vel.x) || !std::isfinite(vel.y)) return;
		float vToward = vel.x * toX + vel.y * toY;
		float deficit = targetSpeed - vToward;
		if (deficit <= 0.15f) return;
		float dv = tapKick
			? CowboyLassoPolicy::Clamp(deficit, 0.0f, 3.1f)
			: CowboyLassoPolicy::Clamp(deficit * CowboyLassoPolicy::Clamp(dt * 15.0f, 0.10f, 0.52f), 0.0f, 1.65f);
		//a small lift clears curbs when grounded and stalled
		float liftDv = (grounded && vToward < 0.8f) ? (uphillRise > 4.0f ? 0.42f : 0.25f) : 0.0f;
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 Spine1"),
			NiFixedString::Intern("Bip01 Pelvis"),
			NiFixedString::Intern("Bip01 Spine"),
			NiFixedString::Intern("Bip01 L Thigh"),
			NiFixedString::Intern("Bip01 R Thigh"),
		};
		bool hitTorso = false;
		auto pushBone = [&](hkpRigidBody* rb) {
			if (!DynamicBody(rb) || !RagdollSpring::WritableWorld(rb)) return;
			float invMass = rb->motion.bodyMassInv;
			if (!std::isfinite(invMass) || invMass <= 1e-4f) return;
			float mass = CowboyLassoPolicy::Clamp(1.0f / invMass, 0.5f, 60.0f);
			hkVector4 imp = {toX * dv * mass, toY * dv * mass, liftDv * mass, 0};
			RagdollSpring::ApplyImpulse(rb, imp);
		};
		for (auto& name : names) {
			hkpRigidBody* rb = BodyOnBone(actor, name);
			if (!rb) continue;
			if (rb == torso) hitTorso = true;
			pushBone(rb);
		}
		if (!hitTorso) pushBone(torso);
	}
}

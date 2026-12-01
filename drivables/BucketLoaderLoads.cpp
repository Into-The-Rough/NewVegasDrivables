#ifndef BUCKET_LOADER_LOADS_TEST
#include "internal/prefix.h"
#include "BucketLoaderProbe.h"
#include "BucketLoaderCollision.h"
#include "CarCrush.h"
#include "CarCrushCollisionMesh.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"
#endif
#include "BucketLoaderLoads.h"
#include <cmath>
#include <cstring>
#include <cstdio>

namespace Drivables::BucketLoaderLoads
{
	constexpr unsigned kParts = 64, kRemembered = 32;
	struct Ready { UInt32 id = 0; std::uintptr_t ref = 0, root = 0; };
	static Ready s_ready[kRemembered];
	static unsigned s_next, s_generation;
	static bool s_busy;
	struct Part {
		NiAVObject* node = nullptr;
		bhkRigidBody* wrapper = nullptr;
		hkpRigidBody* body = nullptr;
		hkpShape* shape = nullptr;
		hkpRigidBody* donor = nullptr;
	};
	static bool Dynamic(const hkpMotion& motion)
	{
		return (motion.type == hkpMotion::kMotionType_Dynamic || motion.type == hkpMotion::kMotionType_Sphere
			|| motion.type == hkpMotion::kMotionType_Box || motion.type == hkpMotion::kMotionType_ThinBox)
			&& std::isfinite(motion.bodyMassInv) && motion.bodyMassInv > 0;
	}
	bool Supports(TESObjectREFR* ref) { return CarCrush::Loadable(ref); }
	bool Prepared(TESObjectREFR* ref)
	{
		if (!ref) return false;
		for (const auto& ready : s_ready) if (ready.id == ref->refID)
			return ready.ref == (std::uintptr_t)ref && ready.root == (std::uintptr_t)ref->GetRefNiNode();
		return false;
	}
	void Reset() { ++s_generation; for (auto& ready : s_ready) ready = {}; s_next = 0; }
	static TESObjectREFR* Resolve(UInt32 id)
	{
		auto form = LookupForm(id);
		auto ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return Supports(ref) ? ref : nullptr;
	}
	static NiNode* Clone(const char* path, const char* marker)
	{
		auto loader = ModelLoader::GetSingleton();
		if (!loader) return nullptr;
		auto source = loader->LoadModel(path, 0, true, false, false);
		NiNode* result = nullptr;
		if (source && source->GetName() && !std::strcmp(source->GetName(), marker)) {
			auto clone = source->Clone();
			if (clone) NiReplaceObject(&result, clone->GetNiNode());
		}
		//balance model-cache usage after the independent clone has retained its native objects
		ThisCall(0x45A5E0, loader, path);
		return result;
	}
	bool Wake(const BucketLoaderProbe::WakeTarget& target)
	{
		if (s_busy) return false;
		s_busy = true;
		NiNode* model = nullptr;
		struct Guard { NiNode*& model; ~Guard() { NiReleaseObject(model); s_busy = false; } } guard{model};
		const unsigned generation = s_generation;
		auto ref = Resolve(target.id);
		if (!ref || (std::uintptr_t)ref != target.reference || RideVehicleRidden(target.id)) return false;
		auto root = ref->GetRefNiNode();
		if (!root) return false;
		const char* path = nullptr; const char* marker = nullptr;
		auto asset = CarCrush::ReleaseForLoading(target.id, &path, &marker);
		if (!asset || asset->bodies.empty() || asset->bodies.size() > kParts || !path || !marker) return false;
		auto currentRef = [&]() {
			if (generation != s_generation) return false;
			auto fresh = Resolve(target.id);
			return fresh == ref && fresh->GetRefNiNode() == root && !RideVehicleRidden(target.id);
		};
		if (!currentRef()) return false;
		unsigned count = 0;
		if (!CarCrushCollisionMesh::CountBodies(root, count) || count != asset->bodies.size()) return false;
		Part parts[kParts];
		bool found = false, needsModel = false, mobile = true;
		for (unsigned i = 0; i < count; ++i) {
			auto& part = parts[i];
			part.node = CarCrushCollisionMesh::Find(root, asset->bodies[i]);
			auto collision = part.node ? part.node->m_collisionObject : nullptr;
			part.wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
			part.body = part.wrapper ? (hkpRigidBody*)part.wrapper->refObject : nullptr;
			auto body = part.body;
			if (!body || body->collisionType != 1 || !body->cdBody.shape || !body->cdBody.shape->shape
				|| !body->pWorld || body->pWorld->criticalOperationsLockCount || collision->linkedNode != part.node) return false;
			for (unsigned j = 0; j < i; ++j) if (parts[j].body == body) return false;
			part.shape = body->cdBody.shape;
			if ((std::uintptr_t)body == target.body && (std::uintptr_t)part.shape == target.shape) found = true;
			if (Dynamic(body->motion)) continue;
			mobile = false;
			if (body->motion.type != hkpMotion::kMotionType_FixedRigid && body->motion.type != hkpMotion::kMotionType_KeyframedRigid) return false;
			if (!body->motion.savedMotion) {
				if (!std::isfinite(part.node->m_transformWorld.scale) || std::fabs(part.node->m_transformWorld.scale - 1) > .001f) return false;
				needsModel = true;
			} else if (!Dynamic(*body->motion.savedMotion)) return false;
		}
		if (!found) return false;
		auto current = [&](unsigned i) {
			if (!currentRef()) return false;
			const auto& part = parts[i];
			auto node = CarCrushCollisionMesh::Find(root, asset->bodies[i]);
			auto collision = node ? node->m_collisionObject : nullptr;
			if (node != part.node || !collision || collision->worldObj != part.wrapper || part.wrapper->refObject != part.body) return false;
			return part.body->pWorld && !part.body->pWorld->criticalOperationsLockCount && part.body->cdBody.shape == part.shape;
		};
		if (needsModel) {
			model = Clone(path, marker);
			if (!model || !currentRef()) return false;
			for (unsigned i = 0; i < count; ++i) {
				if (!current(i)) return false;
				if (Dynamic(parts[i].body->motion) || parts[i].body->motion.savedMotion) continue;
				char name[32]; sprintf_s(name, "DrvLoadBody%02u", i);
				auto key = NiFixedString::Intern(name);
				auto node = model->GetObjectByName(&key);
				auto collision = node ? node->m_collisionObject : nullptr;
				auto wrapper = collision && collision->worldObj ? collision->worldObj->GetRigidBody() : nullptr;
				auto donor = wrapper ? (hkpRigidBody*)wrapper->refObject : nullptr;
				if (!donor || donor->pWorld || !donor->cdBody.shape || !donor->cdBody.shape->shape
					|| !donor->motion.savedMotion || !Dynamic(*donor->motion.savedMotion)) return false;
				parts[i].donor = donor;
			}
		}
		if (OneBody::IsHull(target.id) && !mobile) {
			if (!OneBody::WakeHull(target.id, 0) || !currentRef()) return false;
		}
		for (unsigned i = 0; i < count; ++i) {
			if (!current(i)) return false;
			auto& part = parts[i];
			if (Dynamic(part.body->motion)) continue;
			if (part.donor) {
				//native setstoredmotion retains a private clone's heap motion; fixed motion derives from keyframed
				((hkpKeyframedRigidMotion*)&part.body->motion)->SetStoredMotion(part.donor->motion.savedMotion);
				if (!current(i)) return false;
				//0xcb4230 restores collision quality separately from the retained motion pointer
				part.body->motion.savedQualityType = part.donor->motion.savedQualityType;
				part.shape = part.donor->cdBody.shape;
				if (!BucketLoaderCollision::Replace(part.body, part.shape->shape) || !current(i)) return false;
			}
			part.node->m_collisionObject->SetMotionType(hkpMotion::kMotionType_Dynamic, part.wrapper, true);
			if (!current(i) || !Dynamic(part.body->motion)) return false;
			part.body->layerType = LAYER_CLUTTER;
			part.wrapper->UpdateCollisionFilter();
			if (!current(i)) return false;
		}
		for (unsigned i = 0; i < count; ++i) if (!current(i) || !Dynamic(parts[i].body->motion)) return false;
		unsigned finalCount = 0;
		if (!CarCrushCollisionMesh::CountBodies(root, finalCount) || finalCount != count) return false;
		if (!Prepared(ref)) {
			s_ready[s_next++ % kRemembered] = { target.id, (std::uintptr_t)ref, (std::uintptr_t)root };
			Log("loader load: %08X enabled %u native bodies, converted static collision %u", target.id, count, needsModel ? 1u : 0u);
		}
		return true;
	}
}

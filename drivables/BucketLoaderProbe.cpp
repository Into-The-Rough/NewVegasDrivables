#ifndef BUCKET_LOADER_PROBE_TEST
#include "nvse/GameObjects.h"
#include "FlightQuery.h"
#include "HavokBodyApi.h"
#include "OneBody.h"
#include "SceneApi.h"
#include "BucketLoaderLoads.h"
#endif
#include "BucketLoaderProbe.h"
#include <cmath>
#include <cfloat>
#include <cstddef>

namespace Drivables::BucketLoaderProbe
{
	constexpr unsigned kMaxContacts = 512;
	constexpr unsigned kEntityCollision = 1;
	struct Collector
	{
		const void* const* vtbl;
		float earlyOut = FLT_MAX;
		const hkCdBody* self = nullptr;
		const hkpRigidBody* const* own = nullptr;
		const hkTransform* at = nullptr;
		const hkTransform* before = nullptr;
		const hkTransform* after = nullptr;
		float margin = 0;
		UInt16 group = 0;
		bool start = false, blocked = false;
		unsigned hits = 0;
		Collector* cast = nullptr;
		WakeList* wake = nullptr;
	};
#ifndef BUCKET_LOADER_PROBE_TEST
	static_assert(offsetof(Collector, earlyOut) == 4);
#endif

	static void __fastcall Destroy(void*, void*, UInt32) {}
	static void __fastcall Reset(void*, void*) {}

	static bool Dynamic(unsigned motion)
	{
		return motion == hkpMotion::kMotionType_Dynamic || motion == hkpMotion::kMotionType_Sphere
			|| motion == hkpMotion::kMotionType_Box || motion == hkpMotion::kMotionType_ThinBox;
	}

	static bool Restorable(const hkpRigidBody* body)
	{
		if (body->motion.type != hkpMotion::kMotionType_KeyframedRigid
			&& body->motion.type != hkpMotion::kMotionType_FixedRigid) return false;
		auto saved = body->motion.savedMotion;
		return saved && Dynamic(saved->type) && std::isfinite(saved->bodyMassInv) && saved->bodyMassInv > 0;
	}

	static bool Collect(WakeList* list, const hkpRigidBody* body)
	{
		if (!list) return false;
		auto ref = body->cdBody.GetParentRef();
		if (!ref || ref->IsActor() || ref->IsDeleted() || ref->GetDisabled()) return false;
		bool load = BucketLoaderLoads::Supports(ref);
		if (Dynamic(body->motion.type) && (!load || BucketLoaderLoads::Prepared(ref))) return false;
		if (!Restorable(body) && !load) return false;
		for (unsigned i = 0; i < list->count; ++i)
			if (list->targets[i].id == ref->refID && (load || list->targets[i].body == (std::uintptr_t)body)) return true;
		if (list->count == 16) return false;
		list->targets[list->count++] = { ref->refID, (std::uintptr_t)ref,
			(std::uintptr_t)body, (std::uintptr_t)body->cdBody.shape, load };
		return true;
	}

	bool Wake(const WakeTarget& target)
	{
		if (target.load) return BucketLoaderLoads::Wake(target);
		auto resolve = [&](TESObjectREFR*& ref, NiAVObject*& root, UInt8*& wrapper) -> hkpRigidBody* {
			auto body = (hkpRigidBody*)HkResolveBodyByID(target.id, &wrapper, &root, &ref);
			if (!body || !ref || (std::uintptr_t)body != target.body || (std::uintptr_t)ref != target.reference
				|| ref->IsActor() || ref->IsDeleted() || ref->GetDisabled() || !root || !root->m_collisionObject
				|| !wrapper || !body->pWorld || body->pWorld->criticalOperationsLockCount
				|| (std::uintptr_t)body->cdBody.shape != target.shape) return nullptr;
			return body;
		};
		TESObjectREFR* ref = nullptr; NiAVObject* root = nullptr; UInt8* wrapper = nullptr;
		auto body = resolve(ref, root, wrapper);
		if (!body) return false;
		if (Dynamic(body->motion.type)) return true;
		if (!Restorable(body)) return false;
		if (OneBody::IsHull(target.id)) {
			if (!OneBody::WakeHull(target.id, 0)) return false;
		} else {
			//run after all casts: changing motion inside a havok collector can invalidate the query
			root->m_collisionObject->SetMotionType(hkpMotion::kMotionType_Dynamic, (bhkRigidBody*)wrapper, true);
		}
		body = resolve(ref, root, wrapper);
		return body && Dynamic(body->motion.type) && body->motion.bodyMassInv > 0;
	}

	static void Block(Collector* collector)
	{
		collector->blocked = true;
		collector->earlyOut = 0;
		if (collector->cast) collector->cast->earlyOut = 0;
	}

	static void __fastcall Hit(Collector* collector, void*, const FlightQuery::HkCdPointView& point)
	{
		if (collector->blocked) return;
		if (++collector->hits > kMaxContacts) { Block(collector); return; }
		if (!std::isfinite(point.fraction) || !std::isfinite(point.normal[0])
			|| !std::isfinite(point.normal[1]) || !std::isfinite(point.normal[2])) {
			Block(collector);
			return;
		}
		auto a = point.cdBodyA ? ((const hkCdBody*)point.cdBodyA)->GetRoot() : nullptr;
		auto b = point.cdBodyB ? ((const hkCdBody*)point.cdBodyB)->GetRoot() : nullptr;
		const bool oursA = a == collector->self, oursB = b == collector->self;
		if (oursA == oursB || !a || !b) { Block(collector); return; }
		auto other = (const hkpCollidableHeader*)(oursA ? b : a);
		if (collector->group && (other->filterInfo >> 16) == collector->group) return;
		for (unsigned i = 0; i < 4; ++i)
			if (collector->own[i] && other == (const hkpCollidableHeader*)&collector->own[i]->cdBody) return;
		if (other->collisionType == kEntityCollision) {
			auto body = (const hkpRigidBody*)((const UInt8*)other + other->ownerOffset);
			const unsigned motion = body->motion.type;
			const unsigned layer = other->filterInfo & 0x7F;
			if (layer != LAYER_BIPED && (Collect(collector->wake, body) || Dynamic(motion))) return;
		}
		float local[3] = {}, moved[3] = {}, separating = 0;
		for (unsigned axis = 0; axis < 3; ++axis)
			for (unsigned row = 0; row < 3; ++row)
				local[axis] += collector->at->rotation.cr[axis][row]
					* (point.pos[row] - (&collector->at->translation.x)[row]);
		for (unsigned row = 0; row < 3; ++row) {
			moved[row] = (&collector->after->translation.x)[row] - (&collector->before->translation.x)[row];
			for (unsigned axis = 0; axis < 3; ++axis)
				moved[row] += (collector->after->rotation.cr[axis][row]
					- collector->before->rotation.cr[axis][row]) * local[axis];
			separating += point.normal[row] * moved[row] * (oursA ? 1.f : -1.f);
		}
		if (!std::isfinite(separating)) { Block(collector); return; }
		if (collector->start) {
			if (point.fraction >= -.01f && point.fraction + separating >= collector->margin - .01f) return;
			if (separating > .001f && (point.fraction <= .01f || separating > collector->margin)) return;
		} else {
			if (point.fraction < 0 || point.fraction > 1) { Block(collector); return; }
			if (point.fraction <= .001f && separating > .001f) return;
		}
		Block(collector);
	}

	static const void* const s_vtbl[] = { (const void*)Destroy, (const void*)Hit, (const void*)Reset };

	bool Clear(hkpRigidBody* body, const hkTransform& target, float arcMargin,
		const hkpRigidBody* const ownBodies[4], WakeList* wake)
	{
		if (!body || !body->pWorld || !body->cdBody.shape || body->pWorld->criticalOperationsLockCount
			|| !(FlightQuery::Capabilities() & FlightQuery::kCapExactCast)
			|| !std::isfinite(arcMargin) || arcMargin < 0 || arcMargin > 2) return false;
		hkTransform before = body->motion.motionState.transform;
		hkTransform identity = {};
		identity.rotation.cr[0][0] = identity.rotation.cr[1][1] = identity.rotation.cr[2][2] = 1;
		hkDiagonal bounds;
		body->cdBody.shape->GetSpaceDiagonal(&identity, 0, &bounds);
		float angularReach2 = 0, translation2 = 0;
		for (unsigned row = 0; row < 3; ++row) {
			float reach = 0;
			float distance = (&target.translation.x)[row] - (&before.translation.x)[row];
			if (!std::isfinite(distance)) return false;
			translation2 += distance * distance;
			for (unsigned axis = 0; axis < 3; ++axis) {
				float lo = (&bounds.pt0.x)[axis], hi = (&bounds.pt1.x)[axis];
				float delta = target.rotation.cr[axis][row] - before.rotation.cr[axis][row];
				if (!std::isfinite(lo) || !std::isfinite(hi) || hi <= lo || !std::isfinite(delta)) return false;
				reach += std::fabs(delta) * std::fmax(std::fabs(lo), std::fabs(hi));
			}
			angularReach2 += reach * reach;
		}
		if (angularReach2 + translation2 < 1.e-10f) return true;
		float angularReach = std::sqrt(angularReach2);
		if (!std::isfinite(angularReach) || angularReach > 2 || translation2 > 4) return false;
		//0xcfaed0 expands both the broadphase bounds and start-contact tolerance.
		//borrow the real hollow shape; a box across the entire boom falsely hits the ground.
		for (unsigned pass = 0; pass < 2; ++pass) {
			hkTransform transform = pass ? target : before;
			FlightQuery::HkLinearCastInput input = {};
			input.to[0] = target.translation.x;
			input.to[1] = target.translation.y;
			input.to[2] = target.translation.z;
			if (pass || translation2 < 1.e-8f) input.to[2] += .001f;
			input.maxExtraPenetration = FLT_EPSILON;
			input.startPointTolerance = pass ? FLT_EPSILON : angularReach + arcMargin;
			Collector cast = {}, start = {};
			cast.vtbl = start.vtbl = s_vtbl;
			cast.own = start.own = ownBodies;
			cast.wake = start.wake = wake;
			cast.group = start.group = body->group;
			cast.at = start.at = &transform;
			cast.before = start.before = &before;
			cast.after = start.after = &target;
			start.margin = pass || angularReach < 1.e-6f ? 0 : arcMargin;
			start.start = true;
			start.cast = &cast;
			alignas(16) UInt8 collidable[0x50] = {};
			ThisCall<void>(0xCD2D80, collidable, body->cdBody.shape, &transform, (char)0);
			((hkpCollidableHeader*)collidable)->filterInfo = ((hkpCollidableHeader*)&body->cdBody)->filterInfo;
			cast.self = start.self = (const hkCdBody*)collidable;
			ThisCall<void>(0xC92430, body->pWorld, collidable, &input, &cast, &start);
			if (cast.blocked || start.blocked) return false;
		}
		return true;
	}
}

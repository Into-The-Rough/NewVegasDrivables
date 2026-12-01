#include "internal/prefix.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/CarCrush.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/OneBody.h"
#include "drivables/SceneApi.h"
#include "drivables/TyreContactPartners.h"
#include "internal/havok.h"
#include "internal/HavokContactEvent.h"
#include <algorithm>
#include <cmath>

namespace Drivables::TyreContactPartners
{
	constexpr unsigned kMaxPartners = 32;
	constexpr float kRange = 2000.0f;
	//list child keys: 0 chassis, 1-4 tyres, 5-8 the same tyres at full bump
	constexpr UInt32 kTyres = 4;
	//a full-bump tyre bears within 45 degrees of its suspension axis or of world up, the springs ride steeper faces
	constexpr float kBumpFaceCos = 0.7071f;
	static void* volatile s_partners[kMaxPartners];
	static void* volatile s_shape = nullptr;

	static void Store(void* const* bodies, unsigned count)
	{
		for (unsigned i = 0; i < kMaxPartners; ++i)
			InterlockedExchangePointer((PVOID volatile*)&s_partners[i], i < count ? bodies[i] : nullptr);
	}

	static bool Near(TESObjectREFR* ref, TESObjectREFR* vehicle)
	{
		float dx = ref->position.x - vehicle->position.x, dy = ref->position.y - vehicle->position.y;
		return dx * dx + dy * dy <= kRange * kRange;
	}

	static void Add(UInt32 id, TESObjectREFR* vehicle, void** bodies, unsigned& count)
	{
		if (count == kMaxPartners || !id || id == vehicle->refID) return;
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return;
		auto ref = (TESObjectREFR*)form;
		if (!ref->parentCell || !Near(ref, vehicle)) return;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		void* body = HkResolveBody(ref, &worldObj, &root);
		if (!body) return;
		for (unsigned i = 0; i < count; ++i) if (bodies[i] == body) return;
		bodies[count++] = body;
	}

	void Publish(TESObjectREFR* vehicle, const Config& config)
	{
		if (!vehicle || !config.monsterTruck) { Clear(); return; }
		UInt8* ownWorldObj = nullptr;
		NiAVObject* ownRoot = nullptr;
		UInt8* own = HkResolveBody(vehicle, &ownWorldObj, &ownRoot);
		InterlockedExchangePointer((PVOID volatile*)&s_shape, own ? *(void**)(own + 0x10) : nullptr);
		void* bodies[kMaxPartners];
		unsigned count = 0;
		UInt32 ids[64];
		unsigned bound = CarCrush::CopyBound(ids, _countof(ids));
		for (unsigned i = 0; i < bound; ++i) Add(ids[i], vehicle, bodies, count);
		for (UInt32 after = 0;;) {
			UInt32 hulls = OneBody::CopyHullRefsAfter(after, ids, _countof(ids));
			if (!hulls) break;
			after = ids[hulls - 1];
			for (UInt32 i = 0; i < hulls; ++i) Add(ids[i], vehicle, bodies, count);
		}
		Store(bodies, count);
	}

	void Clear()
	{
		InterlockedExchangePointer((PVOID volatile*)&s_shape, nullptr);
		Store(nullptr, 0);
	}

	bool Accepts(const void* body)
	{
		if (!body) return false;
		for (unsigned i = 0; i < kMaxPartners; ++i)
			if (s_partners[i] == body) return true;
		return false;
	}

	//leaf cdbodies chain to the root through +0x0C, the node under the root carries the list child key
	static UInt32 LeafKey(const void* leafCdBody)
	{
		auto node = (const UInt8*)leafCdBody;
		if (!node) return 0;
		auto parent = *(const UInt8* const*)(node + 0x0C);
		if (!parent) return 0;
		while (auto grand = *(const UInt8* const*)(parent + 0x0C)) { node = parent; parent = grand; }
		return *(const UInt32*)(node + 0x04);
	}

	//a cast that sweeps the monster's own list shape skips its full-bump tyres and its tyres against non-vehicles
	bool Ignores(const void* castShape, const void* leafCdBody, const void* otherBody)
	{
		if (!castShape || castShape != s_shape) return false;
		UInt32 key = LeafKey(leafCdBody);
		return key > kTyres || (key && !Accepts(otherBody));
	}

	bool TyreKey(const void* leafCdBody)
	{
		return LeafKey(leafCdBody) != 0;
	}

	//tyres meet vehicles, full-bump tyres meet the fixed world the springs stand on
	bool Meets(const void* leafCdBody, const void* ours, const void* otherBody, bool fixed, const void* contactPoint)
	{
		UInt32 key = LeafKey(leafCdBody);
		if (key <= kTyres) return Accepts(otherBody);
		auto point = (const HavokContact::Point*)contactPoint;
		if (!fixed || !point || !ours) return false;
		const float* up = ((const hkpRigidBody*)ours)->motion.motionState.transform.rotation.cr[2];
		float axis = std::fabs(point->normal[0] * up[0] + point->normal[1] * up[1] + point->normal[2] * up[2]);
		float world = std::fabs(point->normal[2]);
		return std::isfinite(axis) && std::isfinite(world) && (std::max)(axis, world) >= kBumpFaceCos;
	}
}

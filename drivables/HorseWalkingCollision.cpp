#include "nvse/GameAPI.h"
#include "VehicleProfiles.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "CoreState.h"
#include "HorseWalkingCollision.h"
#include "MountProxyPair.h"
#include "Log.h"
#include <atomic>
#include <cstring>

namespace Drivables::HorseWalkingCollision
{
	constexpr unsigned kPlayerRefID = 0x14;
	constexpr unsigned kLayerMask = 0x7F;
	constexpr unsigned kNoCollision = hkpWorldObject::kFilterFlag_NoCollision << 8;
	constexpr unsigned kRigidBody = 1, kPhantom = 2;
	constexpr unsigned kMaxBases = 32;
	static unsigned s_bases[kMaxBases]{};
	static unsigned s_baseCount = 0;
	static bool s_ready = false;
	static std::atomic<unsigned> s_allowed{0}, s_mounted{0};

	using BodyFilter = UInt8*(__thiscall*)(void*, UInt8*, const hkCdBody*, const hkCdBody*);
	using ShapeFilter = UInt8*(__thiscall*)(void*, UInt8*, const void*,
		const hkCdBody*, const hkCdBody*, const void*, UInt32);
	using ShapePairFilter = UInt8*(__thiscall*)(void*, UInt8*, const void*,
		const hkCdBody*, const hkCdBody*, const void*, const void*, UInt32, UInt32);
	static BodyFilter s_bodyOriginal;
	static ShapeFilter s_shapeOriginal;
	static ShapePairFilter s_pairOriginal;

	static std::atomic<unsigned> s_approachHorse{0};

	unsigned ApproachHorse()
	{
		return s_approachHorse.load(std::memory_order_relaxed);
	}

	void SetApproachHorse(unsigned refID)
	{
		s_approachHorse.store(refID, std::memory_order_relaxed);
	}

	static unsigned PlayerContactHorse(const hkCdBody* a, const hkCdBody* b)
	{
		if (!s_baseCount || !a || !b) return 0;
		auto* first = (const hkpCollidableHeader*)a->GetRoot();
		auto* second = (const hkpCollidableHeader*)b->GetRoot();
		if ((first->filterInfo & kLayerMask) == LAYER_BIPED) {
			auto* swap = first; first = second; second = swap;
		}
		if ((first->filterInfo & kLayerMask) != LAYER_CHARCONTROLLER
			|| (second->filterInfo & kLayerMask) != LAYER_BIPED
			|| first->collisionType != kPhantom || second->collisionType != kRigidBody)
			return 0;
		unsigned firstGroup = first->filterInfo >> 16, secondGroup = second->filterInfo >> 16;
		if (!firstGroup || !secondGroup || firstGroup == secondGroup
			|| ((first->filterInfo | second->filterInfo) & kNoCollision)) return 0;
		TESObjectREFR* player = first->GetParentRef();
		if (!player || player->refID != kPlayerRefID) return 0;
		TESObjectREFR* horse = second->GetParentRef();
		if (!horse || !horse->baseForm) return 0;
		unsigned base = horse->baseForm->refID;
		for (unsigned i = 0; i < s_baseCount; ++i)
			if (s_bases[i] == base) return horse->refID;
		return 0;
	}

	static UInt8* AllowWalking(UInt8* result, const hkCdBody* a, const hkCdBody* b)
	{
		unsigned approach = ApproachHorse();
		if (!result || (*result && !approach)) return result;
		unsigned horse = PlayerContactHorse(a, b);
		if (!horse) return result;
		if (horse == approach) *result = 0;
		else if (!*result && !MountProxyPair::VehicleForRider(kPlayerRefID)) {
			*result = 1;
			s_allowed.fetch_add(1, std::memory_order_relaxed);
		}
		return result;
	}

	static UInt8* __fastcall FilterBodies(void* filter, void*, UInt8* out,
		const hkCdBody* a, const hkCdBody* b)
	{
		return AllowWalking(s_bodyOriginal(filter, out, a, b), a, b);
	}

	static UInt8* __fastcall FilterShape(void* filter, void*, UInt8* out,
		const void* input, const hkCdBody* a, const hkCdBody* b,
		const void* container, UInt32 key)
	{
		return AllowWalking(s_shapeOriginal(filter, out, input, a, b, container, key), a, b);
	}

	static UInt8* __fastcall FilterShapePair(void* filter, void*, UInt8* out,
		const void* input, const hkCdBody* a, const hkCdBody* b,
		const void* firstContainer, const void* secondContainer, UInt32 firstKey, UInt32 secondKey)
	{
		return AllowWalking(s_pairOriginal(filter, out, input, a, b,
			firstContainer, secondContainer, firstKey, secondKey), a, b);
	}

	bool IgnoreMountedPair(const hkCdBody* a, const hkCdBody* b)
	{
		if (!s_ready) return false;
		unsigned horse = PlayerContactHorse(a, b);
		if (!horse || (horse != ApproachHorse() && !MountProxyPair::VehicleForRider(kPlayerRefID))) return false;
		//pairs admitted on foot may still be cached after mounting
		s_mounted.fetch_add(1, std::memory_order_relaxed);
		return true;
	}

	void Dump()
	{
		Log("horse walk: ready %u bases %u allowed %u mounted-rejected %u",
			s_ready, s_baseCount, s_allowed.load(std::memory_order_relaxed),
			s_mounted.load(std::memory_order_relaxed));
	}

	void InitHooks()
	{
		if (s_ready) return;
		s_baseCount = 0;
		//freeze configured horse identities before physics workers can enter the hooks
		for (const auto& entry : VehicleProfiles::Entries()) {
			if (!entry.cfg.livingMount) continue;
			TESForm* base = LookupForm(entry.formID);
			if (!base || base->typeID != kFormType_TESCreature) continue;
			const char* path = ((TESCreature*)base)->model.GetModelPath();
			if (!path || _stricmp(path, "Drivables\\HAP_Horse\\skeleton.nif")) continue;
			if (s_baseCount == kMaxBases) {
				Log("horse walk: too many horse bases, filters not installed");
				s_baseCount = 0;
				return;
			}
			s_bases[s_baseCount++] = entry.formID;
		}
		if (!s_baseCount) { Dump(); return; }
		constexpr UInt32 kBodySlot = 0x10C3C10, kShapeSlot = 0x10C3BFC, kPairSlot = 0x10C3BF8;
		//leave foreign vtable owners untouched; install the overloads together
		if (*(UInt32*)kBodySlot != 0xC84880 || *(UInt32*)kShapeSlot != 0xC848B0
			|| *(UInt32*)kPairSlot != 0xC84960) {
			Log("horse walk: foreign collision filter, filters not installed");
			return;
		}
		s_bodyOriginal = *(BodyFilter*)kBodySlot;
		s_shapeOriginal = *(ShapeFilter*)kShapeSlot;
		s_pairOriginal = *(ShapePairFilter*)kPairSlot;
		SafeWrite32(kBodySlot, (UInt32)FilterBodies);
		SafeWrite32(kShapeSlot, (UInt32)FilterShape);
		SafeWrite32(kPairSlot, (UInt32)FilterShapePair);
		s_ready = true;
		Dump();
	}
}

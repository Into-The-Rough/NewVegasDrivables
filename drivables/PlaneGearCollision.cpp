#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/Log.h"
#include "drivables/PlaneGearCollision.h"

#include <cmath>

//an aircraft's hull stops at the wing roots because a convex hull cannot follow gear that
//retracts, which leaves the wheels and legs walk-through. this stands a static-layer proxy
//in their place while the aircraft is parked with the gear down, so the flight model never
//meets it and a gear-up landing keeps its belly contact.
//
//Want only records, because it is called while the hull registry is being walked and
//placing or deleting a reference can reenter it. Service does the engine work afterwards

namespace Drivables::PlaneGearCollision
{
	constexpr unsigned kSlots = 4;
	constexpr float kMoveEpsilon = 2.0f;
	constexpr float kTurnEpsilon = .01f;

	struct Slot
	{
		UInt32 hullID = 0;
		UInt32 proxyID = 0;
		UInt32 baseLow = 0;
		bool wanted = false;
		unsigned missed = 0;
		float pose[6] = {};
		float placed[6] = {};
	};
	static Slot s_slots[kSlots];

	static Slot* Find(UInt32 hullID)
	{
		for (auto& slot : s_slots) if (slot.hullID == hullID) return &slot;
		return nullptr;
	}

	static TESObjectREFR* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->typeID == kFormType_TESObjectREFR && !((TESObjectREFR*)form)->IsDeleted()
			? (TESObjectREFR*)form
			: nullptr;
	}

	void Want(UInt32 hullID, TESObjectREFR* hull, const Config& profile, bool wanted)
	{
		if (!hullID) return;
		Slot* slot = Find(hullID);
		if (!slot) {
			if (!wanted || !profile.gearCollisionLow || !hull) return;
			for (auto& candidate : s_slots) if (!candidate.hullID) { slot = &candidate; break; }
			if (!slot) return;
			slot->hullID = hullID;
		}
		slot->missed = 0;
		slot->baseLow = profile.gearCollisionLow;
		slot->wanted = wanted && profile.gearCollisionLow && hull != nullptr;
		if (!hull) return;
		const float pose[6] = { hull->position.x, hull->position.y, hull->position.z,
			hull->rotation.x, hull->rotation.y, hull->rotation.z };
		for (unsigned i = 0; i < 6; i++) slot->pose[i] = pose[i];
	}

	void Service()
	{
		//placing a reference runs engine code that can reach this again
		static bool busy = false;
		if (busy) return;
		busy = true;
		for (auto& slot : s_slots) {
			if (!slot.hullID) continue;
			//a hull that stops reporting has left the registry, but the walk skips a hull for
			//a frame here and there, so give it a few before letting the proxy go
			bool keep = slot.wanted && slot.missed < 4;
			slot.missed++;
			TESObjectREFR* proxy = Resolve(slot.proxyID);
			if (slot.proxyID && !proxy) slot.proxyID = 0;
			if (!keep) {
				if (proxy) {
					SafeDeleteSpawnedRef(proxy);
					Log("plane gear: proxy %08X for %08X released", slot.proxyID, slot.hullID);
				}
				slot = Slot();
				continue;
			}
			TESObjectREFR* hull = Resolve(slot.hullID);
			if (!hull) continue;
			if (!proxy) {
				TESForm* base = LookupForm(SiblingFormID(hull, slot.baseLow));
				if (!base || base->typeID != kFormType_BGSMovableStatic) {
					Log("plane gear: base %08X missing or type %u for %08X",
						SiblingFormID(hull, slot.baseLow), base ? base->typeID : 0, slot.hullID);
					slot = Slot();
					continue;
				}
				proxy = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, hull, base, 1, 0, 0, 0.0f);
				if (!proxy) { Log("plane gear: placement failed for %08X", slot.hullID); continue; }
				slot.proxyID = proxy->refID;
				//it is born on the hull, so it only needs the heading, not a move as well
				SetAngleZ(proxy, slot.pose[3], slot.pose[4], slot.pose[5]);
				for (unsigned i = 0; i < 6; i++) slot.placed[i] = slot.pose[i];
				Log("plane gear: proxy %08X placed on %08X base %08X at %.0f/%.0f/%.0f",
					slot.proxyID, slot.hullID,
					hull->baseForm ? hull->baseForm->refID : 0,
					slot.pose[0], slot.pose[1], slot.pose[2]);
				continue;
			}
			//moving a body rebuilds its broadphase entry, so only follow once the aircraft shifts
			float dx = slot.pose[0] - slot.placed[0];
			float dy = slot.pose[1] - slot.placed[1];
			float dz = slot.pose[2] - slot.placed[2];
			float turn = std::fabs(slot.pose[3] - slot.placed[3])
				+ std::fabs(slot.pose[4] - slot.placed[4])
				+ std::fabs(slot.pose[5] - slot.placed[5]);
			if (dx * dx + dy * dy + dz * dz <= kMoveEpsilon * kMoveEpsilon
				&& turn <= kTurnEpsilon) continue;
			MoveToRef(proxy, hull, 0, 0, 0);
			SetAngleZ(proxy, slot.pose[3], slot.pose[4], slot.pose[5]);
			for (unsigned i = 0; i < 6; i++) slot.placed[i] = slot.pose[i];
		}
		busy = false;
	}

	void Drop(UInt32 hullID)
	{
		if (Slot* slot = Find(hullID)) slot->wanted = false;
	}

	UInt32 ProxyID(UInt32 hullID)
	{
		Slot* slot = Find(hullID);
		return slot ? slot->proxyID : 0;
	}

	bool Owns(UInt32 refID)
	{
		if (!refID) return false;
		for (auto& slot : s_slots)
			if (slot.proxyID == refID) return true;
		return false;
	}

	void Reset()
	{
		//a load or new game runs mid-frame, so the proxies are released by the next Service
		for (auto& slot : s_slots) slot.wanted = false;
	}
}

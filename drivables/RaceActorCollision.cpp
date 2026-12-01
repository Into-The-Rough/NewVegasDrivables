#ifndef RACE_ACTOR_COLLISION_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "VehicleProfiles.h"
#include "Log.h"
#endif
#include "RaceActorCollision.h"
#include "dynamics/RaceCore.h"
#include <atomic>
#include <cstdint>

namespace Drivables::RaceActorCollision
{
	static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
	//main-thread publication; physics workers never read race/session containers
	static std::atomic<std::uint64_t> s_pairs[RaceCore::kRacers]{};
	static std::atomic<bool> s_active{false};

	static bool Contains(unsigned id)
	{
		if (!id || !s_active.load()) return false;
		for (const auto& entry : s_pairs) {
			auto pair = entry.load();
			if (static_cast<unsigned>(pair) == id || static_cast<unsigned>(pair >> 32) == id) return true;
		}
		return false;
	}

	void Bind(unsigned vehicle, unsigned hull)
	{
		if (!vehicle || !hull) return;
		auto value = (std::uint64_t(hull) << 32) | vehicle;
		std::atomic<std::uint64_t>* free = nullptr;
		for (auto& entry : s_pairs) {
			auto pair = entry.load();
			if (pair == value) return;
			if (static_cast<unsigned>(pair) == vehicle) { free = &entry; break; }
			if (!pair) free = &entry;
		}
		if (!free) return;
		free->store(value);
		s_active.store(true);
		Log("race collision: living actors pass through vehicle %08X hull %08X", vehicle, hull);
	}

	void Forget(unsigned vehicle)
	{
		if (!vehicle || !s_active.load()) return;
		bool any = false;
		for (auto& entry : s_pairs) {
			auto pair = entry.load();
			if (static_cast<unsigned>(pair) == vehicle || static_cast<unsigned>(pair >> 32) == vehicle)
				entry.store(0);
			else any |= pair != 0;
		}
		s_active.store(any);
	}

	void Reset()
	{
		bool active = s_active.exchange(false);
		for (auto& entry : s_pairs) entry.store(0);
		if (active) Log("race collision: ordinary actor contacts restored");
	}

	bool Ignores(unsigned vehicle, TESObjectREFR* other)
	{
		//getdead is the sdk life-state 1/2 test; preserve registered creature vehicles
		return Contains(vehicle) && other && other->IsActor()
			&& !static_cast<Actor*>(other)->GetDead() && !IsWorkerVehicleBase(other->baseForm);
	}

	bool IgnorePair(const hkCdBody* first, const hkCdBody* second)
	{
		if (!s_active.load() || !first || !second) return false;
		auto* a = static_cast<const hkpCollidableHeader*>(first->GetRoot());
		auto* b = static_cast<const hkpCollidableHeader*>(second->GetRoot());
		auto actorLayer = [](const hkpCollidableHeader* body) {
			unsigned layer = body->filterInfo & 0x7F;
			return layer == LAYER_BIPED || layer == LAYER_DEADBIP || layer == LAYER_CHARCONTROLLER;
		};
		if (!actorLayer(a) && !actorLayer(b)) return false;
		//sdk primitives resolve child shapes and both rigid-body and phantom owners
		auto* left = a->GetParentRef();
		auto* right = b->GetParentRef();
		return left && right && (Ignores(left->refID, right) || Ignores(right->refID, left));
	}
}

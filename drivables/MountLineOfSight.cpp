#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "MountLineOfSight.h"
#include "MountProxyPair.h"
#include "Log.h"
#include <atomic>

namespace Drivables::MountLineOfSight
{
	enum Query { kSight, kShot, kCombatSight, kShotResult, kQueries };
	constexpr unsigned kLogFrames = 120;
	constexpr unsigned kCollectorTypes = 2;
	using PickFn = NiAVObject*(__thiscall*)(void*, bhkPickData*);
	using AddRayFn = void(__thiscall*)(void*, const hkCdBody*, const void*);
	using TraceFn = bool(__cdecl*)(Actor*, TESForm*, float, NiVector3, NiVector3,
		NiVector3*, TESObjectREFR**, float*);
	static CallDetour s_sight, s_straight, s_arc, s_combatSight, s_trace;
	static AddRayFn s_addRay[kCollectorTypes];
	struct Counts
	{
		std::atomic<unsigned> rays{0}, clear{0}, blocked{0}, budget{0}, ignored{0};
		std::atomic<UInt64> last{0};
	};
	static Counts s_counts[kQueries];
	struct CarCounts
	{
		std::atomic<unsigned> rays{0}, clear{0}, hull{0}, other{0}, budget{0};
		std::atomic<UInt64> last{0};
	};
	static CarCounts s_carCounts[kQueries];
	static std::atomic<UInt64> s_carTarget{0};
	static std::atomic<UInt64> s_carOccupant{0};

	void WatchCarTarget(unsigned target, unsigned hull)
	{
		s_carTarget.store(target && hull ? (UInt64(target) << 32) | hull : 0,
			std::memory_order_relaxed);
	}

	//an open cab leaves its occupant as a live target inside the hull, rays aimed at
	//them pass through the bodywork the same way a mount's own collision is skipped
	void WatchCarOccupant(unsigned occupant, unsigned hull)
	{
		s_carOccupant.store(occupant && hull ? (UInt64(occupant) << 32) | hull : 0,
			std::memory_order_relaxed);
	}

	constexpr unsigned kRiderSlots = 8;
	static std::atomic<unsigned> s_carRiders[kRiderSlots];

	//the player and seated companions sit inside the bodywork the surrogate stands in for
	void WatchCarRiders(const unsigned* riders, unsigned count)
	{
		for (unsigned i = 0; i < kRiderSlots; i++)
			s_carRiders[i].store(riders && i < count ? riders[i] : 0, std::memory_order_relaxed);
	}

	static bool CarRider(unsigned target, unsigned ref)
	{
		if (!ref || unsigned(s_carTarget.load(std::memory_order_relaxed) >> 32) != target) return false;
		for (const auto& rider : s_carRiders)
			if (rider.load(std::memory_order_relaxed) == ref) return true;
		return false;
	}

	static unsigned WatchedHull(unsigned target)
	{
		if (!target) return 0;
		UInt64 pair = s_carTarget.load(std::memory_order_relaxed);
		if (unsigned(pair >> 32) == target) return unsigned(pair);
		pair = s_carOccupant.load(std::memory_order_relaxed);
		return unsigned(pair >> 32) == target ? unsigned(pair) : 0;
	}

	static void RecordCar(Query query, unsigned target, unsigned hull,
		bool hit, unsigned ref, bool budget)
	{
		auto& counts = s_carCounts[query];
		counts.rays.fetch_add(1, std::memory_order_relaxed);
		counts.last.store((UInt64(target) << 32) | ref, std::memory_order_relaxed);
		if (budget) counts.budget.fetch_add(1, std::memory_order_relaxed);
		else if (!hit || ref == target) counts.clear.fetch_add(1, std::memory_order_relaxed);
		else if (ref == hull) counts.hull.fetch_add(1, std::memory_order_relaxed);
		else counts.other.fetch_add(1, std::memory_order_relaxed);
	}

	struct RayScope;
	static thread_local RayScope* s_scope = nullptr;
	static thread_local unsigned s_shotTarget = 0;

	struct RayScope
	{
		RayScope* previous;
		void* collector;
		unsigned target, vehicle;
		Query query;

		RayScope(bhkPickData* data, unsigned ref, Query kind)
			: previous(s_scope), collector(data->allRayCollector ? data->allRayCollector : data->rayCollector),
			target(ref), vehicle(MountProxyPair::VehicleForRider(ref)), query(kind)
		{
			s_scope = this;
		}
		~RayScope() { s_scope = previous; }

		void Record(bhkPickData* data, NiAVObject* hit) const
		{
			unsigned hull = WatchedHull(target);
			if (!vehicle && !hull) return;
			TESObjectREFR* ref = hit ? CdeclCall<TESObjectREFR*>(0x56F930, hit) : nullptr;
			unsigned id = ref ? ref->refID : 0;
			if (hull) RecordCar(query, target, hull, hit != nullptr, id, data->budgetExceeded);
			if (!vehicle) return;
			auto& counts = s_counts[query];
			counts.rays.fetch_add(1, std::memory_order_relaxed);
			counts.last.store((UInt64(target) << 32) | id, std::memory_order_relaxed);
			if (data->budgetExceeded) counts.budget.fetch_add(1, std::memory_order_relaxed);
			else if (!hit || id == target) counts.clear.fetch_add(1, std::memory_order_relaxed);
			else counts.blocked.fetch_add(1, std::memory_order_relaxed);
		}
	};

	template<unsigned I>
	static void __fastcall CollectRay(void* collector, void*, const hkCdBody* body, const void* hit)
	{
		for (RayScope* scope = s_scope; scope; scope = scope->previous) {
			if (scope->collector != collector) continue;
			if (scope->vehicle && MountProxyPair::VehicleForRider(scope->target) == scope->vehicle) {
				TESObjectREFR* ref = body->GetParentRef();
				if (ref && MountProxyPair::OwnCollision(scope->target, ref->refID)) {
					s_counts[scope->query].ignored.fetch_add(1, std::memory_order_relaxed);
					return;
				}
			}
			if (unsigned hull = WatchedHull(scope->target)) {
				TESObjectREFR* ref = body->GetParentRef();
				if (ref && (ref->refID == hull || CarRider(scope->target, ref->refID))) {
					s_carCounts[scope->query].hull.fetch_add(1, std::memory_order_relaxed);
					return;
				}
			}
			break;
		}
		s_addRay[I](collector, body, hit);
	}

	static NiAVObject* Pick(void* owner, bhkPickData* data, unsigned target,
		Query query, const CallDetour& detour)
	{
		RayScope scope(data, target, query);
		NiAVObject* result = ((PickFn)detour.GetOverwrittenAddr())(owner, data);
		scope.Record(data, result);
		return result;
	}

	static NiAVObject* __fastcall SightPick(void* owner, void*, bhkPickData* data, TESObjectREFR* target)
	{
		return Pick(owner, data, target ? target->refID : 0, kSight, s_sight);
	}

	//0x88b880 preserves ebx as its incoming frame; target is [ebx+0xc]
	static void __declspec(naked) SightThunk()
	{
		__asm {
			mov eax, [esp + 4]
			push dword ptr [ebx + 0Ch]
			push eax
			call SightPick
			ret 4
		}
	}

	static NiAVObject* __fastcall StraightPick(void* owner, void*, bhkPickData* data)
	{
		return Pick(owner, data, s_shotTarget, kShot, s_straight);
	}
	static NiAVObject* __fastcall ArcPick(void* owner, void*, bhkPickData* data)
	{
		return Pick(owner, data, s_shotTarget, kShot, s_arc);
	}

	static NiAVObject* __fastcall CombatSightPick(void* owner, void*, bhkPickData* data, TESObjectREFR* target)
	{
		return Pick(owner, data, target ? target->refID : 0, kCombatSight, s_combatSight);
	}

	//0x9a7940 uses the same saved-ebx frame and second-argument target
	static void __declspec(naked) CombatSightThunk()
	{
		__asm {
			mov eax, [esp + 4]
			push dword ptr [ebx + 0Ch]
			push eax
			call CombatSightPick
			ret 4
		}
	}

	static bool __cdecl Trace(Actor* attacker, TESForm* projectile, float speed,
		NiVector3 origin, NiVector3 aim, NiVector3* hitPos, TESObjectREFR** hitRef, float* fraction)
	{
		struct ShotScope
		{
			unsigned previous = s_shotTarget;
			~ShotScope() { s_shotTarget = previous; }
		} scope;
		s_shotTarget = 0;
		Actor* target = attacker ? attacker->GetCombatTarget() : nullptr;
		s_shotTarget = target ? target->refID : 0;
		bool result = ((TraceFn)s_trace.GetOverwrittenAddr())(attacker, projectile, speed,
			origin, aim, hitPos, hitRef, fraction);
		if (unsigned hull = WatchedHull(s_shotTarget))
			RecordCar(kShotResult, s_shotTarget, hull, result,
				result && hitRef && *hitRef ? (*hitRef)->refID : 0, false);
		if (MountProxyPair::VehicleForRider(s_shotTarget)) {
			unsigned hit = result && hitRef && *hitRef ? (*hitRef)->refID : 0;
			auto& counts = s_counts[kShotResult];
			counts.rays.fetch_add(1, std::memory_order_relaxed);
			counts.last.store((UInt64(s_shotTarget) << 32) | hit, std::memory_order_relaxed);
			if (!result || hit == s_shotTarget) counts.clear.fetch_add(1, std::memory_order_relaxed);
			else counts.blocked.fetch_add(1, std::memory_order_relaxed);
		}
		return result;
	}

	template<unsigned I>
	static void InstallCollector(unsigned slot)
	{
		s_addRay[I] = *(AddRayFn*)slot;
		SafeWrite32(slot, (UInt32)CollectRay<I>);
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		struct Hook { CallDetour* detour; unsigned site, thunk; };
		Hook hooks[] = {
			{&s_sight, 0x88C16A, (UInt32)SightThunk},
			{&s_straight, 0x9A7014, (UInt32)StraightPick},
			{&s_arc, 0x9A734C, (UInt32)ArcPick},
			{&s_combatSight, 0x9A7AE4, (UInt32)CombatSightThunk},
			{&s_trace, 0x9D1553, (UInt32)Trace}
		};
		for (const auto& hook : hooks) {
			if (*(UInt8*)hook.site != 0xE8) {
				Log("mount sight: call unavailable at %08X", hook.site);
				return;
			}
		}
		unsigned installed = 0;
		for (auto& hook : hooks) {
			if (!hook.detour->ReplaceCall(hook.site, hook.thunk)) {
				while (installed) {
					auto& previous = hooks[--installed];
					WriteRelCall(previous.site, previous.detour->GetOverwrittenAddr());
				}
				Log("mount sight: incomplete hooks rolled back");
				return;
			}
			++installed;
		}
		//addRayHit is slot 0; slot 1 is the destructor on both ray collectors
		InstallCollector<0>(0x104E1DC);
		InstallCollector<1>(0x101E588);
		Log("mount sight: sight, combat sight and pre-shot collectors chained");
	}

	void Update()
	{
		static const char* names[kQueries] = {"los", "shot", "combat-los", "shot-result"};
		static unsigned frames = 0;
		if (++frames < kLogFrames) return;
		frames = 0;
		UInt64 pair = s_carTarget.load(std::memory_order_relaxed);
		for (unsigned i = 0; i < kQueries; ++i) {
			auto& counts = s_carCounts[i];
			unsigned rays = counts.rays.exchange(0), clear = counts.clear.exchange(0);
			unsigned hull = counts.hull.exchange(0), other = counts.other.exchange(0);
			unsigned budget = counts.budget.exchange(0);
			UInt64 last = counts.last.exchange(0);
			if (pair || rays)
				Log("car sight: %s watch %08X hull %08X rays %u clear %u hull-hit %u other-hit %u budget %u last target/hit %08X/%08X",
					names[i], unsigned(pair >> 32), unsigned(pair), rays, clear, hull, other, budget,
					unsigned(last >> 32), unsigned(last));
		}
		for (unsigned i = 0; i < kQueries; ++i) {
			auto& counts = s_counts[i];
			unsigned rays = counts.rays.exchange(0, std::memory_order_relaxed);
			if (!rays) continue;
			UInt64 last = counts.last.load(std::memory_order_relaxed);
			Log("mount sight: %s rays %u clear %u blocked %u budget %u vehicle-skips %u last target/hit %08X/%08X",
				names[i], rays, counts.clear.exchange(0), counts.blocked.exchange(0),
				counts.budget.exchange(0), counts.ignored.exchange(0),
				(unsigned)(last >> 32), (unsigned)last);
		}
	}
}

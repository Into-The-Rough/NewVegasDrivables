#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "CombatTargetWatch.h"
#include "Config.h"
#include "SessionLimits.h"
#include "Log.h"
#include <atomic>

namespace Drivables::CombatTargetWatch {
	constexpr UInt32 kPlayerSlots = 1 + kPassengerCapacity;
	constexpr UInt32 kSlots = kPlayerSlots + kMaxAiSessions;
	constexpr UInt32 kQueueSlots = 64;
	//target picks run on ai task threads, watched pointers are compared and never read
	static std::atomic<Actor*> s_watched[kSlots];
	static std::atomic<UInt32> s_aiWake{0};
	static std::atomic<UInt32> s_attackers[kQueueSlots];
	static std::atomic<UInt32> s_hits{0};
	static UInt32 s_hooked = 0;

	static void QueueAttacker(UInt32 refID)
	{
		for (auto& slot : s_attackers) {
			UInt32 current = slot.load(std::memory_order_relaxed);
			if (!current && slot.compare_exchange_strong(current, refID, std::memory_order_release, std::memory_order_relaxed))
				return;
			if (current == refID) return;
		}
	}

	static void Observe(CombatController* controller, Actor* target)
	{
		for (UInt32 i = 0; i < kSlots; i++) {
			if (s_watched[i].load(std::memory_order_acquire) != target) continue;
			s_hits.fetch_add(1, std::memory_order_relaxed);
			if (i >= kPlayerSlots) s_aiWake.fetch_or(1u << (i - kPlayerSlots), std::memory_order_release);
			else if (Actor* attacker = controller->packageOwner) QueueAttacker(attacker->refID);
			return;
		}
	}

	//0x980830 CombatController::SetTarget thiscall(target) retn 4, each site passes 0x986C60's pick
	template<UInt32 kAddr>
	class TargetPickHook {
		static inline CallDetour s_detour;

		static UInt32 __fastcall Hook(CombatController* controller, void*, Actor* target)
		{
			UInt32 result = ThisCall<UInt32>(s_detour.GetOverwrittenAddr(), controller, target);
			if (controller && target) Observe(controller, target);
			return result;
		}

	public:
		TargetPickHook()
		{
			if (s_detour.ReplaceCall(kAddr, (UInt32)Hook)) s_hooked++;
			else Log("combat target watch: target pick call unavailable at %08X", kAddr);
		}
	};

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		//CombatController target picks
		TargetPickHook<0x97DF14>();
		TargetPickHook<0x97E6C3>();
		TargetPickHook<0x97F519>();
		Log("combat target watch: %u of 3 target picks observed", s_hooked);
	}

	void WatchPlayerRiders(Actor* const* riders, UInt32 count)
	{
		for (UInt32 i = 0; i < kPlayerSlots; i++) s_watched[i].store(i < count ? riders[i] : nullptr, std::memory_order_release);
	}

	void ClearPlayerRiders()
	{
		for (UInt32 i = 0; i < kPlayerSlots; i++) s_watched[i].store(nullptr, std::memory_order_release);
		for (auto& slot : s_attackers) slot.store(0, std::memory_order_relaxed);
	}

	void WatchAiDriver(UInt32 bank, Actor* driver)
	{
		if (bank >= kMaxAiSessions) return;
		s_watched[kPlayerSlots + bank].store(driver, std::memory_order_release);
		if (!driver) s_aiWake.fetch_and(~(1u << bank), std::memory_order_relaxed);
	}

	void ClearAll()
	{
		ClearPlayerRiders();
		for (UInt32 bank = 0; bank < kMaxAiSessions; bank++) WatchAiDriver(bank, nullptr);
	}

	bool TakeAiWake(UInt32 bank)
	{
		UInt32 bit = bank < kMaxAiSessions ? 1u << bank : 0;
		if (!bit || !(s_aiWake.load(std::memory_order_relaxed) & bit)) return false;
		return (s_aiWake.fetch_and(~bit, std::memory_order_acquire) & bit) != 0;
	}

	UInt32 TakePlayerAttackers(UInt32* refIDs, UInt32 capacity)
	{
		UInt32 count = 0;
		for (auto& slot : s_attackers) {
			if (!slot.load(std::memory_order_relaxed)) continue;
			UInt32 refID = slot.exchange(0, std::memory_order_acquire);
			if (refID && count < capacity) refIDs[count++] = refID;
		}
		return count;
	}

	UInt32 TakeHits()
	{
		return s_hits.exchange(0, std::memory_order_relaxed);
	}
}

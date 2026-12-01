#include "nvse/GameForms.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseGunfire.h"
#include "Log.h"
#include <Windows.h>
#include <atomic>

namespace Drivables::HorseGunfire
{
	static Shot s_shots[kCapacity];
	static unsigned s_count = 0;
	static std::atomic<std::uint32_t> s_generation{0};
	static SRWLOCK s_lock = SRWLOCK_INIT;
	static CallDetour s_calls[3];
	using Fire = void(__thiscall*)(TESForm*, TESForm*);

	std::uint32_t Generation() { return s_generation.load(std::memory_order_relaxed); }

	void Queue(std::uint32_t actor, std::uint32_t weapon, std::uint32_t generation)
	{
		if (!actor || !weapon || !TryAcquireSRWLockExclusive(&s_lock)) return;
		if (generation != Generation()) {
			ReleaseSRWLockExclusive(&s_lock);
			return;
		}
		for (unsigned i = 0; i < s_count; i++) {
			if (s_shots[i].actor == actor) {
				ReleaseSRWLockExclusive(&s_lock);
				return;
			}
		}
		if (s_count < kCapacity) s_shots[s_count++] = { actor, weapon };
		ReleaseSRWLockExclusive(&s_lock);
	}

	unsigned Drain(Shot (&shots)[kCapacity])
	{
		if (!TryAcquireSRWLockExclusive(&s_lock)) return 0;
		unsigned count = s_count;
		for (unsigned i = 0; i < count; i++) shots[i] = s_shots[i];
		s_count = 0;
		ReleaseSRWLockExclusive(&s_lock);
		return count;
	}

	void Reset()
	{
		AcquireSRWLockExclusive(&s_lock);
		s_generation.fetch_add(1, std::memory_order_relaxed);
		s_count = 0;
		ReleaseSRWLockExclusive(&s_lock);
	}

	template<unsigned Site>
	static void __fastcall Fired(TESForm* weapon, void*, TESForm* actor)
	{
		UInt32 generation = Generation();
		UInt32 actorID = actor ? actor->refID : 0;
		UInt32 weaponID = weapon ? weapon->refID : 0;
		reinterpret_cast<Fire>(s_calls[Site].GetOverwrittenAddr())(weapon, actor);
		Queue(actorID, weaponID, generation);
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		const UInt32 sites[] = { 0x5DA5F8, 0x87BA71, 0x8BADE9 };
		const UInt32 hooks[] = { (UInt32)Fired<0>, (UInt32)Fired<1>, (UInt32)Fired<2> };
		for (unsigned i = 0; i < 3; i++) {
			bool installed = s_calls[i].ReplaceCall(sites[i], hooks[i]);
			Log("horse gunfire: %08X %s original %08X", sites[i],
				installed ? "chained" : "unavailable", installed ? s_calls[i].GetOverwrittenAddr() : 0);
		}
	}
}

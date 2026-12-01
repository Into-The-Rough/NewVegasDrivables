#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/RideAssault.h"
#include "drivables/RideApi.h"
#include "drivables/Traffic.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <atomic>
#include <windows.h>

namespace Drivables::RideAssault
{
	constexpr UInt32 kSlots = 32;
	//a burst of fire is one assault, the engine reacts once per pair in this window
	constexpr DWORD kRepeatMs = 500;
	constexpr UInt32 kRecent = 16;
	//0x8987F0 = Actor::AttackedBy(attacker, activeEffect), owns aggression, faction and crime
	constexpr UInt32 kAttackedBy = 0x8987F0;

	static std::atomic<UInt64> s_queue[kSlots];
	static std::atomic<UInt32> s_dropped{ 0 };
	struct Recent { UInt32 victim, attacker; DWORD at; };
	static Recent s_recent[kRecent];
	static UInt32 s_logs = 0;

	void Queue(UInt32 rideRefID, UInt32 attackerRefID)
	{
		if (!rideRefID || !attackerRefID || rideRefID == attackerRefID) return;
		UInt64 pair = ((UInt64)rideRefID << 32) | attackerRefID;
		for (UInt32 i = 0; i < kSlots; i++)
			if (s_queue[i].load() == pair) return;
		for (UInt32 i = 0; i < kSlots; i++) {
			UInt64 empty = 0;
			if (s_queue[i].compare_exchange_strong(empty, pair)) return;
		}
		s_dropped.fetch_add(1);
	}

	static Actor* LiveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		if (actor->IsDeleted() || actor->GetDead() || !actor->parentCell) return nullptr;
		return actor;
	}

	static bool Repeated(UInt32 victim, UInt32 attacker, DWORD now)
	{
		Recent* slot = nullptr;
		DWORD slotAge = 0;
		for (Recent& r : s_recent) {
			if (r.victim == victim && r.attacker == attacker) {
				if (now - r.at < kRepeatMs) return true;
				r.at = now;
				return false;
			}
			DWORD age = r.victim ? now - r.at : 0xFFFFFFFFu;
			if (!slot || age > slotAge) {
				slot = &r;
				slotAge = age;
			}
		}
		*slot = { victim, attacker, now };
		return false;
	}

	static void Apply(UInt32 rideID, UInt32 attackerID)
	{
		Actor* attacker = LiveActor(attackerID);
		if (!attacker) return;
		Traffic::NoteAttacked(rideID);
		//the ai rider at the reins, else the traffic rider who owns it on foot
		UInt32 victimID = RideDriverForVehicle(rideID);
		if (!victimID) victimID = Traffic::RiderOfRide(rideID);
		Actor* victim = LiveActor(victimID);
		if (!victim || victim == attacker
			|| victim == (Actor*)PlayerCharacter::GetSingleton()) return;
		if (Repeated(victim->refID, attacker->refID, GetTickCount())) return;
		if (s_logs < 40) {
			s_logs++;
			Log("ride assault: %08X hit, rider %08X attacked by %08X", rideID,
				victim->refID, attacker->refID);
		}
		ThisCall<void>(kAttackedBy, victim, attacker, nullptr);
	}

	void Drain()
	{
		for (UInt32 i = 0; i < kSlots; i++)
			if (UInt64 pair = s_queue[i].exchange(0))
				Apply((UInt32)(pair >> 32), (UInt32)pair);
		if (UInt32 dropped = s_dropped.exchange(0))
			Log("ride assault: %u dropped, queue full", dropped);
	}

	void Clear()
	{
		for (UInt32 i = 0; i < kSlots; i++) s_queue[i].store(0);
		s_dropped.store(0);
		for (Recent& r : s_recent) r = {};
	}
}

#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/ObstacleDoorRace.h"
#include "drivables/Log.h"
#include <atomic>
#include <windows.h>

namespace Drivables::ObstacleDoorRace
{
	//TESObjectREFR destructor, the door branch asks the obstacle manager to drop the ref
	constexpr UInt32 kSite = 0x55AB25;
	//manager+0 is its critical section, +F0 the raw pointer list of doors awaiting an ai walk
	constexpr UInt32 kPendingList = 0xF0;
	constexpr UInt32 kFormHeapFree = 0x401030;
	constexpr unsigned kLockTries = 400;
	struct Node { TESObjectREFR* data; Node* next; };

	//engine push-front list, the head node lives inside the manager and the rest are form heap nodes
	static bool Unlink(Node* head, TESObjectREFR* ref)
	{
		if (!head) return false;
		if (head->data == ref) {
			Node* second = head->next;
			if (second) {
				head->data = second->data;
				head->next = second->next;
				CdeclCall<void>(kFormHeapFree, second);
			}
			else head->data = nullptr;
			return true;
		}
		for (Node* node = head; node->next; node = node->next) {
			if (node->next->data != ref) continue;
			Node* gone = node->next;
			node->next = gone->next;
			CdeclCall<void>(kFormHeapFree, gone);
			return true;
		}
		return false;
	}
	constexpr unsigned kLogLimit = 12;
	static CallDetour s_detour;
	static std::atomic<unsigned> s_unlinked{0}, s_absent{0}, s_busy{0};
	static unsigned s_logged = 0;

	static void __fastcall RequestRemoval(UInt8* manager, void*, TESObjectREFR* ref)
	{
		bool locked = false;
		for (unsigned attempt = 0; attempt < kLockTries; attempt++) {
			if (TryEnterCriticalSection((CRITICAL_SECTION*)manager)) { locked = true; break; }
			Sleep(0);
		}
		bool found = false;
		if (locked) {
			found = Unlink((Node*)(manager + kPendingList), ref);
			LeaveCriticalSection((CRITICAL_SECTION*)manager);
			(found ? s_unlinked : s_absent)++;
		}
		else s_busy++;
		if (s_logged < kLogLimit) {
			s_logged++;
			Log("obstacle door: ref %08X base type %u %s (unlinked %u absent %u busy %u)",
				ref ? ref->refID : 0, ref && ref->baseForm ? ref->baseForm->typeID : 0,
				!locked ? "manager busy, left queued" : found ? "unlinked from pending" : "not pending",
				s_unlinked.load(), s_absent.load(), s_busy.load());
		}
		((void(__thiscall*)(UInt8*, TESObjectREFR*))s_detour.GetOverwrittenAddr())(manager, ref);
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		if (!s_detour.ReplaceCall(kSite, (UInt32)RequestRemoval)) {
			Log("obstacle door: call unavailable at %08X", kSite);
			return;
		}
		Log("obstacle door: pending list unlink installed at %08X", kSite);
	}

	void Report()
	{
		Log("obstacle door: unlinked %u absent %u busy %u", s_unlinked.load(), s_absent.load(), s_busy.load());
	}
}

#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseMount.h"
#include "MountDialogue.h"
#include "MountProxyPair.h"
#include "Log.h"
#include <atomic>
#include <cstring>

namespace Drivables::MountDialogue
{
	constexpr unsigned kActionRead = 0x8DA56C;
	constexpr unsigned kLogFrames = 120;
	using SightFn = bool(__thiscall*)(Actor*, Actor*);
	static CallDetour s_sight;
	static std::atomic<unsigned> s_checks{0}, s_unseen{0}, s_seatLoops{0};
	static std::atomic<UInt64> s_last{0};
	static std::atomic<unsigned> s_rideLoop{0};

	void SetRideLoop(unsigned form) { s_rideLoop.store(form, std::memory_order_release); }

	static bool SeatLoop(TESIdleForm* form, unsigned rider)
	{
		if (MountProxyPair::HorseForRider(rider)) return HorseMount::IsSeatLoop(form);
		unsigned loop = s_rideLoop.load(std::memory_order_acquire);
		return loop && form && form->refID == loop;
	}

	static bool __fastcall Seen(Actor* speaker, void*, Actor* target)
	{
		unsigned id = speaker->refID;
		bool mounted = MountProxyPair::VehicleForRider(target->refID) != 0;
		SInt16 action = kAnimAction_None;
		if (mounted && target->baseProcess && target->baseProcess->processLevel == 0)
			action = ((HighProcess*)target->baseProcess)->currentAction;
		bool result = ((SightFn)s_sight.GetOverwrittenAddr())(speaker, target);
		if (mounted) {
			s_checks.fetch_add(1, std::memory_order_relaxed);
			if (!result) s_unseen.fetch_add(1, std::memory_order_relaxed);
			s_last.store((UInt64(id) << 32) | UInt16(action), std::memory_order_relaxed);
		}
		return result;
	}

	static int __stdcall GreetingAction(HighProcess* process)
	{
		int action = process->currentAction;
		if (action != kAnimAction_Wait_For_Special_Idle) return action;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || player->baseProcess != process || !MountProxyPair::VehicleForRider(player->refID))
			return action;
		AnimData* data = process->animData;
		AnimIdle* idle = data ? data->idleAnim : nullptr;
		if (!idle || !idle->agSequence || idle->agSequence != process->currentSequence
			|| !SeatLoop(idle->idleForm, player->refID)) return action;
		if (data->queuedIdleAnim && !SeatLoop(data->queuedIdleAnim->idleForm, player->refID)) return action;
		s_seatLoops.fetch_add(1, std::memory_order_relaxed);
		return kAnimAction_None;
	}

	//0x8da56c reads the action after sight, vats, package, furniture and water checks
	static void __declspec(naked) ActionThunk()
	{
		__asm {
			pushfd
			push ecx
			push edx
			push edx
			call GreetingAction
			pop edx
			pop ecx
			popfd
			ret
		}
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		const UInt8 expected[] = {0x0F, 0xBF, 0x82, 0xEC, 0x02, 0x00, 0x00};
		if (std::memcmp((void*)kActionRead, expected, sizeof(expected))
			|| !s_sight.ReplaceCall(0x8DA44B, (UInt32)Seen)) {
			Log("mount dialogue: greeting hook unavailable");
			return;
		}
		//replace one seven-byte movsx; the actual animation action stays untouched
		WriteRelCall(kActionRead, (UInt32)ActionThunk);
		SafeWrite16(kActionRead + 5, 0x9090);
		Log("mount dialogue: riding loops allowed through greeting action check");
	}

	void Update()
	{
		static unsigned frames = 0;
		if (++frames < kLogFrames) return;
		frames = 0;
		unsigned checks = s_checks.exchange(0, std::memory_order_relaxed);
		unsigned unseen = s_unseen.exchange(0, std::memory_order_relaxed);
		unsigned loops = s_seatLoops.exchange(0, std::memory_order_relaxed);
		if (!checks && !loops) return;
		UInt64 last = s_last.load(std::memory_order_relaxed);
		Log("mount dialogue: checks %u unseen %u seat-loops %u last speaker %08X action %d",
			checks, unseen, loops, (unsigned)(last >> 32), (int)(SInt16)last);
	}
}

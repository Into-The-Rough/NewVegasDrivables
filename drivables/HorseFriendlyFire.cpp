#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseFriendlyFire.h"
#include "HorseOwnership.h"
#include "Log.h"
#include <Windows.h>
#include <cstddef>
#include <cstring>

namespace Drivables::HorseFriendlyFire
{
	constexpr UInt32 kEnemyRelation = 1;
	static bool s_installed = false;
	static DWORD s_mainThread = 0;

	//actor::attackedby locals, based at ebp-80h; no state survives this invocation
	struct AttackFrame
	{
		UInt8 pad00[0x18];
		Actor* victim;	//18 (ebp-68h)
		UInt8 pad1C[0x24];
		int allowance;	//40 (ebp-40h)
		UInt8 pad44[4];
		UInt32 relation;	//48 (ebp-38h)
	};
	static_assert(offsetof(AttackFrame, victim) == 0x18);
	static_assert(offsetof(AttackFrame, allowance) == 0x40);
	static_assert(offsetof(AttackFrame, relation) == 0x48);
	static_assert(sizeof(AttackFrame) == 0x4C);

	static bool ExternalCombat(PlayerCharacter* player, Actor* horse)
	{
		if (!player->pcInCombat) return false;
		CombatActors* group = player->GetCombatGroup();
		if (!group) return false;
		//the sdk has no group count/membership methods; use the native operations
		UInt32 targets = ThisCall<UInt32>(0x5A4320, group);
		return targets > (ThisCall<bool>(0x9865B0, group, horse) ? 1u : 0u);
	}

	static bool Tolerated(Actor* horse)
	{
		return HorseOwnership::Belongs(horse)
			|| (horse && horse->refID == HorseOwnership::CurrentRiddenHorseRefID());
	}

	static bool __fastcall ApplyAllowance(AttackFrame* frame)
	{
		//saved ownership is updated on the game thread
		if (GetCurrentThreadId() != s_mainThread) return false;
		Actor* horse = frame->victim;
		if (frame->relation == kEnemyRelation || !Tolerated(horse))
			return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		//the engine rejects existing combat with the player before reaching this hook
		bool combat = ExternalCombat(player, horse);
		auto experience = HorseOwnership::Experience(horse->refID);
		frame->allowance = HorseExperiencePolicy::FriendlyHitAllowance(experience, combat);
		Log("horse friendly fire: ref %08X bond %u relation %u %s allowance %d",
			horse->refID, experience.bond, frame->relation,
			combat ? "combat" : "peaceful", frame->allowance);
		return true;
	}

	__declspec(naked) static void AttackedByHook()
	{
		__asm {
			mov [ebp-38h], eax
			pushad
			lea ecx, [ebp-80h]
			call ApplyAllowance
			test al, al
			popad
			jz original
			//native record, mark modified, compare and friendly response
			push 0x898B09
			ret
		original:
			cmp dword ptr [ebp-38h], 3
			push 0x898A60
			ret
		}
	}

	bool PreserveWait(Actor* horse, TESForm* attacker)
	{
		return s_installed && GetCurrentThreadId() == s_mainThread
			&& attacker && attacker == PlayerCharacter::GetSingleton()
			&& Tolerated(horse) && !horse->IsInCombat(false);
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		//mov [ebp-38h],eax; cmp dword ptr [ebp-38h],3
		const UInt8 expected[] = { 0x89, 0x45, 0xC8, 0x83, 0x7D, 0xC8, 0x03 };
		constexpr UInt32 site = 0x898A59;
		if (std::memcmp((void*)site, expected, sizeof(expected))) {
			Log("horse friendly fire: hook unavailable at %08X (changed instructions)", site);
			return;
		}
		s_mainThread = GetCurrentThreadId();
		WriteRelJump(site, (UInt32)AttackedByHook);
		SafeWrite16(site + 5, 0x9090);
		s_installed = true;
		Log("horse friendly fire: player horse tolerance installed");
	}
}

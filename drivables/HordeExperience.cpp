#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameScript.h"
#include "nvse/nvse/SafeWrite.h"
#include "HordeExperience.h"
#include "HordeChallenge.h"
#include "Racing.h"
#include "SceneApi.h"
#include "Log.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace Drivables::HordeExperience
{
	static CallDetour s_process;
	static CallDetour s_award;
	static UInt32 s_script = 0;
	static UInt32 s_bases[6] = {};
	constexpr UInt32 kBases[] = {0x300910, 0x300911, 0x300912, 0x300913, 0x300914, 0x300915};
	static bool s_installed = false;
	static bool s_awardInstalled = false;
	static std::atomic<unsigned> s_blocked{0}, s_passed{0}, s_awards{0};
	using Process = BaseProcess* (__thiscall*)(Actor*);
	using Award = void (__thiscall*)(void*, int);

	struct PlayerXP {
		bool present = false;
		UInt32 world = 0;
		int xp = 0;
	};

	static PlayerXP ReadPlayer()
	{
		PlayerXP result;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (pc) {
			result.present = true;
			if (pc->parentCell && pc->parentCell->worldSpace) result.world = pc->parentCell->worldSpace->refID;
			result.xp = pc->avOwner.GetActorValueInt(kAVCode_XP);
		}
		return result;
	}

	static void Caller(void* address, char* out, unsigned size)
	{
		HMODULE module = nullptr;
		char path[MAX_PATH] = {};
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			(LPCSTR)address, &module) && GetModuleFileNameA(module, path, sizeof(path))) {
			path[sizeof(path) - 1] = 0;
			const char* base = strrchr(path, '\\');
			snprintf(out, size, "%s+0x%X", base ? base + 1 : path, (unsigned)((UInt32)address - (UInt32)module));
		}
		else snprintf(out, size, "%p", address);
	}

	static void __fastcall RewardExperience(void* levelData, void*, int amount)
	{
		unsigned serial = ++s_awards;
		PlayerXP before = ReadPlayer();
		void* frames[10] = {};
		unsigned count = CaptureStackBackTrace(1, 10, frames, nullptr);
		char chain[1024] = {};
		unsigned used = 0;
		for (unsigned i = 0; i < count && used + 1 < sizeof(chain); ++i) {
			char caller[96];
			Caller(frames[i], caller, sizeof(caller));
			int written = snprintf(chain + used, sizeof(chain) - used, "%s%s", i ? " < " : "", caller);
			if (written < 0 || (unsigned)written >= sizeof(chain) - used) break;
			used += (unsigned)written;
		}
		Log("horde xp: award %u request %d before %d player %u world %08X active %u results %u by %s",
			serial, amount, before.xp, before.present, before.world, HordeChallenge::Active(), HordeChallenge::Results(), chain);
		((Award)s_award.GetOverwrittenAddr())(levelData, amount);
		//reward perks can dispatch scripts; reacquire the player and retain only values across the call.
		PlayerXP after = ReadPlayer();
		Log("horde xp: award %u returned after %d player %u world %08X delta %lld",
			serial, after.xp, after.present, after.world, (long long)after.xp - before.xp);
	}

	void Trace(const char* point)
	{
		if (!s_installed) return;
		PlayerXP player = ReadPlayer();
		Log("horde xp: checkpoint %s xp %d player %u world %08X active %u results %u blocked %u passed %u awards %u trace %u",
			point, player.xp, player.present, player.world, HordeChallenge::Active(), HordeChallenge::Results(),
			s_blocked.load(), s_passed.load(), s_awards.load(), s_awardInstalled);
	}

	static bool Blocked(Actor* actor)
	{
		TESForm* base = actor ? actor->baseForm : nullptr;
		if (!s_script || !base || base->typeID != kFormType_TESCreature) return false;
		//two inherited templates loaded without scripts; identity must not depend on scri.
		for (UInt32 id : s_bases) if (id && base->refID == id) return true;
		//generated leveled bases retain the horde script even when their form id changes.
		Script* script = ((TESCreature*)base)->scriptable.script;
		return script && script->refID == s_script;
	}

	static BaseProcess* __fastcall KillExperienceProcess(Actor* actor, void*)
	{
		bool blocked = Blocked(actor);
		unsigned count = blocked ? ++s_blocked : ++s_passed;
		if (count <= 12 || count % 64 == 0) {
			TESForm* base = actor ? actor->baseForm : nullptr;
			Script* script = base && base->typeID == kFormType_TESCreature ? ((TESCreature*)base)->scriptable.script : nullptr;
			Log("horde xp: kill %s count %u actor %08X base %08X type %u script %08X expected %08X",
				blocked ? "blocked" : "passed", count, actor ? actor->refID : 0, base ? base->refID : 0,
				base ? base->typeID : 0, script ? script->refID : 0, s_script);
		}
		auto process = ((Process)s_process.GetOverwrittenAddr())(actor);
		return blocked ? nullptr : process;
	}

	bool InitHooks()
	{
		if (!s_installed) {
			UInt32 script = Racing::ResolveForm("New Vegas Drivables.esm", 0x30090E);
			TESForm* form = script ? LookupForm(script) : nullptr;
			if (!form || form->typeID != kFormType_Script) return false;
			UInt32 bases[6] = {};
			for (unsigned i = 0; i < 6; ++i) {
				bases[i] = Racing::ResolveForm("New Vegas Drivables.esm", kBases[i]);
				TESForm* base = bases[i] ? LookupForm(bases[i]) : nullptr;
				if (!base || base->typeID != kFormType_TESCreature) return false;
			}
			//0x89e5bc queries victim process for kill xp only; null skips the reward block.
			s_installed = s_process.ReplaceCall(0x89E5BC, (UInt32)KillExperienceProcess);
			if (s_installed) {
				s_script = script;
				for (unsigned i = 0; i < 6; ++i) s_bases[i] = bases[i];
			}
			Log("horde xp: native kill reward filter %s script %08X", s_installed ? "installed" : "unavailable", script);
		}
		if (!s_installed) return false;
#if DRIVABLES_BUILD_MODE != 2
		if (!s_awardInstalled) {
			//0x94fd24 passes ecx=player level data and one signed xp argument; callee pops 4.
			s_awardInstalled = s_award.ReplaceCall(0x94FD24, (UInt32)RewardExperience);
			char original[96];
			Caller((void*)s_award.GetOverwrittenAddr(), original, sizeof(original));
			Log("horde xp: award trace %s original %s", s_awardInstalled ? "installed" : "unavailable", original);
		}
#endif
		Trace("run start");
		for (UInt32 low : kBases) {
			UInt32 id = Racing::ResolveForm("New Vegas Drivables.esm", low);
			TESForm* base = id ? LookupForm(id) : nullptr;
			Script* script = base && base->typeID == kFormType_TESCreature ? ((TESCreature*)base)->scriptable.script : nullptr;
			Log("horde xp: loaded base %08X type %u script %08X expected %08X", id,
				base ? base->typeID : 0, script ? script->refID : 0, s_script);
		}
		return s_installed;
	}
}

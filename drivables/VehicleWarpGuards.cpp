#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "VehicleWarpGuards.h"
#include "NativeTravellerFollow.h"
#include "VehicleProfiles.h"
#include "SceneApi.h"
#include "CameraPositionTraceApi.h"
#include "Log.h"

namespace Drivables::VehicleWarpGuards
{
	static UInt32 s_engineWarpOrig = 0;
	static CallDetour s_followWarpDetour, s_stuckWarpDetour, s_pathWarpDetour;

	static bool __cdecl ShouldBlockEngineWarp(TESObjectREFR* ref)
	{
		if (ref && NativeTravellerFollow::Active(ref->refID)) return true;
		if (!ref || !IsWorkerVehicleBase(ref->baseForm)) return false;
		Log("warp: engine follow/path warp blocked for %08X at %.0f/%.0f/%.0f",
			ref->refID, ref->position.x, ref->position.y, ref->position.z);
		return true;
	}

	//actormover.actor is +0x28; follow/path warp returns bool in al and purges one argument
	static void __declspec(naked) EngineWarpHook()
	{
		__asm {
			push ecx
			push edx
			mov eax, [ecx+0x28]
			push eax
			call ShouldBlockEngineWarp
			add esp, 4
			pop edx
			pop ecx
			test al, al
			jnz blocked
			jmp s_engineWarpOrig
		blocked:
			mov al, 1
			ret 4
		}
	}

#if DRIVABLES_BUILD_MODE != 2
	//caller captures for warp diagnostics, never in production
	//setlocation takes ecx=ref and one position pointer; the six-byte entry is replayed below
	static void __cdecl LogSetLocationCore(TESObjectREFR* ref, NiVector3* pos, UInt32 retAddr)
	{
		if (!ref || !pos) return;
		TraceCameraPositionWrite("setloc", ref, *pos, retAddr);
		bool watched = ref == PlayerCharacter::GetSingleton()
			|| (ref->baseForm && IsWorkerVehicleBase(ref->baseForm));
		if (!watched) return;
		float dx = pos->x - ref->position.x;
		float dy = pos->y - ref->position.y;
		float dz = pos->z - ref->position.z;
		if (dx * dx + dy * dy + dz * dz < 500.0f * 500.0f) return;
		Log("warp: SetLocation core %08X %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f caller %08X",
			ref->refID, ref->position.x, ref->position.y, ref->position.z,
			pos->x, pos->y, pos->z, retAddr);
	}

	static void __declspec(naked) SetLocationCaptureHook()
	{
		__asm {
			pushad
			mov eax, [esp+32]	//caller return
			mov edx, [esp+36]	//position pointer
			push eax
			push edx
			push ecx
			call LogSetLocationCore
			add esp, 12
			popad
			push ebp			//overwritten prologue
			mov ebp, esp
			sub esp, 0x44
			mov eax, 0x575836
			jmp eax
		}
	}

	//hard setposition also takes one position pointer and returns with ret 4
	static void __cdecl LogHardSetPos(TESObjectREFR* ref, NiVector3* pos, UInt32 retAddr)
	{
		if (!ref || !pos) return;
		TraceCameraPositionWrite("hard-setpos", ref, *pos, retAddr);
		bool watched = ref == PlayerCharacter::GetSingleton()
			|| (ref->baseForm && IsWorkerVehicleBase(ref->baseForm));
		if (!watched) return;
		float dx = pos->x - ref->position.x;
		float dy = pos->y - ref->position.y;
		float dz = pos->z - ref->position.z;
		if (dx * dx + dy * dy + dz * dz < 500.0f * 500.0f) return;
		Log("warp: hard SetPos %08X %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f caller %08X",
			ref->refID, ref->position.x, ref->position.y, ref->position.z,
			pos->x, pos->y, pos->z, retAddr);
	}

	static void __declspec(naked) HardSetPosCaptureHook()
	{
		__asm {
			pushad
			mov eax, [esp+32]	//caller return
			mov edx, [esp+36]	//position pointer
			push eax
			push edx
			push ecx
			call LogHardSetPos
			add esp, 12
			popad
			push ebp			//overwritten prologue
			mov ebp, esp
			sub esp, 8
			mov eax, 0x931626
			jmp eax
		}
	}

	//creature slot +0x2a8 chains its captured owner, including an earlier plugin
	static UInt32 s_origSetPosVirtual = 0;

	static void __cdecl LogVehicleWarp(TESObjectREFR* ref, NiVector3* pos, UInt32 retAddr)
	{
		if (!ref || !IsWorkerVehicleBase(ref->baseForm)) return;
		float dx = pos->x - ref->position.x;
		float dy = pos->y - ref->position.y;
		float dz = pos->z - ref->position.z;
		if (dx * dx + dy * dy + dz * dz < 500.0f * 500.0f) return;
		Log("warp: SetPos %08X %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f caller %08X",
			ref->refID, ref->position.x, ref->position.y, ref->position.z,
			pos->x, pos->y, pos->z, retAddr);
	}

	static void __declspec(naked) CreatureSetPosHook()
	{
		__asm {
			push ecx
			push edx
			mov eax, [esp+8]
			mov edx, [esp+12]
			push eax
			push edx
			push ecx
			call LogVehicleWarp
			add esp, 12
			pop edx
			pop ecx
			jmp s_origSetPosVirtual
		}
	}
#endif

	//process slot +0x14 is updatemissedpackages(mobile, bool), ret 8; each slot keeps its owner
	static UInt32 s_origMissedPkg[4];
	static constexpr UInt32 kMissedPkgSlots[4] = {
		0x1087878, 0x10886F8, 0x1089060, 0x1089BE0 };

	static bool BlockMissedPackageWarp(TESObjectREFR* mob)
	{
		if (!mob || !mob->IsActor() || !IsWorkerVehicleBase(mob->baseForm))
			return false;
		static UInt32 s_lastLogTick = 0;
		UInt32 tick = GetTickCount();
		if (tick - s_lastLogTick >= 5000) {
			s_lastLogTick = tick;
			Log("warp: missed-package schedule warp blocked for %08X at %.0f/%.0f/%.0f",
				mob->refID, mob->position.x, mob->position.y, mob->position.z);
		}
		return true;
	}

	template <UInt32 N>
	static void __fastcall MissedPackagesHook(void* proc, void*,
		TESObjectREFR* mob, bool arg)
	{
		if (BlockMissedPackageWarp(mob)) return;
		((void(__thiscall*)(void*, TESObjectREFR*, bool))s_origMissedPkg[N])(
			proc, mob, arg);
	}

	const UInt32* MissedPackageSlots() { return kMissedPkgSlots; }

	void InitHooks()
	{
		s_engineWarpOrig = 0x9DF010;
		UInt32 warpSites = 0;
		//all three call sites must still target the same native original; foreign targets stay untouched
		if (*(UInt32*)0x8E1E0A == 0x9DF010 - 0x8E1E09 - 5
			&& s_followWarpDetour.ReplaceCall(0x8E1E09, (UInt32)EngineWarpHook)) warpSites++;
		if (*(UInt32*)0x9DEFB0 == 0x9DF010 - 0x9DEFAF - 5
			&& s_stuckWarpDetour.ReplaceCall(0x9DEFAF, (UInt32)EngineWarpHook)) warpSites++;
		if (*(UInt32*)0x9E8AEF == 0x9DF010 - 0x9E8AEE - 5
			&& s_pathWarpDetour.ReplaceCall(0x9E8AEE, (UInt32)EngineWarpHook)) warpSites++;
		Log("engine follow/path warp guard %u/3 installed", warpSites);
#if DRIVABLES_BUILD_MODE != 2
		s_origSetPosVirtual = *(UInt32*)0x1087354;
		SafeWrite32(0x1087354, (UInt32)CreatureSetPosHook);
		Log("creature setpos caller capture installed (chained %08X)", s_origSetPosVirtual);
#endif
		//per-slot thunks so each vtable chains whatever it held, vanilla or not
		static constexpr void (__fastcall* kMissedPkgHooks[4])(void*, void*,
			TESObjectREFR*, bool) = {
			MissedPackagesHook<0>, MissedPackagesHook<1>,
			MissedPackagesHook<2>, MissedPackagesHook<3> };
		for (UInt32 i = 0; i < 4; i++) {
			s_origMissedPkg[i] = *(UInt32*)kMissedPkgSlots[i];
			SafeWrite32(kMissedPkgSlots[i], (UInt32)kMissedPkgHooks[i]);
		}
		Log("missed-package schedule warp guard 4/4 installed (chained %08X/%08X/%08X/%08X)",
			s_origMissedPkg[0], s_origMissedPkg[1], s_origMissedPkg[2], s_origMissedPkg[3]);
#if DRIVABLES_BUILD_MODE != 2
		bool setLocCore = *(UInt32*)kAddr_SetLocationOnReference == 0x83EC8B55
			&& *(UInt16*)(kAddr_SetLocationOnReference + 4) == 0x44EC;
		if (setLocCore)
			WriteRelJump(kAddr_SetLocationOnReference, (UInt32)SetLocationCaptureHook);
		Log("setlocation core caller capture %u installed", setLocCore ? 1u : 0u);
		bool hardSetPos = *(UInt32*)0x931620 == 0x83EC8B55
			&& *(UInt16*)0x931624 == 0x08EC;
		if (hardSetPos) WriteRelJump(0x931620, (UInt32)HardSetPosCaptureHook);
		Log("hard setpos caller capture %u installed", hardSetPos ? 1u : 0u);
#endif
	}
}

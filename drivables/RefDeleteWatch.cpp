#include <windows.h>
#include <intrin.h>
#include <cstdio>
#include <cstring>
#include <mutex>
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameExtraData.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/RefDeleteWatch.h"
#include "drivables/RetiredReferences.h"
#include "drivables/WatchMemory.h"
#include "drivables/Log.h"
#include "drivables/HeapWatch.h"

namespace Drivables::RefDeleteWatch
{
	//deleting destructors occupy +0x10 and return with ret 4
	constexpr unsigned kDestructorSlot = 4;
	struct Target { const char* name; UInt32 vtable; UInt32 expected; bool reference; };
	constexpr Target kTargets[] = {
		{"Character", 0x1086A6C, 0x8D1F10, true},
		{"Creature", 0x10870AC, 0x8D44D0, true},
		{"TESNPC", 0x104A2F4, 0x601370, false},
		{"TESCreature", 0x1048F5C, 0x5F75B0, false},
		{"TESObjectREFR", 0x102F55C, 0x55A3D0, true},
	};
	typedef void* (__thiscall* Dtor)(void*, UInt32);
	static Dtor s_original[5];
	static CallDetour s_obstacleHooks[4];
	//quarantine: the destructor runs but the block is never freed, it is filled with the
	//poison instead, so a stale pointer faults at its user with a recognisable pattern
	constexpr UInt8 kPoison = 0xDD;
	constexpr UInt32 kDeleteFlag = 1;
	static bool s_quarantine;
	static volatile LONG s_quarantined, s_poisonedBytes;
	static std::mutex s_retiredMutex;
	static RetiredReferences s_retiredRefs;

	static void Load()
	{
		char exe[MAX_PATH] = {}, path[MAX_PATH + 40];
		DWORD length = GetModuleFileNameA(nullptr, exe, sizeof(exe));
		if (!length || length >= sizeof(exe)) return;
		char* slash = strrchr(exe, '\\');
		if (!slash) return;
		*slash = 0;
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", exe);
		s_quarantine = GetPrivateProfileIntA("Advanced", "bRefQuarantine", 1, path) != 0;
	}

	static void Caller(void* address, char* out, unsigned size)
	{
		HMODULE module = nullptr;
		char path[MAX_PATH] = {};
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			(LPCSTR)address, &module) && GetModuleFileNameA(module, path, sizeof(path))) {
			path[sizeof(path) - 1] = 0;
			const char* base = strrchr(path, '\\');
			_snprintf_s(out, size, _TRUNCATE, "%s+0x%X", base ? base + 1 : path, (UInt32)address - (UInt32)module);
		}
		else _snprintf_s(out, size, _TRUNCATE, "%p", address);
	}

	static void CallerChain(void* const* frames, unsigned count, char* chain, unsigned size)
	{
		unsigned n = 0;
		chain[0] = 0;
		for (unsigned i = 1; i < count && n + 1 < size; i++) {
			char one[96];
			Caller(frames[i], one, sizeof(one));
			int written = _snprintf_s(chain + n, size - n, _TRUNCATE, " < %s", one);
			if (written < 0) break;
			n += (unsigned)written;
		}
	}

	static UInt32 FormID(const TESForm* form)
	{
		UInt32 id = 0;
		if (form) WatchMemory::Read(&form->refID, id);
		return id;
	}

	//ids only, no virtual call on an object that is being torn down, and the three callers
	//above the destructor so the owner of the deletion is named, not just the engine routine
	static void Note(unsigned index, void* object, void* caller)
	{
		char by[96], chain[200] = "";
		Caller(caller, by, sizeof(by));
		void* frames[6] = {};
		unsigned count = CaptureStackBackTrace(2, 6, frames, nullptr);
		CallerChain(frames, count, chain, sizeof(chain));
		TESForm* form = (TESForm*)object;
		if (kTargets[index].reference) {
			TESObjectREFR* ref = (TESObjectREFR*)object;
			TESForm* base = nullptr;
			TESObjectCELL* cell = nullptr;
			WatchMemory::Read(&ref->baseForm, base);
			WatchMemory::Read(&ref->parentCell, cell);
			Log("ref delete: %s %08X at %p base %08X (%p) cell %08X (%p) by %s%s",
				kTargets[index].name, FormID(form), object, FormID(base), base, FormID(cell), cell, by, chain);
			HeapWatch::Destroyed(FormID(form));
		}
		else {
			//a generated leveled base carries its template, which names the list's owner
			TESForm* source = nullptr;
			WatchMemory::Read(&((TESActorBase*)object)->baseData.templateActor, source);
			Log("ref delete: %s %08X at %p template %08X (%p) by %s%s", kTargets[index].name,
				FormID(form), object, FormID(source), source, by, chain);
		}
	}

	static void RepairRetiredLink(TESObjectREFR* ref)
	{
		auto link = GetExtraType(&ref->extraDataList, ExtraLinkedRef);
		if (!link || !link->linkedRef) return;
		auto target = link->linkedRef;
		unsigned targetID = 0;
		{
			std::lock_guard<std::mutex> lock(s_retiredMutex);
			if (!s_retiredRefs.Find(target, targetID)) return;
		}
		//0x55a955 follows this link during destruction; quarantined storage is never reused
		UInt32 id = ref->refID;
		ref->extraDataList.RemoveByType(kXData_ExtraLinkedRef);
		Log("ref delete: cleared retired link %08X -> %08X (%p)", id, targetID, target);
	}

	static void* Destroy(unsigned index, void* object, UInt32 flags)
	{
		if (s_quarantine && kTargets[index].reference) RepairRetiredLink((TESObjectREFR*)object);
		if (!s_quarantine || !(flags & kDeleteFlag)) return s_original[index](object, flags);
		UInt32 id = kTargets[index].reference ? ((TESObjectREFR*)object)->refID : 0;
		void* result = s_original[index](object, flags & ~kDeleteFlag);
		if (kTargets[index].reference) {
			std::lock_guard<std::mutex> lock(s_retiredMutex);
			if (!s_retiredRefs.Add(object, id))
				Log("ref delete: retired registry full, retained reference %08X (%p) is untracked", id, object);
		}
		//a generated leveled base stays readable, the save load teardown reads it from a later actor's
		//leveled extra after freeing it (0x56b0b0 then 0x5656d0)
		unsigned size = kTargets[index].reference ? sizeof(TESObjectREFR) : 0;
		if (size) memset(object, kPoison, size);
		LONG bytes = InterlockedExchangeAdd(&s_poisonedBytes, size) + size;
		LONG count = InterlockedIncrement(&s_quarantined);
		if ((count % 500) == 0) Log("ref delete: %ld objects retained, %ld KB of prefixes poisoned", count, bytes / 1024);
		return result;
	}

	static void* __fastcall Hook0(void* object, void*, UInt32 flags) { Note(0, object, _ReturnAddress()); return Destroy(0, object, flags); }
	static void* __fastcall Hook1(void* object, void*, UInt32 flags) { Note(1, object, _ReturnAddress()); return Destroy(1, object, flags); }
	static void* __fastcall Hook2(void* object, void*, UInt32 flags) { Note(2, object, _ReturnAddress()); return Destroy(2, object, flags); }
	static void* __fastcall Hook3(void* object, void*, UInt32 flags) { Note(3, object, _ReturnAddress()); return Destroy(3, object, flags); }

	static void* __fastcall Hook4(void* object, void*, UInt32 flags)
	{
		Note(4, object, _ReturnAddress());
		return s_original[4](object, flags);
	}

	static UInt32 __fastcall QueueObstacleHook(void* list, void*, TESObjectREFR** entry)
	{
		auto* ref = *entry;
		char by[96], chain[200];
		void* frames[6] = {};
		unsigned count = CaptureStackBackTrace(1, 6, frames, nullptr);
		Caller(_ReturnAddress(), by, sizeof(by));
		CallerChain(frames, count, chain, sizeof(chain));
		Log("obstacle queue: add %08X (%p) base %08X cell %08X list %p thread %lu by %s%s",
			ref->refID, ref, ref->baseForm->refID, ref->parentCell ? ref->parentCell->refID : 0,
			list, GetCurrentThreadId(), by, chain);
		return ThisCall<UInt32>(s_obstacleHooks[0].GetOverwrittenAddr(), list, entry);
	}

	template<unsigned N> static UInt32 __fastcall RemoveObstacleHook(void* list, void*, TESObjectREFR** entry)
	{
		const void* address = *entry;
		UInt32 result = ThisCall<UInt32>(s_obstacleHooks[N].GetOverwrittenAddr(), list, entry);
		const char* reason[] = {"", "opened", "unloaded", "processed"};
		Log("obstacle queue: %s %p list %p thread %lu", reason[N], address, list, GetCurrentThreadId());
		return result;
	}

	static void InstallObstacleWatch()
	{
		//the door queue holds raw references until their 3d is available
		constexpr UInt32 sites[] = {0x6C102D, 0x6C0E7A, 0x6C10D7, 0x6C5419};
		void* hooks[] = {(void*)QueueObstacleHook, (void*)RemoveObstacleHook<1>,
			(void*)RemoveObstacleHook<2>, (void*)RemoveObstacleHook<3>};
		unsigned installed = 0;
		for (; installed < 4; ++installed) {
			if (!s_obstacleHooks[installed].ReplaceCall(sites[installed], (UInt32)hooks[installed])) break;
		}
		if (installed != 4) {
			for (unsigned i = 0; i < installed; ++i) WriteRelCall(sites[i], s_obstacleHooks[i].GetOverwrittenAddr());
			Log("obstacle queue watch: call changed at %08X, hooks restored", sites[installed]);
			return;
		}
		Log("obstacle queue watch: add, open, unload and processing hooks installed");
	}

	void InitHooks()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		Load();
		void* hooks[] = {(void*)Hook0, (void*)Hook1, (void*)Hook2, (void*)Hook3, (void*)Hook4};
		unsigned installed = 0;
		for (unsigned i = 0; i < 5; i++) {
			UInt32* table = (UInt32*)kTargets[i].vtable;
			if (i < 4 && table[kDestructorSlot] != kTargets[i].expected) {
				Log("ref delete watch: %s destructor already changed to %08X, left alone", kTargets[i].name, table[kDestructorSlot]);
				continue;
			}
			s_original[i] = (Dtor)table[kDestructorSlot];
			SafeWrite32(kTargets[i].vtable + kDestructorSlot * 4, (UInt32)hooks[i]);
			Log("ref delete watch: %s destructor at slot %u hooked", kTargets[i].name, kDestructorSlot);
			installed++;
		}
		Log("ref delete watch: %u/5 destructors hooked, actor quarantine %u", installed, s_quarantine ? 1u : 0u);
		InstallObstacleWatch();
	}
}

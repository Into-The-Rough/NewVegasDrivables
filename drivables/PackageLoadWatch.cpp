#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/class_vtbls.h"
#include "drivables/PackageLoadWatch.h"
#include "drivables/WatchMemory.h"
#include "drivables/Log.h"
#include <cstdio>
#include <cstring>

namespace Drivables::PackageLoadWatch
{
	struct LoadContext
	{
		UInt32 actorID;
		const char* slot;
		LONG read;
		int savedType;
	};
	static thread_local LoadContext* s_context;
	static volatile LONG s_nextRead;
	static CallDetour s_factory, s_current, s_interrupt;
	static CallDetour s_finishCurrent, s_finishInterrupt;
	using Factory = TESPackage* (__cdecl*)(int);
	using Reader = void (__thiscall*)(PackageInfo*, BGSLoadFormBuffer*);

	static void Note(const char* stage, TESPackage* package, const LoadContext& context)
	{
		UInt32 vtable = 0, id = 0;
		char type = -1;
		bool readable = package && WatchMemory::Read((UInt32*)package, vtable)
			&& WatchMemory::Read(&package->refID, id) && WatchMemory::Read(&package->type, type);
		if (context.savedType != TESPackage::kPackageType_SearchForAttacker
			&& (!readable || type != TESPackage::kPackageType_SearchForAttacker)) return;
		const char* kind = vtable == kVtbl_TESPackage ? "TESPackage"
			: vtable == kVtbl_SearchPackage ? "SearchPackage" : "unknown";
		const char* status = !readable ? "unreadable"
			: vtable == kVtbl_TESPackage ? "BASE_FOR_SEARCH"
			: vtable == kVtbl_SearchPackage ? "native-search" : "unclassified";
		Log("package load watch: read=%ld %s actor=%08X slot=%s savedType=%d package=%08X at=%p type=%d vtbl=%08X class=%s %s",
			context.read, stage, context.actorID, context.slot, context.savedType, id, package,
			(int)type, vtable, kind, status);
	}

	static TESPackage* __cdecl FactoryHook(int type)
	{
		LoadContext unknown{ 0, "unknown", 0, type };
		LoadContext& context = s_context ? *s_context : unknown;
		TESPackage* package = ((Factory)s_factory.GetOverwrittenAddr())(type);
		context.savedType = type;
		Note("factory", package, context);
		return package;
	}

	static void Read(PackageInfo* info, BGSLoadFormBuffer* buffer, const char* slot, const CallDetour& detour)
	{
		LoadContext context{ 0, slot, InterlockedIncrement(&s_nextRead), -1 };
		if (buffer) WatchMemory::Read(&buffer->refID, context.actorID);
		LoadContext* previous = s_context;
		s_context = &context;
		__try {
			((Reader)detour.GetOverwrittenAddr())(info, buffer);
			TESPackage* package = nullptr;
			if (info) WatchMemory::Read(&info->package, package);
			Note("loaded", package, context);
		}
		__finally {
			s_context = previous;
		}
	}

	static void __fastcall CurrentHook(PackageInfo* info, void*, BGSLoadFormBuffer* buffer)
	{
		Read(info, buffer, "current", s_current);
	}

	static void __fastcall InterruptHook(PackageInfo* info, void*, BGSLoadFormBuffer* buffer)
	{
		Read(info, buffer, "interrupt", s_interrupt);
	}

	static void Finish(PackageInfo* info, BGSLoadFormBuffer* buffer, bool interrupt, const CallDetour& detour)
	{
		UInt32 actorID = 0;
		if (buffer) WatchMemory::Read(&buffer->refID, actorID);
		((Reader)detour.GetOverwrittenAddr())(info, buffer);
		TESPackage* package = nullptr;
		UInt32 vtable = 0, id = 0;
		char type = -1;
		if (!info || !WatchMemory::Read(&info->package, package) || !package
			|| !WatchMemory::Read((UInt32*)package, vtable) || vtable != kVtbl_TESPackage
			|| !WatchMemory::Read(&package->type, type) || type != TESPackage::kPackageType_SearchForAttacker
			|| !WatchMemory::Read(&package->refID, id) || !package->IsCreated()) return;
		//finish-load follows 8c6970's ref acquisition; native stop releases it and resets run-once state
		if (interrupt) {
			auto* process = (MiddleHighProcess*)((UInt8*)info - offsetof(MiddleHighProcess, interruptPackage));
			process->StopInterruptPackage();
		}
		else {
			auto* process = (BaseProcess*)((UInt8*)info - offsetof(BaseProcess, currentPackage));
			process->StopStablePackage();
		}
		Log("package load repair: actor=%08X slot=%s package=%08X cleared malformed saved search",
			actorID, interrupt ? "interrupt" : "current", id);
	}

	static void __fastcall FinishCurrentHook(PackageInfo* info, void*, BGSLoadFormBuffer* buffer)
	{
		Finish(info, buffer, false, s_finishCurrent);
	}

	static void __fastcall FinishInterruptHook(PackageInfo* info, void*, BGSLoadFormBuffer* buffer)
	{
		Finish(info, buffer, true, s_finishInterrupt);
	}

	static unsigned Install(CallDetour& detour, UInt32 site, UInt32 hook, const char* name, const char* mode = "watch")
	{
		if (!detour.ReplaceCall(site, hook)) {
			Log("package load %s: %s at %08X is not E8, left alone", mode, name, site);
			return 0;
		}
		Log("package load %s: %s at %08X chained to %08X", mode, name, site, detour.GetOverwrittenAddr());
		return 1;
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		char exe[MAX_PATH] = {}, path[MAX_PATH + 40];
		DWORD length = GetModuleFileNameA(nullptr, exe, sizeof(exe));
		char* slash = length && length < sizeof(exe) ? strrchr(exe, '\\') : nullptr;
		if (!slash) { Log("package load watch: executable path unavailable"); return; }
		*slash = 0;
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", exe);
#if DRIVABLES_BUILD_MODE == 0
		if (!GetPrivateProfileIntA("Advanced", "bPackageLoadWatch", 1, path)) {
			Log("package load watch: disabled");
		}
		else {
			//8c6730 passes the saved signed type to this cdecl factory before loading package data
			unsigned installed = Install(s_factory, 0x8C679B, (UInt32)FactoryHook, "saved factory");
			//both callers pass PackageInfo in ecx and one load buffer on the stack; 8c6730 ret 4
			installed += Install(s_current, 0x8D0FE8, (UInt32)CurrentHook, "current reader");
			installed += Install(s_interrupt, 0x9274A0, (UInt32)InterruptHook, "interrupt reader");
			Log("package load watch: %u/3 hooks installed; observations only", installed);
		}
#endif
		if (!GetPrivateProfileIntA("Advanced", "bFixSavedSearchPackages", 1, path)) {
			Log("package load repair: disabled");
		}
		else {
			//both e8 sites call 8c6b20(PackageInfo*, buffer), thiscall ret 4, after reference fixups
			unsigned installed = Install(s_finishCurrent, 0x8D1061, (UInt32)FinishCurrentHook, "current finalizer", "repair");
			installed += Install(s_finishInterrupt, 0x927DAE, (UInt32)FinishInterruptHook, "interrupt finalizer", "repair");
			Log("package load repair: %u/2 hooks installed", installed);
		}
	}
}

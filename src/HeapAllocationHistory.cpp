#include <windows.h>
#include <tlhelp32.h>
#include <intrin.h>
#include <cstdio>
#include <cstring>
#include "HeapAllocationHistory.h"
#include "HeapAllocationRecords.h"
#include "drivables/WatchMemory.h"
#include "drivables/Log.h"

//x86 stack capture needs frame pointers through the recorder and hook
#pragma optimize("y", off)

namespace Drivables::HeapAllocationHistory {
	constexpr unsigned kSets = 65536, kRecent = 16384, kWindowBytes = 4096;
	using History = Records<kSets, kRecent>;
	using Allocate = void*(__thiscall*)(void*, unsigned, unsigned);
	using Free = void(__thiscall*)(void*, void*, unsigned);
	//memoryheap slots +8 and +12 take two stack arguments and return with ret 8
	static void** const kAllocateSlot = (void**)0x10A2904;
	static void** const kFreeSlot = (void**)0x10A2908;
	static Allocate s_allocate;
	static Free s_free;
	static History* s_history;
	static SRWLOCK s_lock = SRWLOCK_INIT;
	static volatile LONG s_frozen, s_pending, s_skipped;
	static __declspec(thread) bool s_recording;
	static bool s_allocInstalled, s_freeInstalled;
	static char s_directory[MAX_PATH];

	struct Window {
		unsigned address, length;
		unsigned char readable[kWindowBytes / 64];
		unsigned char bytes[kWindowBytes];
	};

	struct Snapshot {
		unsigned magic, version, headerBytes, recordBytes, sets, recentCount;
		unsigned pid, tick, heap, block, preceding, base, extent;
		unsigned allocInstalled, freeInstalled, allocSlot, freeSlot, skipped;
		char reason[128];
		Window windows[2];
	};

	static Snapshot s_snapshot;
	static_assert(sizeof(Event) == 40 && sizeof(Allocation) == 96 && sizeof(Recent) == 56);

	__declspec(noinline) static void Note(void* heap, void* address, unsigned size, bool freeing, void* caller)
	{
		if (!address || InterlockedCompareExchange(&s_frozen, 0, 0)) return;
		if (s_recording) {
			InterlockedIncrement(&s_skipped);
			return;
		}
		s_recording = true;
		Event event = {};
		event.thread = GetCurrentThreadId();
		event.tick = GetTickCount();
		event.stack[0] = (unsigned)caller;
		CaptureStackBackTrace(2, kStackDepth - 1, (void**)(event.stack + 1), nullptr);
		AcquireSRWLockExclusive(&s_lock);
		if (!s_frozen) s_history->Record((unsigned)heap, (unsigned)address, size, freeing, event);
		ReleaseSRWLockExclusive(&s_lock);
		s_recording = false;
	}

	static void* __fastcall AllocateHook(void* heap, void*, unsigned size, unsigned alignment)
	{
		void* address = s_allocate(heap, size, alignment);
		Note(heap, address, size, false, _ReturnAddress());
		return address;
	}

	static void __fastcall FreeHook(void* heap, void*, void* address, unsigned alignment)
	{
		//record the attempt before the engine can reuse the address or fault in unlink
		Note(heap, address, 0, true, _ReturnAddress());
		s_free(heap, address, alignment);
	}

	static bool Install(void** slot, void* hook, void** original)
	{
		DWORD protection = 0;
		if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection)) return false;
		*original = *slot;
		bool installed = *original && *original != hook
			&& InterlockedCompareExchangePointer(slot, hook, *original) == *original;
		DWORD ignored = 0;
		VirtualProtect(slot, sizeof(void*), protection, &ignored);
		return installed;
	}

	void Init(const char* gameDirectory)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (s_history) return;
		s_history = (History*)VirtualAlloc(nullptr, sizeof(History), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		if (!s_history) {
			Log("heap history: allocation failed, %u bytes", (unsigned)sizeof(History));
			return;
		}
		_snprintf_s(s_directory, sizeof(s_directory), _TRUNCATE, "%s\\DrivablesHeapCaptures", gameDirectory);
		s_allocInstalled = Install(kAllocateSlot, (void*)AllocateHook, (void**)&s_allocate);
		s_freeInstalled = Install(kFreeSlot, (void*)FreeHook, (void**)&s_free);
		Log("heap history: %u bytes, %u address slots, %u recent events, alloc hook %u -> %p free hook %u -> %p",
			(unsigned)sizeof(History), kSets * 4, kRecent, s_allocInstalled, s_allocate, s_freeInstalled, s_free);
		Log("heap history: bounded retention, pre-install allocations and bypassed hooks are unknown; frees are attempts, stacks may be partial");
	}

	static void CopyWindow(Window& window, unsigned start, unsigned base, unsigned extent)
	{
		window.address = start;
		if (!WatchMemory::Contains(base, extent, start, 1)) return;
		window.length = extent - (start - base);
		if (window.length > kWindowBytes) window.length = kWindowBytes;
		for (unsigned i = 0; i < window.length; i += 64) {
			unsigned count = window.length - i < 64 ? window.length - i : 64;
			window.readable[i / 64] = WatchMemory::Copy((void*)(start + i), window.bytes + i, count);
		}
	}

	void Capture(unsigned heap, unsigned block, unsigned preceding, unsigned base, unsigned extent, const char* reason)
	{
		if (!s_history) return;
		AcquireSRWLockExclusive(&s_lock);
		if (s_frozen) {
			ReleaseSRWLockExclusive(&s_lock);
			return;
		}
		InterlockedExchange(&s_frozen, 1);
		ReleaseSRWLockExclusive(&s_lock);
		s_snapshot.magic = 0x48565044;
		s_snapshot.version = 1;
		s_snapshot.headerBytes = sizeof(Snapshot);
		s_snapshot.recordBytes = sizeof(History);
		s_snapshot.sets = kSets;
		s_snapshot.recentCount = kRecent;
		s_snapshot.pid = GetCurrentProcessId();
		s_snapshot.tick = GetTickCount();
		s_snapshot.heap = heap;
		s_snapshot.block = block;
		s_snapshot.preceding = preceding;
		s_snapshot.base = base;
		s_snapshot.extent = extent;
		s_snapshot.allocInstalled = s_allocInstalled;
		s_snapshot.freeInstalled = s_freeInstalled;
		s_snapshot.allocSlot = (unsigned)*kAllocateSlot;
		s_snapshot.freeSlot = (unsigned)*kFreeSlot;
		s_snapshot.skipped = InterlockedCompareExchange(&s_skipped, 0, 0);
		strncpy_s(s_snapshot.reason, reason, _TRUNCATE);
		unsigned start = block;
		if (WatchMemory::Contains(base, extent, block, 1)) start -= block - base < 2048 ? block - base : 2048;
		CopyWindow(s_snapshot.windows[0], start, base, extent);
		if (preceding) CopyWindow(s_snapshot.windows[1], preceding, base, extent);
		InterlockedExchange(&s_pending, 1);
	}

	static void PrintEvent(FILE* out, const char* kind, const Event& event)
	{
		fprintf(out, "%s sequence=%llu tick=%u thread=%u stack=", kind, event.sequence, event.tick, event.thread);
		for (unsigned address : event.stack) fprintf(out, "%08X ", address);
		fprintf(out, "\n");
	}

	static void PrintAllocation(FILE* out, const char* name, unsigned block)
	{
		fprintf(out, "%s header=%08X payload=%08X\n", name, block, block ? block + 8 : 0);
		const Allocation* record = block ? s_history->Find(s_snapshot.heap, block + 8) : nullptr;
		if (!record) {
			fprintf(out, "No retained history; not evidence of no allocation.\n");
			return;
		}
		fprintf(out, "requested=%u state=%u (1 allocated, 2 free attempted)\n", record->size, record->state);
		PrintEvent(out, "allocation", record->allocated);
		PrintEvent(out, "latest free attempt (may precede this allocation)", record->freed);
	}

	void Flush()
	{
		if (InterlockedCompareExchange(&s_pending, 2, 1) != 1) return;
		CreateDirectoryA(s_directory, nullptr);
		SYSTEMTIME time;
		GetLocalTime(&time);
		char stem[MAX_PATH], path[MAX_PATH];
		_snprintf_s(stem, sizeof(stem), _TRUNCATE, "%s\\heap_%04u%02u%02u_%02u%02u%02u_%u",
			s_directory, time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, s_snapshot.pid);
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s.bin", stem);
		HANDLE file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		DWORD written = 0;
		bool saved = file != INVALID_HANDLE_VALUE;
		if (saved) {
			saved = WriteFile(file, &s_snapshot, sizeof(s_snapshot), &written, nullptr) && written == sizeof(s_snapshot);
			if (saved) saved = WriteFile(file, s_history, sizeof(History), &written, nullptr) && written == sizeof(History);
			if (saved) saved = FlushFileBuffers(file) != 0;
			CloseHandle(file);
		}
		Log("heap history: first damage capture %s: %s", saved ? "saved" : "FAILED", path);
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s.txt", stem);
		FILE* out = nullptr;
		fopen_s(&out, path, "wx");
		if (!out) {
			Log("heap history: could not write report %s", path);
			return;
		}
		fprintf(out, "Heap history v1. First observed damage, not the write that caused it.\n");
		fprintf(out, "reason=%s heap=%08X block=%08X tick=%u pid=%u\n", s_snapshot.reason,
			s_snapshot.heap, s_snapshot.block, s_snapshot.tick, s_snapshot.pid);
		fprintf(out, "events=%llu evictions=%llu liveEvictions=%llu unknownFrees=%llu repeatedFrees=%llu liveReplacements=%llu recursiveSkips=%u\n",
			s_history->sequence, s_history->evictions, s_history->liveEvictions, s_history->unknownFrees,
			s_history->repeatedFrees, s_history->liveReplacements, s_snapshot.skipped);
		fprintf(out, "allocatedHook=%u freeHook=%u currentSlots=%08X/%08X\n", s_snapshot.allocInstalled,
			s_snapshot.freeInstalled, s_snapshot.allocSlot, s_snapshot.freeSlot);
		fprintf(out, "Missing/pre-install/evicted/bypassed records are unknown. Free events precede the engine call and do not prove completion.\n");
		fprintf(out, "Memory windows were copied under the watched heap lock. Histories can omit calls in flight. Modules below were enumerated after releasing the heap lock.\n");
		PrintAllocation(out, "damaged block", s_snapshot.block);
		PrintAllocation(out, "predecessor reached by forward walk", s_snapshot.preceding);
		HANDLE modules = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
		if (modules != INVALID_HANDLE_VALUE) {
			MODULEENTRY32 entry = {};
			entry.dwSize = sizeof(entry);
			if (Module32First(modules, &entry)) do {
					fprintf(out, "module %08X %08X %s\n", (unsigned)entry.modBaseAddr, entry.modBaseSize, entry.szExePath);
				} while (Module32Next(modules, &entry));
			CloseHandle(modules);
		} else fprintf(out, "Module enumeration failed: %lu\n", GetLastError());
		fclose(out);
		Log("heap history: report %s; history frozen after first damage", path);
	}
}

#pragma optimize("", on)

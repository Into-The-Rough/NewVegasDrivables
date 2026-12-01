#include <windows.h>
#include <cstdio>
#include <cstring>
#include "drivables/HeapWatch.h"
#include "drivables/WatchMemory.h"
#include "internal/base_defs.h"
#include "drivables/Log.h"
#include "src/HeapAllocationHistory.h"

namespace Drivables::HeapWatch
{
	//MemoryManager at 0x11F6238: heap count ushort at +2, heap pointer array at +8
	constexpr UInt32 kMemoryManager = 0x11F6238;
	constexpr UInt32 kMemoryHeapVtbl = 0x10A28FC;
	//block header: prev block at +0, flags in the top nibble and size in the low 28 bits at +4, payload at +8
	constexpr UInt32 kSizeMask = 0xFFFFFFF;
	constexpr UInt32 kFreeFlag = 0x40000000;
	//AbstractHeap: granularity [2], top offset [9], base [12], block count [13], first [14], last [15], lock at +8408
	constexpr unsigned kGranularity = 2, kTop = 9, kBase = 12, kCount = 13, kFirst = 14, kLast = 15;
	constexpr unsigned kLockOffset = 8408;
	constexpr unsigned kMaxHeaps = 16;
	constexpr unsigned kDumpBefore = 256, kDumpAfter = 64;

	//free blocks also sit in size bins: 1024 lists at [17..] as head and tail pairs plus a big
	//bin at [2066], linked by prev at +8 and next at +12 inside the block. a double free links
	//a block twice and the unlink later walks garbage, which the physical chain never shows
	constexpr unsigned kBinFirst = 17, kBinCount = 1024, kBigBin = 2066, kFreeCount = 16;
	constexpr unsigned kBinsPerFrame = 64;
	constexpr unsigned kKnown = 16;
	//a damaged header hides the block after it, which is found again by the back link it still carries within this far
	constexpr UInt32 kResync = 0x10000;
	struct Watch {
		UInt32* heap;
		UInt32* cursor;
		UInt32 walked;
		bool reported;
		bool announced;
		unsigned bin;
		bool binsReported;
		UInt32 known[kKnown];
		unsigned knownCount;
	};
	//references the plugin has asked the engine to remove, and the whole walks owed once one is destroyed
	constexpr unsigned kExpected = 32, kSweepFrames = 3;
	static volatile LONG s_expected[kExpected];
	static volatile LONG s_sweeps, s_sweepRef;
	static Watch s_watch[kMaxHeaps];
	static unsigned s_heaps;
	static unsigned s_blocksPerFrame;
	static bool s_enabled, s_loaded;
	static UInt32 s_exeLow, s_exeHigh;

	static void Load()
	{
		s_loaded = true;
		char exePath[MAX_PATH] = {}, path[MAX_PATH + 40];
		DWORD length = GetModuleFileNameA(nullptr, exePath, sizeof(exePath));
		if (!length || length >= sizeof(exePath)) return;
		char* slash = strrchr(exePath, '\\');
		if (!slash) return;
		*slash = 0;
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", exePath);
		s_enabled = GetPrivateProfileIntA("Advanced", "bHeapWatch", 1, path) != 0;
		int blocks = GetPrivateProfileIntA("Advanced", "iHeapWatchBlocks", 4000, path);
		s_blocksPerFrame = blocks < 100 ? 100 : blocks > 100000 ? 100000 : (unsigned)blocks;
		HMODULE exe = GetModuleHandleA(nullptr);
		IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)((UInt8*)exe + ((IMAGE_DOS_HEADER*)exe)->e_lfanew);
		s_exeLow = (UInt32)exe;
		s_exeHigh = s_exeLow + nt->OptionalHeader.SizeOfImage;
		if (!s_enabled) return;
		UInt8* manager = (UInt8*)kMemoryManager;
		unsigned count = *(UInt16*)(manager + 2);
		UInt32** heaps = *(UInt32***)(manager + 8);
		for (unsigned i = 0; i < count && s_heaps < kMaxHeaps; i++) {
			UInt32* heap = heaps[i];
			if (heap && *heap == kMemoryHeapVtbl) {
				s_watch[s_heaps] = {};
				s_watch[s_heaps++].heap = heap;
			}
		}
		Log("heap watch: %u memory heaps of %u, %u blocks per frame", s_heaps, count, s_blocksPerFrame);
		if (s_heaps) HeapAllocationHistory::Init(exePath);
	}

	static bool InExe(UInt32 address, unsigned bytes)
	{
		return WatchMemory::Contains(s_exeLow, s_exeHigh - s_exeLow, address, bytes);
	}

	//msvc rtti: the complete object locator sits one slot before the vtable, its type descriptor carries the name
	static void ClassName(UInt32 vtbl, char* name, unsigned size)
	{
		name[0] = 0;
		UInt32 locator = 0, descriptor = 0;
		if (vtbl < 4 || !InExe(vtbl - 4, 4) || !WatchMemory::Read((UInt32*)(vtbl - 4), locator)) return;
		if (!InExe(locator, 16) || !WatchMemory::Read((UInt32*)(locator + 12), descriptor)) return;
		if (!InExe(descriptor, 9)) return;
		for (unsigned i = 0; i + 1 < size; i++) {
			char ch = 0;
			UInt32 address = descriptor + 8 + i;
			if (!InExe(address, 1) || !WatchMemory::Read((char*)address, ch)) break;
			name[i] = ch;
			name[i + 1] = 0;
			if (!ch) break;
		}
	}

	//32 bytes a line with the address, printable ascii alongside so a path or a name shows itself
	static void Dump(const UInt8* from, unsigned count)
	{
		for (unsigned line = 0; line < count; line += 32) {
			char hex[80], text[40];
			UInt8 bytes[32];
			unsigned width = count - line < 32 ? count - line : 32;
			if (!WatchMemory::Copy(from + line, bytes, width)) {
				Log("heap watch: %p unreadable (%u bytes)", from + line, width);
				continue;
			}
			unsigned n = 0;
			for (unsigned i = 0; i < width; i++) {
				n += sprintf_s(hex + n, sizeof(hex) - n, "%02X", bytes[i]);
				text[i] = bytes[i] >= 0x20 && bytes[i] < 0x7F ? (char)bytes[i] : '.';
			}
			text[width] = 0;
			Log("heap watch: %p %s %s", from + line, hex, text);
		}
	}

	static void Report(Watch& w, UInt32* block, const char* why, UInt32* preceding = nullptr)
	{
		for (unsigned i = 0; i < w.knownCount; i++)
			if (w.known[i] == (UInt32)block) return;
		if (w.knownCount == kKnown) {
			w.reported = true;
			return;
		}
		w.known[w.knownCount++] = (UInt32)block;
		HeapAllocationHistory::Capture((UInt32)w.heap, (UInt32)block, (UInt32)preceding,
			w.heap[kBase], w.heap[kTop], why);
		Log("heap watch: %s, heap %p block %u at %p", why, w.heap, w.walked, block);
		UInt32 base = w.heap[kBase], bytes = w.heap[kTop], at = (UInt32)block;
		UInt32 header[2];
		if (!WatchMemory::Contains(base, bytes, at, sizeof(header))
			|| !WatchMemory::Copy(block, header, sizeof(header))) {
			Log("heap watch: header unavailable; base %08X extent %08X", base, bytes);
			return;
		}
		Log("heap watch: header %08X %08X (prev %p size %u free %u) range %08X-%08X",
			header[0], header[1], (void*)header[0], header[1] & kSizeMask,
			(header[1] & kFreeFlag) ? 1u : 0u, base, base + bytes);
		unsigned before = at - base < kDumpBefore ? at - base : kDumpBefore;
		unsigned after = bytes - (at - base) < kDumpAfter ? bytes - (at - base) : kDumpAfter;
		Dump((const UInt8*)(at - before), before + after);
		UInt32 prev[6];
		UInt32 previous = (UInt32)preceding;
		if (previous && previous <= at && at - previous >= sizeof(prev)
			&& WatchMemory::Contains(base, bytes, previous, sizeof(prev))
			&& WatchMemory::Copy((void*)previous, prev, sizeof(prev))) {
			UInt32 size = prev[1] & kSizeMask;
			char name[128];
			ClassName(prev[2], name, sizeof(name));
			Log("heap watch: preceding block %p size %u free %u payload %08X %08X %08X %08X %s%s",
				(void*)previous, size, (prev[1] & kFreeFlag) ? 1u : 0u, prev[2], prev[3], prev[4], prev[5],
				name[0] ? "class " : "", name);
		}
	}

	//a cursor left between frames may have been swallowed by a coalesce, so its prev link must still reach it
	static bool CursorValid(const Watch& w)
	{
		UInt32 base = w.heap[kBase], bytes = w.heap[kTop];
		UInt32 at = (UInt32)w.cursor;
		UInt32 prev = 0, size = 0;
		if (!WatchMemory::Contains(base, bytes, at, 8) || !WatchMemory::Read(w.cursor, prev)) return false;
		if (!WatchMemory::Contains(base, bytes, prev, 8) || prev > at || at - prev < 8) return false;
		return WatchMemory::Read((UInt32*)(prev + 4), size) && (size & kSizeMask) == at - prev - 8;
	}

	//the block after a damaged one still links back to it
	static UInt32* Resync(const Watch& w, UInt32 from)
	{
		UInt32 base = w.heap[kBase], bytes = w.heap[kTop];
		UInt32 step = w.heap[kGranularity] ? w.heap[kGranularity] : 4;
		for (UInt32 at = from + 8; at - from <= kResync && WatchMemory::Contains(base, bytes, at, 8); at += step) {
			UInt32 prev = 0;
			if (WatchMemory::Read((UInt32*)at, prev) && prev == from) return (UInt32*)at;
		}
		return nullptr;
	}

	static void Walk(Watch& w, unsigned budget)
	{
		CRITICAL_SECTION* lock = (CRITICAL_SECTION*)((UInt8*)w.heap + kLockOffset);
		EnterCriticalSection(lock);
		UInt32 granularity = w.heap[kGranularity];
		UInt32 base = w.heap[kBase], bytes = w.heap[kTop], end = base + bytes;
		UInt32* last = (UInt32*)w.heap[kLast];
		if (w.cursor && !CursorValid(w)) { w.cursor = nullptr; w.walked = 0; }
		UInt32* block = w.cursor ? w.cursor : (UInt32*)w.heap[kFirst];
		for (unsigned n = 0; n < budget && block; n++, w.walked++) {
			UInt32 at = (UInt32)block;
			if (!WatchMemory::Contains(base, bytes, at, 8)) { Report(w, block, "block outside the heap"); block = nullptr; break; }
			UInt32 flags = 0;
			if (!WatchMemory::Read(block + 1, flags)) {
				Report(w, block, "unreadable block header");
				block = Resync(w, at);
				continue;
			}
			UInt32 size = flags & kSizeMask;
			if (granularity && size % granularity) {
				Report(w, block, "size off the granularity");
				block = Resync(w, at);
				continue;
			}
			if (size > end - at - 8) {
				Report(w, block, "block runs past the heap top");
				block = Resync(w, at);
				continue;
			}
			UInt32 next = at + size + 8;
			if (block == last) {
				if (next != end) Report(w, block, "last block does not end at the heap top");
				block = nullptr;
				if (!w.announced) { w.announced = true; Log("heap watch: heap %p first pass complete, %u blocks, heap count field %u", w.heap, w.walked + 1, w.heap[kCount]); }
				w.walked = 0;
				break;
			}
			if (!WatchMemory::Contains(base, bytes, next, 8)) {
				Report(w, block, "next block header past the heap top");
				block = Resync(w, at);
				continue;
			}
			UInt32 prev = 0;
			if (!WatchMemory::Read((UInt32*)next, prev) || prev != at) {
				Report(w, (UInt32*)next, "prev link does not point back", block);
				UInt32* beyond = Resync(w, at);
				block = beyond ? beyond : Resync(w, next);
				continue;
			}
			block = (UInt32*)next;
		}
		w.cursor = block;
		LeaveCriticalSection(lock);
	}

	static void WalkBins(Watch& w)
	{
		UInt32 granularity = w.heap[kGranularity];
		UInt32 base = w.heap[kBase], bytes = w.heap[kTop];
		UInt32 limit = w.heap[kFreeCount];
		if (limit > bytes / 16) limit = bytes / 16;
		unsigned known = w.knownCount;
		for (unsigned n = 0; n < kBinsPerFrame && w.knownCount == known && !w.reported; n++) {
			unsigned bin = w.bin;
			w.bin = (w.bin + 1) % (kBinCount + 1);
			UInt32* list = bin < kBinCount ? &w.heap[kBinFirst + 2 * bin] : &w.heap[kBigBin];
			UInt32* node = (UInt32*)list[0];
			UInt32* prev = nullptr;
			UInt32 steps = 0;
			while (node) {
				UInt32 at = (UInt32)node;
				char why[96];
				if (!WatchMemory::Contains(base, bytes, at, 16)) { sprintf_s(why, "free list bin %u node outside the heap", bin); Report(w, node, why); return; }
				UInt32 header[4];
				if (!WatchMemory::Copy(node, header, sizeof(header))) { sprintf_s(why, "free list bin %u unreadable node", bin); Report(w, node, why); return; }
				UInt32 size = header[1] & kSizeMask;
				if (!(header[1] & kFreeFlag)) { sprintf_s(why, "free list bin %u node not marked free", bin); Report(w, node, why); return; }
				if (granularity && (bin < kBinCount ? size / granularity - 1 != bin : size / granularity - 1 < kBinCount)) {
					sprintf_s(why, "free list bin %u node size %u belongs elsewhere", bin, size); Report(w, node, why); return;
				}
				if ((UInt32*)header[2] != prev) { sprintf_s(why, "free list bin %u prev link broken", bin); Report(w, node, why); return; }
				if (++steps > limit) { sprintf_s(why, "free list bin %u exceeds %u free blocks", bin, limit); Report(w, node, why); return; }
				prev = node;
				node = (UInt32*)header[3];
			}
			if (prev != (UInt32*)list[1]) {
				char why[96];
				sprintf_s(why, "free list bin %u tail %p does not end the list", bin, (void*)list[1]);
				Report(w, prev ? prev : (UInt32*)list[1], why);
				return;
			}
		}
	}

	//every block of every heap in one go, a hitch taken only around a removal the plugin asked for
	static void Sweep(const char* why, UInt32 refID)
	{
		LARGE_INTEGER began, ended, frequency;
		QueryPerformanceCounter(&began);
		unsigned blocks = 0, found = 0;
		for (unsigned i = 0; i < s_heaps; i++) {
			Watch& w = s_watch[i];
			if (w.reported) continue;
			unsigned known = w.knownCount;
			w.cursor = nullptr;
			w.walked = 0;
			Walk(w, 0xFFFFFFFF);
			blocks += w.heap[kCount];
			found += w.knownCount - known;
		}
		QueryPerformanceCounter(&ended);
		QueryPerformanceFrequency(&frequency);
		Log("heap watch: whole walk %s %08X, about %u blocks, %u newly damaged, %.1f ms", why, refID, blocks, found,
			(ended.QuadPart - began.QuadPart) * 1000.0 / frequency.QuadPart);
	}

	void Update()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!s_loaded) Load();
		if (!s_enabled) return;
		if (s_sweeps > 0) {
			InterlockedDecrement(&s_sweeps);
			Sweep("after the destruction of", (UInt32)s_sweepRef);
		}
		for (unsigned i = 0; i < s_heaps; i++) {
			Watch& w = s_watch[i];
			if (w.reported) continue;
			Walk(w, s_blocksPerFrame);
			if (w.binsReported) continue;
			CRITICAL_SECTION* lock = (CRITICAL_SECTION*)((UInt8*)w.heap + kLockOffset);
			EnterCriticalSection(lock);
			unsigned known = w.knownCount;
			WalkBins(w);
			w.binsReported = w.knownCount != known;
			LeaveCriticalSection(lock);
		}
		HeapAllocationHistory::Flush();
	}

	void Expect(unsigned refID)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!s_loaded) Load();
		if (!s_enabled || !refID) return;
		for (unsigned i = 0; i < kExpected; i++)
			if (!InterlockedCompareExchange(&s_expected[i], (LONG)refID, 0)) break;
		Sweep("before the removal of", refID);
		HeapAllocationHistory::Flush();
	}

	void Destroyed(unsigned refID)
	{
		if (!s_enabled || !refID) return;
		for (unsigned i = 0; i < kExpected; i++)
			if (InterlockedCompareExchange(&s_expected[i], 0, (LONG)refID) == (LONG)refID) {
				InterlockedExchange(&s_sweepRef, (LONG)refID);
				InterlockedExchange(&s_sweeps, kSweepFrames);
				return;
			}
	}
}

#include "nvse/GameAPI.h"
#include "internal/xinput.h"
#include <cstring>
#include "PadOwnership.h"
#include "Log.h"

namespace Drivables::PadOwnership
{
	typedef DWORD (WINAPI* GetStateFn)(DWORD, XINPUT_GAMEPAD_EX*);

	//xinput1_3 ordinals: 2 XInputGetState, 100 XInputGetStateEx (the guide-button
	//variant JIP calls). overlays and wrappers may already patch these exports
	constexpr WORD kOrdinals[2] = { 2, 100 };
	static GetStateFn s_original[2] = {};
	static BYTE* s_trampolines = nullptr;
	static bool s_installed = false;
	static DWORD s_mainThread = 0;
	static volatile LONG s_consumed = 0;
	static volatile LONG s_claimed = 0;
	static XINPUT_GAMEPAD_EX s_raw{};
	static volatile LONG s_rawFresh = 0;
	static thread_local unsigned s_depth = 0;
	static thread_local bool s_captured = false;

	static void Filter(DWORD index, XINPUT_GAMEPAD_EX* state, DWORD result, bool captureRaw)
	{
		if (result != ERROR_SUCCESS || index != 0 || !state) return;
		if (captureRaw && GetCurrentThreadId() == s_mainThread) {
			std::memcpy(&s_raw, state, sizeof(s_raw));
			InterlockedExchange(&s_rawFresh, 1);
		}
		if (s_claimed) {
			state->wButtons = 0;
			state->bLeftTrigger = state->bRightTrigger = 0;
			state->sThumbLX = state->sThumbLY = state->sThumbRX = state->sThumbRY = 0;
			return;
		}
		WORD consumed = (WORD)s_consumed;
		if (consumed) state->wButtons &= ~consumed;
	}

	template<unsigned Slot>
	static DWORD WINAPI GetStateHook(DWORD index, XINPUT_GAMEPAD_EX* state)
	{
		unsigned depth = s_depth++;
		if (depth == 0) s_captured = false;
		DWORD result = s_original[Slot](index, state);
		bool capture = !s_captured;
		Filter(index, state, result, capture);
		if (capture && result == ERROR_SUCCESS && index == 0 && state) s_captured = true;
		s_depth = depth;
		return result;
	}

	static const void* kHooks[2] = { (const void*)&GetStateHook<0>, (const void*)&GetStateHook<1> };

	static bool Readable(const void* address, size_t size)
	{
		MEMORY_BASIC_INFORMATION info{};
		if (!address || !VirtualQuery(address, &info, sizeof(info)) || info.State != MEM_COMMIT) return false;
		if (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
		size_t offset = (size_t)((const BYTE*)address - (const BYTE*)info.BaseAddress);
		return offset <= info.RegionSize && size <= info.RegionSize - offset;
	}

	static bool AllBytes(const BYTE* bytes, unsigned count, BYTE value)
	{
		for (unsigned i = 0; i < count; i++)
			if (bytes[i] != value) return false;
		return true;
	}

	static unsigned PrologueLength(const BYTE* entry)
	{
		if (Readable(entry, 5) && entry[0] == 0x8B && entry[1] == 0xFF && entry[2] == 0x55 && entry[3] == 0x8B && entry[4] == 0xEC)
			return 5;
		if (Readable(entry, 6) && entry[0] == 0x55 && entry[1] == 0x8B && entry[2] == 0xEC && entry[3] == 0x83 && entry[4] == 0xEC)
			return 6;
		if (Readable(entry, 9) && entry[0] == 0x55 && entry[1] == 0x8B && entry[2] == 0xEC && entry[3] == 0x81 && entry[4] == 0xEC)
			return 9;
		if (Readable(entry, 5) && entry[0] == 0x55 && entry[1] == 0x8B && entry[2] == 0xEC) {
			if (entry[3] == 0x6A) return 5;
			if (entry[3] >= 0x50 && entry[3] <= 0x57 && entry[4] >= 0x50 && entry[4] <= 0x57) return 5;
		}
		return 0;
	}

	static bool ChainRelJumpAt(BYTE* site, const void* target)
	{
		DWORD protect;
		if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &protect)) return false;
		SInt32 rel = (SInt32)((UInt32)target - (UInt32)(site + 5));
		InterlockedExchange((volatile LONG*)(site + 1), rel);
		VirtualProtect(site, 5, protect, &protect);
		FlushInstructionCache(GetCurrentProcess(), site, 5);
		return true;
	}

	static bool WriteRelJumpAt(BYTE* site, const void* target, unsigned span)
	{
		DWORD protect;
		if (!VirtualProtect(site, span, PAGE_EXECUTE_READWRITE, &protect)) return false;
		site[0] = 0xE9;
		*(SInt32*)(site + 1) = (SInt32)((UInt32)target - (UInt32)(site + 5));
		for (unsigned i = 5; i < span; i++) site[i] = 0x90;
		VirtualProtect(site, span, protect, &protect);
		FlushInstructionCache(GetCurrentProcess(), site, span);
		return true;
	}

	static bool HookEntry(unsigned slot, BYTE* entry, const void* hook, const char*& kind)
	{
		if (!Readable(entry, 5)) return false;
		//existing five-byte jmp detour (steam overlay, minhook, detours, wrappers)
		if (entry[0] == 0xE9) {
			UInt32 previous = (UInt32)(entry + 5) + *(SInt32*)(entry + 1);
			if (!previous || previous == (UInt32)hook) return false;
			s_original[slot] = (GetStateFn)previous;
			MemoryBarrier();
			if (!ChainRelJumpAt(entry, hook)) return false;
			kind = "jmp chain";
			return true;
		}
		//existing short jump into a five-byte jmp stub (hot-patch)
		if (entry[0] == 0xEB) {
			BYTE* stub = entry + 2 + (SInt8)entry[1];
			if (Readable(stub, 5) && stub[0] == 0xE9) {
				UInt32 previous = (UInt32)(stub + 5) + *(SInt32*)(stub + 1);
				if (!previous || previous == (UInt32)hook) return false;
				s_original[slot] = (GetStateFn)previous;
				MemoryBarrier();
				if (!ChainRelJumpAt(stub, hook)) return false;
				kind = "hot-patch chain";
				return true;
			}
		}
		//stock microsoft or wine/proton hot-patch layout: five int3 or nop then mov edi, edi
		if (entry[0] == 0x8B && entry[1] == 0xFF && Readable(entry - 5, 7)
			&& (AllBytes(entry - 5, 5, 0xCC) || AllBytes(entry - 5, 5, 0x90))) {
			s_original[slot] = (GetStateFn)(entry + 2);
			MemoryBarrier();
			DWORD protect;
			if (!VirtualProtect(entry - 5, 7, PAGE_EXECUTE_READWRITE, &protect)) return false;
			entry[-5] = 0xE9;
			*(SInt32*)(entry - 4) = (SInt32)((UInt32)hook - (UInt32)entry);
			//the two-byte short jump back into the padding is one aligned write
			*(volatile WORD*)entry = 0xF9EB;
			VirtualProtect(entry - 5, 7, protect, &protect);
			FlushInstructionCache(GetCurrentProcess(), entry - 5, 7);
			kind = "hot-patch";
			return true;
		}
		//indirect jump thunk: jmp dword ptr [addr]
		if (Readable(entry, 6) && entry[0] == 0xFF && entry[1] == 0x25) {
			const GetStateFn* indirect = *(const GetStateFn* const*)(entry + 2);
			if (Readable(indirect, sizeof(GetStateFn)) && *indirect && (UInt32)*indirect != (UInt32)hook) {
				s_original[slot] = *indirect;
				MemoryBarrier();
				if (!WriteRelJumpAt(entry, hook, 6)) return false;
				kind = "indirect jmp chain";
				return true;
			}
		}
		//push imm32; ret trampoline
		if (Readable(entry, 6) && entry[0] == 0x68 && entry[5] == 0xC3) {
			UInt32 previous = *(UInt32*)(entry + 1);
			if (previous && previous != (UInt32)hook) {
				s_original[slot] = (GetStateFn)previous;
				MemoryBarrier();
				if (!WriteRelJumpAt(entry, hook, 6)) return false;
				kind = "push-ret chain";
				return true;
			}
		}
		//unpadded wrapper prologue relocated into a small executable trampoline
		unsigned prefix = PrologueLength(entry);
		if (prefix) {
			if (!s_trampolines)
				s_trampolines = (BYTE*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
			if (!s_trampolines) return false;
			BYTE* tramp = s_trampolines + slot * 32;
			std::memcpy(tramp, entry, prefix);
			tramp[prefix] = 0xE9;
			*(SInt32*)(tramp + prefix + 1) = (SInt32)((UInt32)(entry + prefix) - (UInt32)(tramp + prefix + 5));
			FlushInstructionCache(GetCurrentProcess(), tramp, prefix + 5);
			s_original[slot] = (GetStateFn)tramp;
			MemoryBarrier();
			if (!WriteRelJumpAt(entry, hook, prefix)) return false;
			kind = "trampoline";
			return true;
		}
		return false;
	}

	bool Install()
	{
		if (s_installed) return true;
		s_mainThread = GetCurrentThreadId();
		HMODULE xinput = GetModuleHandleA("XINPUT1_3");
		if (!xinput) {
			Log("pad ownership: xinput1_3 not loaded, fixed pad buttons stay shared");
			return false;
		}
		BYTE* entries[2] = {};
		unsigned hooked = 0;
		for (unsigned i = 0; i < 2; i++) {
			entries[i] = (BYTE*)GetProcAddress(xinput, MAKEINTRESOURCEA(kOrdinals[i]));
			if (!entries[i]) {
				Log("pad ownership: xinput ordinal %u missing", kOrdinals[i]);
				continue;
			}
			if (i == 1 && entries[1] == entries[0]) {
				Log("pad ownership: xinput ordinal %u aliases ordinal %u at %p", kOrdinals[1], kOrdinals[0], entries[1]);
				continue;
			}
			const char* kind = nullptr;
			if (HookEntry(i, entries[i], kHooks[i], kind)) {
				hooked++;
				Log("pad ownership: xinput ordinal %u at %p hooked (%s)", kOrdinals[i], entries[i], kind);
			} else if (Readable(entries[i], 8)) {
				Log("pad ownership: xinput ordinal %u at %p unsupported layout %02X %02X %02X %02X %02X %02X %02X %02X",
					kOrdinals[i], entries[i], entries[i][0], entries[i][1], entries[i][2], entries[i][3],
					entries[i][4], entries[i][5], entries[i][6], entries[i][7]);
			} else {
				Log("pad ownership: xinput ordinal %u at %p unreadable", kOrdinals[i], entries[i]);
			}
		}
		s_installed = hooked > 0;
		if (!s_installed) Log("pad ownership: no xinput export hooked, fixed pad buttons stay shared");
		return s_installed;
	}

	bool Installed() { return s_installed; }

	void SetConsumed(unsigned short buttons)
	{
		InterlockedExchange(&s_consumed, s_installed ? buttons : 0);
	}

	void SetClaimed(bool claimed)
	{
		InterlockedExchange(&s_claimed, s_installed && claimed ? 1 : 0);
	}

	bool RawPad(XINPUT_GAMEPAD_EX& out)
	{
		if (!s_installed || !InterlockedExchange(&s_rawFresh, 0)) return false;
		out = s_raw;
		return true;
	}
}

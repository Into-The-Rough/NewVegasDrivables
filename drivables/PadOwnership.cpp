#include "nvse/GameAPI.h"
#include "internal/xinput.h"
#include <cstring>
#include "PadOwnership.h"
#include "Log.h"

namespace Drivables::PadOwnership
{
	typedef DWORD (WINAPI* GetStateFn)(DWORD, XINPUT_GAMEPAD_EX*);

	//xinput1_3 ordinals: 2 XInputGetState, 100 XInputGetStateEx (the guide-button
	//variant JIP calls). both ship the hot-patch layout, five int3 then mov edi, edi
	constexpr WORD kOrdinals[2] = { 2, 100 };
	static GetStateFn s_original[2] = {};
	static bool s_installed = false;
	static DWORD s_mainThread = 0;
	static volatile LONG s_consumed = 0;
	static volatile LONG s_claimed = 0;
	static XINPUT_GAMEPAD_EX s_raw{};
	static volatile LONG s_rawFresh = 0;

	static void Filter(DWORD index, XINPUT_GAMEPAD_EX* state, DWORD result)
	{
		if (result != ERROR_SUCCESS || index != 0 || !state) return;
		if (GetCurrentThreadId() == s_mainThread) {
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
		DWORD result = s_original[Slot](index, state);
		Filter(index, state, result);
		return result;
	}

	static const void* kHooks[2] = { (const void*)&GetStateHook<0>, (const void*)&GetStateHook<1> };

	static bool HotPatch(BYTE* entry, const void* hook)
	{
		static const BYTE kPadding[5] = { 0xCC, 0xCC, 0xCC, 0xCC, 0xCC };
		if (memcmp(entry - 5, kPadding, 5) || entry[0] != 0x8B || entry[1] != 0xFF) return false;
		DWORD protect;
		if (!VirtualProtect(entry - 5, 7, PAGE_EXECUTE_READWRITE, &protect)) return false;
		entry[-5] = 0xE9;
		*(SInt32*)(entry - 4) = (SInt32)((UInt32)hook - (UInt32)entry);
		//the two-byte short jump back into the padding is one aligned write
		*(volatile WORD*)entry = 0xF9EB;
		VirtualProtect(entry - 5, 7, protect, &protect);
		FlushInstructionCache(GetCurrentProcess(), entry - 5, 7);
		return true;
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
		for (unsigned i = 0; i < 2; i++) {
			entries[i] = (BYTE*)GetProcAddress(xinput, MAKEINTRESOURCEA(kOrdinals[i]));
			static const BYTE kPadding[5] = { 0xCC, 0xCC, 0xCC, 0xCC, 0xCC };
			if (!entries[i] || memcmp(entries[i] - 5, kPadding, 5) || entries[i][0] != 0x8B || entries[i][1] != 0xFF) {
				Log("pad ownership: xinput ordinal %u at %p is not the stock hot-patch layout, fixed pad buttons stay shared",
					kOrdinals[i], entries[i]);
				return false;
			}
		}
		for (unsigned i = 0; i < 2; i++) {
			s_original[i] = (GetStateFn)(entries[i] + 2);
			if (!HotPatch(entries[i], kHooks[i])) {
				Log("pad ownership: hot-patch of ordinal %u failed", kOrdinals[i]);
				return false;
			}
		}
		s_installed = true;
		Log("pad ownership: xinput get-state hot-patched at %p and %p", entries[0], entries[1]);
		return true;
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

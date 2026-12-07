"""Verify XInput PadOwnership hook chaining, prologue sizing, reentrancy and F10 close-release claiming."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
pad_src = (ROOT / 'drivables/PadOwnership.cpp').read_text(encoding='utf-8')
menu_src = (ROOT / 'drivables/ConfigMenu.cpp').read_text(encoding='utf-8')
flat_pad = re.sub(r'\s+', '', pad_src)
flat_menu = re.sub(r'\s+', '', menu_src)

# all supported xinput export layouts must remain wired
for token in [
    'constexprWORDkOrdinals[2]={2,100};',
    'kind="jmpchain";',
    'kind="hot-patchchain";',
    'kind="hot-patch";',
    'kind="indirectjmpchain";',
    'kind="push-retchain";',
    'kind="trampoline";',
    'if(i==1&&entries[1]==entries[0])',
    'AllBytes(entry-5,5,0xCC)||AllBytes(entry-5,5,0x90)',
    'InterlockedExchange((volatileLONG*)(site+1),rel);',
]:
    assert token in flat_pad, f'missing {token}'

# s_original must be published with a barrier before patching any entry point
assert pad_src.count('MemoryBarrier();') >= 6

# F10 close keeps pad ownership claimed until the closing pad button releases
assert 'PadOwnership::SetClaimed(s_blockPadRelease);' in flat_menu
assert 'if(!held){s_blockPadRelease=false;PadOwnership::SetClaimed(false);}' in flat_menu

# verify PrologueLength and nested Filter/reentrancy state machine under ASan/UBSan
def extract(src, signature):
    start = src.index(signature)
    brace = src.index('{', start)
    depth = 1
    for i in range(brace + 1, len(src)):
        depth += (src[i] == '{') - (src[i] == '}')
        if depth == 0:
            return src[start:i + 1]
    raise ValueError(signature)

program = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using LONG = int32_t;
using UInt8 = uint8_t;
using UInt16 = uint16_t;
using UInt32 = uint32_t;
using SInt16 = int16_t;

#define WINAPI
#define ERROR_SUCCESS 0u
#define ERROR_DEVICE_NOT_CONNECTED 1167u

struct alignas(16) XINPUT_GAMEPAD_EX {
	UInt32 eventCount;
	UInt16 wButtons;
	UInt8 bLeftTrigger;
	UInt8 bRightTrigger;
	SInt16 sThumbLX;
	SInt16 sThumbLY;
	SInt16 sThumbRX;
	SInt16 sThumbRY;
};

static DWORD g_tid = 1;
static DWORD GetCurrentThreadId() { return g_tid; }
static LONG InterlockedExchange(volatile LONG* target, LONG value)
{
	LONG prev = *target;
	*target = value;
	return prev;
}
static bool Readable(const void* address, size_t) { return address != nullptr; }

typedef DWORD (*GetStateFn)(DWORD, XINPUT_GAMEPAD_EX*);
static GetStateFn s_original[2] = {};
static DWORD s_mainThread = 1;
static volatile LONG s_consumed = 0;
static volatile LONG s_claimed = 0;
static XINPUT_GAMEPAD_EX s_raw{};
static volatile LONG s_rawFresh = 0;
static thread_local unsigned s_depth = 0;
static thread_local bool s_captured = false;
''' + '\n' + extract(pad_src, 'static void Filter(') + '\n' + extract(pad_src, 'template<unsigned Slot>') + '\n' + extract(pad_src, 'static unsigned PrologueLength(') + r'''

static WORD g_hw = 0;
static DWORD RealPoll(DWORD index, XINPUT_GAMEPAD_EX* state)
{
	if (index != 0 || !state) return ERROR_DEVICE_NOT_CONNECTED;
	state->wButtons = g_hw;
	state->bLeftTrigger = 180;
	state->bRightTrigger = 90;
	state->sThumbLX = 12000;
	state->sThumbLY = -8000;
	state->sThumbRX = 4000;
	state->sThumbRY = -2000;
	return ERROR_SUCCESS;
}

static DWORD NestedOuter(DWORD index, XINPUT_GAMEPAD_EX* state)
{
	return GetStateHook<1>(index, state);
}

int main()
{
	const BYTE pMovEdi[] = { 0x8B, 0xFF, 0x55, 0x8B, 0xEC, 0x90 };
	const BYTE pSub8[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C };
	const BYTE pSub32[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00 };
	const BYTE pPushImm[] = { 0x55, 0x8B, 0xEC, 0x6A, 0x00 };
	const BYTE pPushRegs[] = { 0x55, 0x8B, 0xEC, 0x53, 0x56 };
	const BYTE pUnknown[] = { 0x55, 0x8B, 0xEC, 0xE8, 0x00, 0x00, 0x00, 0x00 };
	assert(PrologueLength(pMovEdi) == 5);
	assert(PrologueLength(pSub8) == 6);
	assert(PrologueLength(pSub32) == 9);
	assert(PrologueLength(pPushImm) == 5);
	assert(PrologueLength(pPushRegs) == 5);
	assert(PrologueLength(pUnknown) == 0);

	//nested ordinal 2 -> ordinal 100 must capture raw once and still return zeroed state when claimed
	s_original[1] = &RealPoll;
	s_original[0] = &NestedOuter;
	g_hw = 0x00CF;
	s_claimed = 1;
	s_rawFresh = 0;
	XINPUT_GAMEPAD_EX out{};
	assert(GetStateHook<0>(0, &out) == ERROR_SUCCESS);
	assert(out.wButtons == 0 && out.bLeftTrigger == 0 && out.sThumbLX == 0);
	assert(s_rawFresh == 1 && s_raw.wButtons == 0x00CF && s_raw.bLeftTrigger == 180);

	//consumed masks only ride buttons while keeping raw intact
	s_claimed = 0;
	s_consumed = 0x000F;
	s_rawFresh = 0;
	assert(GetStateHook<1>(0, &out) == ERROR_SUCCESS);
	assert(out.wButtons == 0x00C0 && out.bLeftTrigger == 180);
	assert(s_rawFresh == 1 && s_raw.wButtons == 0x00CF);

	//worker thread poll still gets filtered without clobbering main-thread s_raw
	s_claimed = 1;
	g_tid = 2;
	g_hw = 0x1000;
	s_rawFresh = 0;
	assert(GetStateHook<1>(0, &out) == ERROR_SUCCESS);
	assert(out.wButtons == 0 && s_rawFresh == 0 && s_raw.wButtons == 0x00CF);

	puts("pad ownership: prologue lengths, nested reentrancy and filtering PASS");
	return 0;
}
'''

with TemporaryDirectory(prefix='pad-ownership-') as temp:
    cpp = Path(temp) / 'pad_ownership_test.cpp'
    cpp.write_text(program, encoding='utf-8')
    exe = Path(temp) / 'pad_ownership_test'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

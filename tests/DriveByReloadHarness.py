#!/usr/bin/env python3
"""Exercise seated reload requests against the production timeout and input handling."""

from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


root = Path(__file__).resolve().parents[1]
combat = (root / 'drivables/VehicleCombat.cpp').read_text()
sdk = (root / 'nvse/GameProcess.h').read_text()
action_enum = re.search(r'enum AnimAction\s*\{[^}]*\};', sdk).group()
state = '\n'.join(re.findall(r'^\s*static [^\n();]+\bs_dbReload\w+\s*=[^;]*;', combat, re.M))
helpers = combat[combat.index('static bool IsReloadAction('):combat.index('static void ClearMountedReadyItem(')]
request = combat[combat.index('static bool RequestDriveByReload('):combat.index('void ResetDriveByFire(')]
melee = combat.index('UpdateMountedSwing(pc, weap,')
range_start = combat.index('}', melee) + 1
range_end = combat.index('if (suppressAim || s_dbLookFireBlocked)', range_start)

fixture = r'''
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

using UInt8 = unsigned char;
using SInt16 = short;
using UInt32 = unsigned;
struct BSAnimGroupSequence { const char* sequenceName; };

struct TESObjectWEAP {
	enum { kWeaponModEffect_IncreaseClipCapacity };
	UInt32 refID;
	UInt32 GetClipCapacity(UInt8 extended) const { return extended ? 8 : 6; }
};
struct ContChangesEntry {
	bool HasWeaponMod(int) const { return true; }
};
struct BaseProcess {
	SInt16 action = kAnimAction_None;
	SInt16 GetCurrentAction() const { return action; }
	BSAnimGroupSequence* GetCurrentSequence() const { return nullptr; }
	bool IsWeaponOut() const { return true; }
};
struct ReloadCall {
	UInt32 weapon, mode;
	UInt8 extended, instant;
};
struct PlayerCharacter {
	bool accept = true;
	std::vector<ReloadCall> calls;
	std::function<void()> onReload;
	bool Reload2(TESObjectWEAP* weapon, UInt32 mode, UInt8 extended, UInt8 instant)
	{
		calls.push_back({weapon->refID, mode, extended, instant});
		bool result = accept;
		if (auto callback = std::exchange(onReload, {})) callback();
		return result;
	}
};
enum { kKeyState_Pressed };
static bool ReadyItemInput(bool pressed, unsigned) { return pressed; }
static void Log(const char*, ...) {}
'''

frame = r'''
static void Frame(PlayerCharacter* pc, TESObjectWEAP* weap, bool input, float dt,
	SInt16 nativeAction = kAnimAction_None, int clip = 2, int reserve = 10)
{
	BaseProcess frameProcess{nativeAction};
	auto* process = &frameProcess;
	ContChangesEntry entry;
	auto* weapInfo = &entry;
''' + combat[range_start:range_end] + '}\n'

cases = r'''
static int failures = 0;

static void Check(bool ok, const char* message)
{
	if (!ok) {
		std::fprintf(stderr, "FAIL %s\n", message);
		++failures;
	}
}

static void ExpectCall(const PlayerCharacter& pc, size_t index, UInt32 formID, bool instant)
{
	Check(pc.calls.size() > index, "missing reload call");
	if (index >= pc.calls.size()) return;
	const auto& call = pc.calls[index];
	Check(call.weapon == formID && call.mode == (instant ? 0u : 1u)
		&& call.extended && call.instant == instant, "reload target, mode or clip modifier");
}

int main()
{
	TESObjectWEAP original{1}, replacement{2};
	PlayerCharacter pc;

	pc.accept = false;
	Frame(&pc, &original, true, 0);
	Frame(&pc, &original, false, 1);
	Check(pc.calls.size() == 1, "a refused request attempted a refill");
	ExpectCall(pc, 0, original.refID, false);

	pc = {};
	ClearDriveByReload();
	Frame(&pc, &original, true, 0);
	Frame(&pc, &original, false, 0.25f);
	Check(pc.calls.size() == 1, "refill ran before the timeout");
	Frame(&pc, &original, false, 0.25f);
	Frame(&pc, &original, false, 1);
	Check(pc.calls.size() == 2, "accepted request must refill once after timeout");
	ExpectCall(pc, 0, original.refID, false);
	ExpectCall(pc, 1, original.refID, true);

	for (SInt16 action : {kAnimAction_Reload, kAnimAction_ReloadLoopStart,
		kAnimAction_ReloadLoop, kAnimAction_ReloadLoopEnd}) {
		pc = {};
		ClearDriveByReload();
		Frame(&pc, &original, true, 0);
		Frame(&pc, &original, false, 0.125f, action);
		Frame(&pc, &original, false, 0.125f);
		Frame(&pc, &original, false, 1);
		Check(pc.calls.size() == 1, "an observed action ended early and triggered a refill");
		ExpectCall(pc, 0, original.refID, false);
	}

	pc = {};
	ClearDriveByReload();
	Frame(&pc, &original, true, 0);
	Frame(&pc, &original, false, 0.25f);
	Frame(&pc, &replacement, false, 0.25f);
	Check(pc.calls.size() == 1, "pending reload refilled the replacement weapon");
	pc = {};
	ClearDriveByReload();
	Frame(&pc, &original, true, 0);
	Frame(&pc, &replacement, false, 0.125f);
	Frame(&pc, &original, false, 1);
	Check(pc.calls.size() == 1, "re-equipping the original resumed the stale reload");
	Frame(&pc, &replacement, true, 0);
	Frame(&pc, &replacement, false, 0.5f);
	Check(pc.calls.size() == 3, "replacement weapon could not start its own reload");
	ExpectCall(pc, 1, replacement.refID, false);
	ExpectCall(pc, 2, replacement.refID, true);
	pc = {};
	ClearDriveByReload();
	pc.onReload = [] { ClearDriveByReload(); };
	Frame(&pc, &original, true, 0);
	Frame(&pc, &original, false, 1);
	Check(pc.calls.size() == 1, "request returned after a reset and rearmed its timeout");

	pc = {};
	ClearDriveByReload();
	pc.accept = false;
	pc.onReload = [&] {
		ClearDriveByReload();
		pc.accept = true;
		Frame(&pc, &original, true, 0);
	};
	Frame(&pc, &original, true, 0);
	Frame(&pc, &original, false, 1);
	Check(pc.calls.size() == 3, "refusal cancelled a new request for the same weapon");
	ExpectCall(pc, 2, original.refID, true);

	pc = {};
	ClearDriveByReload();
	Frame(&pc, &original, true, 0);
	pc.onReload = [&] { Frame(&pc, &replacement, true, 0); };
	Frame(&pc, &original, false, 0.5f);
	Frame(&pc, &replacement, false, 0.5f);
	Check(pc.calls.size() == 4, "refill lost a new request made during its native call");
	ExpectCall(pc, 1, original.refID, true);
	ExpectCall(pc, 2, replacement.refID, false);
	ExpectCall(pc, 3, replacement.refID, true);
	if (failures) return 1;
	std::puts("PASS seated reload refusal, timeout, observed actions, weapon changes and native reentry");
}
'''

with TemporaryDirectory(prefix='driveby-reload-') as temp:
    binary = Path(temp) / 'reload'
    source = '\n'.join([action_enum, fixture, state, helpers, request, frame, cases])
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2',
                    '-x', 'c++', '-', '-o', str(binary)], input=source, text=True, check=True)
    subprocess.run([str(binary)], check=True)

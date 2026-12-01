"""Exercise production slot installation/observation against other plugin chains."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import re
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline', help='read Drivables.cpp from this git revision')
parser.add_argument('--source-root', type=Path, default=root)
args = parser.parse_args()
source = (subprocess.check_output(['git', 'show', args.baseline + ':Drivables.cpp'],
          cwd=root, text=True) if args.baseline else (args.source_root / 'Drivables.cpp').read_text())


def block(signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


if not args.baseline and 'VehicleHooks::InstallActivation(' in source:
    core = source
    owner = (args.source_root / 'drivables/VehicleHooks.cpp').read_text()
    source = owner
    original = block('static CreatureActivateFn OriginalActivate()')
    observer_body = block('void Observe(').replace('void Observe(', 'static void ObserveVtableSlots(')
    for field, function in [('s_moveHook', 'CreatureMoveHook'), ('s_activateHook', 'CreatureActivateHook'), ('s_load3DHook', 'CreatureLoad3DHook')]:
        observer_body = observer_body.replace('(UInt32)' + field, '(UInt32)' + function)
    install_parts = [block('void InstallActivation('), block('void InstallRuntime('), block('void FinishInstall(')]
    bodies = [part[part.index('{')+1:part.rindex('}')] for part in install_parts]
    installed = '\n'.join(bodies)
    for field, function in [('hooks.creature', 'CreatureActivateHook'), ('hooks.move', 'CreatureMoveHook'), ('hooks.load3D', 'CreatureLoad3DHook')]:
        installed = installed.replace('(UInt32)' + field, '(UInt32)' + function)
    source = core
    core_init = block('\n\tvoid Init()\n')
    source = source.replace(core_init, '\n\tvoid Init()\n\t{\n' + installed + '\n\t}')
    source = source.replace('VehicleHooks::Observe(', 'ObserveVtableSlots(')
    source += '\n' + original + '\n' + observer_body


observer = re.search(r'static void (ObserveVtableSlots|ReclaimVtableSlots)\(', source)[1]
init = block('\n\tvoid Init()\n')
install = []
for name, slot, hook, fn in [('Activate', 'Activate', 'Activate', 'CreatureActivateFn'),
                             ('Move', 'Move', 'Move', 'ActorMoveFn'),
                             ('Load3D', 'Load3D', 'Load3D', 'ActorLoad3DFn')]:
    start = init.index(f'\t\ts_originalCreature{name} = ({fn})')
    end = init.index(';', init.index(f'SafeWrite32(kAddr_Creature{slot}Slot,', start)) + 1
    install.append(init[start:end])
for statement in ['s_originalCreatureActivateBackup = s_originalCreatureActivate;',
                  's_hookBackups[0] = (UInt32)s_originalCreatureActivate;',
                  's_hookBackups[1] = (UInt32)s_originalCreatureMove;']:
    start = init.index(statement)
    install.append(init[start:start + len(statement)])

fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
//host pointers occupy slot-sized cells; x86 abi is verified separately in ida.
using UInt32 = uintptr_t;
using Fn = UInt32 (*)(UInt32);
using ActorMoveFn = Fn;
using CreatureActivateFn = Fn;
using ActorLoad3DFn = Fn;
UInt32 slots[3], s_hookBackups[4] = {}, s_canaryPre = 0, s_canaryPost = 0;
const UInt32 kAddr_CreatureMoveSlot = (UInt32)&slots[0];
const UInt32 kAddr_CreatureActivateSlot = (UInt32)&slots[1];
const UInt32 kAddr_CreatureLoad3DSlot = (UInt32)&slots[2];
Fn s_originalCreatureMove = nullptr, s_originalCreatureActivate = nullptr;
Fn s_originalCreatureActivateBackup = nullptr, s_originalCreatureLoad3D = nullptr;
Fn laterOriginal[3] = {};
unsigned writes = 0, logs[3] = {}, depth = 0;
std::string trace;
void SafeWrite32(UInt32 address, UInt32 value) { ++writes; *(UInt32*)address = value; }
void Log(const char* fmt, ...) {
 if (std::strstr(fmt, "hooks: move")) ++logs[0];
 if (std::strstr(fmt, "hooks: activate")) ++logs[1];
 if (std::strstr(fmt, "hooks: load3d")) ++logs[2];
}
struct Entry {
 Entry(char step) {
  if (++depth > 16) throw std::runtime_error("recursive plugin chain");
  trace += step;
 }
 ~Entry() { --depth; }
};
UInt32 OriginalMove(UInt32 value) { Entry e('V'); return value + 11; }
UInt32 OriginalActivation(UInt32 value) { Entry e('V'); return value + 23; }
UInt32 OriginalLoad(UInt32 value) { Entry e('V'); return value + 37; }
UInt32 BeforeMove(UInt32 value) { Entry e('B'); return OriginalMove(value); }
UInt32 BeforeActivate(UInt32 value) { Entry e('B'); return OriginalActivation(value); }
UInt32 BeforeLoad(UInt32 value) { Entry e('B'); return OriginalLoad(value); }
UInt32 CreatureMoveHook(UInt32 value) { Entry e('D'); return s_originalCreatureMove(value); }
CreatureActivateFn OriginalActivate();
UInt32 CreatureActivateHook(UInt32 value) { Entry e('D'); return OriginalActivate()(value); }
UInt32 CreatureLoad3DHook(UInt32 value) { Entry e('D'); return s_originalCreatureLoad3D(value); }
UInt32 LaterMove(UInt32 value) { Entry e('L'); return laterOriginal[0](value); }
UInt32 LaterActivate(UInt32 value) { Entry e('L'); return laterOriginal[1](value); }
UInt32 LaterLoad(UInt32 value) { Entry e('L'); return laterOriginal[2](value); }
UInt32 Replacement(UInt32 value) { Entry e('R'); return value + 99; }
'''
fixture += block('static CreatureActivateFn OriginalActivate()').replace(
    'static CreatureActivateFn', 'CreatureActivateFn', 1) + '\n'
fixture += block(f'static void {observer}(') + '\n'
fixture += 'void Install() {\n' + '\n'.join(install) + '\n}\n'
mount = block('static void StartDriving(TESObjectREFR* veh, bool resume)\n')
fixture += 'void Mount() {\n' + re.search(r'\b' + observer + r'\("mount"\);', mount)[0] + '\n}\n'
fixture += 'void Update(float s_glassAssert) {\n' + re.search(
    r'if \(s_glassAssert <= 0\) ' + observer + r'\("drive"\);', source)[0] + '\n}\n'
fixture += r'''
void Call(unsigned slot, const char* expected, UInt32 increment) {
 trace.clear(); depth = 0;
 UInt32 result = ((Fn)slots[slot])(101);
 assert(trace == expected && result == 101 + increment && depth == 0);
}
void CheckOriginals(Fn move, Fn activate, Fn load) {
 assert(s_originalCreatureMove == move && s_originalCreatureActivate == activate);
 assert(s_originalCreatureActivateBackup == activate && s_originalCreatureLoad3D == load);
 assert(s_hookBackups[0] == (UInt32)activate && s_hookBackups[1] == (UInt32)move);
}
int main(int argc, char** argv) {
 assert(argc == 3);
 const unsigned target = unsigned(argv[2][0] - '0');
 assert(target < 3);
 const std::string mode = argv[1];
 const bool before = mode == "before" || mode == "both";
 Fn originals[] = { before ? BeforeMove : OriginalMove,
                    before ? BeforeActivate : OriginalActivation,
                    before ? BeforeLoad : OriginalLoad };
 for (unsigned i = 0; i < 3; ++i) slots[i] = (UInt32)originals[i];
 Install();
 assert(writes == 3);
 CheckOriginals(originals[0], originals[1], originals[2]);
 Fn later[] = { LaterMove, LaterActivate, LaterLoad };
 const bool chained = mode == "later" || mode == "both";
 const bool replaced = mode == "replacement" || mode == "owners";
 for (unsigned i = 0; i < 3; ++i) {
  laterOriginal[i] = (Fn)slots[i];
  if (chained) slots[i] = (UInt32)later[i];
  if (replaced) slots[i] = (UInt32)Replacement;
 }
 const UInt32 owners[] = { slots[0], slots[1], slots[2] };
 try {
  for (unsigned frame = 0; frame < 10000; ++frame) {
   if (frame % 100 == 0) Mount();
   Update(frame % 2 ? -1.0f : 0.0f);
   const char* expected = replaced ? "R" : chained ? (before ? "LDBV" : "LDV")
                                                    : before ? "DBV" : "DV";
   //invoke before checking identities to reproduce the old recursion directly.
   Call(target, expected, replaced ? 99 : target == 0 ? 11 : target == 1 ? 23 : 37);
   for (unsigned i = 0; i < 3; ++i) {
    assert(slots[i] == owners[i]);
   }
   assert(writes == 3);
   CheckOriginals(originals[0], originals[1], originals[2]);
  }
  assert(logs[0] == unsigned(chained || replaced));
  assert(logs[1] == unsigned(chained || replaced));
  assert(logs[2] == unsigned(chained || replaced));
  if (mode == "owners") {
   //alternating owners must not turn diagnostics into frame-by-frame log spam.
   for (unsigned frame = 0; frame < 10000; ++frame) {
    for (unsigned i = 0; i < 2; ++i)
     slots[i] = frame % 2 ? (UInt32)Replacement : (UInt32)later[i];
    Update(-1);
    Call(0, frame % 2 ? "R" : "LDV", frame % 2 ? 99 : 11);
    Call(1, frame % 2 ? "R" : "LDV", frame % 2 ? 99 : 23);
   }
   assert(logs[0] == 1 && logs[1] == 1 && writes == 3);
   //load3d retains its existing changed-owner diagnostic.
   slots[2] = (UInt32)LaterLoad;
   Mount(); Mount(); Update(-1);
   Call(2, "LDV", 37);
   assert(logs[2] == 2 && writes == 3);
   CheckOriginals(originals[0], originals[1], originals[2]);
  }
 } catch (const std::exception& error) {
  std::fprintf(stderr, "%s slot %u: %s (%s)\n", argv[1], target, error.what(), trace.c_str());
  return 1;
 }
 std::printf("hook chains: %s slot %u passed\n", argv[1], target);
}
'''

with TemporaryDirectory(prefix='drivables-hook-chain-') as directory:
    path = Path(directory)
    cpp = path / 'test.cpp'
    cpp.write_text(fixture)
    failures = []
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        str(cpp), '-o', str(exe)], check=True)
        for case in ['vanilla', 'before', 'later', 'both', 'replacement', 'owners']:
            for slot in range(3):
                result = subprocess.run([str(exe), case, str(slot)])
                if result.returncode:
                    failures.append(f'{mode}/{case}/{slot}: {result.returncode}')
    if failures:
        raise SystemExit('hook-chain failures: ' + ', '.join(failures))

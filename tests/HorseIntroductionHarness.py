"""Run the production horse introductions against engine boundaries."""
from pathlib import Path
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'src/HorseIntroduction.cpp').read_text()
source = re.sub(r'^#include "[^"]+"\n', '', source, flags=re.M)


def flat(text):
    return re.sub(r'\s+', ' ', text)


config = flat((ROOT / 'drivables/ConfigMenu.cpp').read_text())
ownership = flat((ROOT / 'drivables/HorseOwnership.cpp').read_text())
assert 'horse.stable' not in config, 'opening the HORSES tab never learns the stable card'
assert 'Hints::Used("horse.stable")' not in ownership
wrapper = ('static StableResult CompleteStableRegistration(Actor* horse, UInt32 approvedOwnerID) { '
           'StableResult result = RegisterStableHorse(horse, approvedOwnerID); '
           'if (result == kStableAdded) HorseIntroduction::StableRegistered(); return result; }')
assert wrapper in ownership, 'the stable guide completes only on a successful registration'
assert ownership.count('StableRegistered()') == 1
assert ownership.count('RegisterStableHorse(') == 2, 'every registration goes through the wrapper'
assert 'StableResult result = CompleteStableRegistration(horse);' in ownership, 'the menu route'
assert re.search(r'StableResult result = CompleteStableRegistration\(\(Actor\*\)horse, interaction == '
                 r'HorseOwnershipPolicy::kSteal \? prompt\.ownerID : 0\);', ownership), 'the theft approval route'
assert 'if (s_notice) s_notice.ended(NoticeEnd::Postponed); else Hints::PostponeChoice();' in config \
    and 'end == NoticeEnd::Postponed ? HorseIntroduction::Reason::Postponed' in config, \
    'esc on the steering panel postpones it to the next ride'

with tempfile.TemporaryDirectory(prefix='horse-introductions-') as directory:
    tmp = Path(directory)
    unit = tmp / 'runtime.cpp'
    unit.write_text('#include "HorseIntroductionHarness.h"\n' + source +
                    '\n#include "HorseIntroductionHarness.inl"\n')
    for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g',
                       '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = tmp / mode
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags,
                        '-I', str(ROOT / 'tests'), '-I', str(ROOT), str(unit), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
        print(f'PASS production horse introductions: {mode}')

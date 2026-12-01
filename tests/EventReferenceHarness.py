"""a game event's argument is a reference only by its vtable: every reference class resolves, a
freed block, a base form and null do not, and the hit, death and combat handlers read their
arguments through that test alone, never through a virtual call on the raw pointer."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
header = (root / 'drivables/EventReference.h').read_text()
drivables = (root / 'Drivables.cpp').read_text()


def block(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


squash = lambda text: re.sub(r'\s+', '', text)
hit = squash(block(drivables, 'void OnHitEvent(void* parameters)'))
assert 'TESObjectREFR*attacker=EventReference(args[1]);' in hit
assert 'GetIsReference' not in hit
for handler in ('void OnHitEvent(void* parameters)', 'void OnDeathEvent(void* parameters)',
                'void OnStartCombatEvent(void* parameters)'):
    body = squash(block(drivables, handler))
    assert '=EventReference(args[0]);' in body, handler
    assert not re.search(r'args\[\d\]->|\((?:TESForm|TESObjectREFR|Actor)\*\)args\[\d\]', body), \
        (handler, 'a raw event argument is never used as an object')
assert 'UInt32attackerID=attacker?attacker->refID:0;' in hit
assert 'HorseMount::QueueHit(victim->refID,attackerID);' in hit
assert '#include "drivables/EventReference.h"' in drivables

listed = re.findall(r'case (kVtbl_\w+):', block(header, 'inline TESObjectREFR* EventReference(void* pointer)'))
assert len(listed) == len(set(listed)) == 19, listed

fixture = r'''
#include <cassert>
#include <cstdio>
using UInt32 = unsigned;
#include "internal/class_vtbls.h"
struct TESObjectREFR { UInt32 vtbl = 0; UInt32 refID = 0; };
namespace Drivables {
'''

checks = r'''
}
using namespace Drivables;
int main() {
 const UInt32 references[] = { %s };
 for (UInt32 vtbl : references) {
  TESObjectREFR ref;
  ref.vtbl = vtbl;
  assert(EventReference(&ref) == &ref);
 }
 assert(!EventReference(nullptr));
 TESObjectREFR freed;
 freed.vtbl = 0x2D631000; //a heap link where the vtable was
 assert(!EventReference(&freed));
 freed.vtbl = 0;
 assert(!EventReference(&freed));
 TESObjectREFR base;
 base.vtbl = kVtbl_TESObjectWEAP;
 assert(!EventReference(&base));
 base.vtbl = kVtbl_TESNPC;
 assert(!EventReference(&base));
 std::puts("event reference contracts passed");
}
''' % ', '.join(listed)

with TemporaryDirectory(prefix='event-reference-') as folder:
    cpp = Path(folder) / 'harness.cpp'
    binary = Path(folder) / 'harness'
    cpp.write_text(fixture + block(header, 'inline TESObjectREFR* EventReference(void* pointer)') + checks)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(root), str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

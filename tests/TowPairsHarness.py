"""the tow pair table: pairs keyed by tug with a reverse lookup by trailer, a ref in at most one pair, freed slots
kept as tombstones until the sweep, the DTRL record written as version 2 with a count and read back from either
version, a pair dropped once one side has been missing for kLostSeconds while it is gone for good or the tug drives on,
and the registry walking every pair rather than one, releasing what it drops."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
registry = (root / 'drivables/Trailer.cpp').read_text(encoding='utf-8')
hitching = (root / 'drivables/TrailerHitching.cpp').read_text(encoding='utf-8')
project = (root / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8')
squash = lambda text: re.sub(r'\s+', '', text)

for name in ('Trailer', 'TrailerHitching', 'TowJoint'):
    assert f'drivables\\{name}.cpp' in project and f'drivables\\{name}.h' in project, name
assert 'staticTowPairs::Table<Pair>s_pairs;' in squash(registry)
assert 'constexprUInt32kRecordVersion=2;' in squash(registry)
#no single pair is left behind in the registry
assert not re.search(r'\bs_pair\b', registry) and 's_jointThisFrame' not in registry and 's_mount.' not in registry
assert 'staticfloatspin' not in squash((root / 'drivables/TowJoint.cpp').read_text(encoding='utf-8'))
#a parked pair runs the joint only when no ride pass ran it on the frame before
assert 'booljointDone=p.stepped&&p.stepped+1==s_frame;' in squash(registry)
#a dropped pair is released, never zeroed: friction and stand come back on the trailer that stays
forget = squash(registry[registry.index('void Forget(UInt32 refID)'):registry.index('bool IsHitched(UInt32 refID)')])
assert 'Release(index,"retired",parked?&trailer:nullptr);' in forget and 'Remove(' not in forget
assert 'Release(index,"relatch",&trailer);' in squash(registry)
assert 'TowPairs::Lost(p.lost,p.tugHere,p.trailerHere,gone,AnySessionDriving(p.tug),dt)' in squash(registry)
assert 'returnref->IsDeleted()||ref->GetDisabled()||(ref->IsActor()&&((Actor*)ref)->GetDead());' in squash(registry)
#a disabled or dead horse has left the world though it keeps its position
assert '!ref->parentCell||ref->IsDeleted()||ref->GetDisabled()||((Actor*)ref)->GetDead())returnfalse;' in squash((root / 'drivables/TowJoint.cpp').read_text(encoding='utf-8'))
#the scan never offers a trailer another tug already tows
assert 'refs[i]==tug.ref->refID||Trailer::IsHitched(refs[i]))continue;' in squash(hitching)

checks = r'''
#include "drivables/TowPairs.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace Drivables::TowPairs;
struct Entry { uint32_t tug = 0, trailer = 0; float fold = 0; };
int main() {
 Table<Entry> t;
 int a = t.Add(10, 20), b = t.Add(11, 21);
 assert(a >= 0 && b >= 0 && a != b && t.Count() == 2);
 //two pairs are independent, each found by its tug and by its trailer
 t.entries[a].fold = 1;
 assert(t.OfTug(10) == a && t.OfTug(11) == b && t.OfTrailer(20) == a && t.OfTrailer(21) == b);
 assert(t.entries[b].fold == 0 && t.Find(21) == b && t.Find(10) == a && t.Find(99) < 0);
 assert(t.OfTug(20) < 0 && t.OfTrailer(10) < 0 && t.OfTug(0) < 0 && t.Find(0) < 0);
 //a ref takes part in at most one pair, as tug or trailer
 assert(t.Add(10, 22) < 0 && t.Add(12, 20) < 0 && t.Add(20, 23) < 0 && t.Add(12, 11) < 0);
 assert(t.Add(13, 13) < 0 && t.Add(0, 24) < 0 && t.Add(14, 0) < 0 && t.Count() == 2);
 //a removed pair is a tombstone: never found, its slot not reused until the sweep
 t.Remove(a);
 assert(!t.Live(a) && t.Find(10) < 0 && t.Find(20) < 0 && t.OfTug(11) == b && t.Count() == 1);
 assert(t.slots[a] == Slot::Dead);
 int c = t.Add(10, 20);
 assert(c >= 0 && c != a && t.entries[c].fold == 0);
 t.Remove(c);
 t.Remove(c);
 t.Sweep();
 assert(t.slots[a] == Slot::Free && t.slots[c] == Slot::Free && t.Live(b));
 //a walk that removes as it goes never meets a pair removed ahead of it, nor reuses a slot freed behind it
 Table<Entry> w;
 for (uint32_t i = 0; i < 4; i++) w.Add(100 + i, 200 + i);
 uint32_t met = 0;
 for (uint32_t i = 0; i < kMaxPairs; i++) {
  if (!w.Live(i)) continue;
  met |= 1u << i;
  w.Remove(i);
  if (i == 0) {
   w.Remove(2);
   assert(w.Add(300, 400) == 4);
  }
 }
 assert(met == (1u << 0 | 1u << 1 | 1u << 3 | 1u << 4) && w.Count() == 0);
 //the table is bounded
 Table<Entry> full;
 for (uint32_t i = 0; i < kMaxPairs; i++) assert(full.Add(1000 + i, 2000 + i) >= 0);
 assert(full.Add(5000, 6000) < 0 && full.Count() == kMaxPairs);
 full.Clear();
 assert(full.Count() == 0 && full.Find(1000) < 0);

 //version 2 writes a count and every pair, and reads back whole
 Saved two[2] = {{1, 2, 0x3F800000u, 1}, {3, 4, 0, 0}};
 uint32_t words[kRecordWords];
 uint32_t used = Encode(two, 2, words);
 assert(used == 9 && words[0] == 2);
 Saved back[kMaxPairs];
 assert(Decode(2, words, used, back, kMaxPairs) == 2);
 assert(back[0].tug == 1 && back[0].trailer == 2 && back[0].fold == 0x3F800000u && back[0].standUp == 1);
 assert(back[1].tug == 3 && back[1].trailer == 4 && back[1].standUp == 0);
 //a short or oversized record reads nothing, nor does an unknown version
 assert(Decode(2, words, used - 1, back, kMaxPairs) == 0 && Decode(2, words, 0, back, kMaxPairs) == 0);
 uint32_t lie[2] = {kMaxPairs + 1, 0};
 assert(Decode(2, lie, 2, back, kMaxPairs) == 0 && Decode(3, words, used, back, kMaxPairs) == 0);
 uint32_t none[1] = {0};
 assert(Decode(2, none, 1, back, kMaxPairs) == 0);
 //version 1 is one bare pair
 uint32_t v1[4] = {7, 8, 0x3F000000u, 1};
 assert(Decode(1, v1, 4, back, kMaxPairs) == 1 && back[0].tug == 7 && back[0].trailer == 8 && back[0].fold == 0x3F000000u && back[0].standUp == 1);
 assert(Decode(1, v1, 3, back, kMaxPairs) == 0);
 //both sides here keep the pair and clear the clock, both missing is a pair out of the loaded world
 float lost = 2;
 assert(!Lost(lost, true, true, false, false, 1) && lost == 0);
 lost = 2;
 assert(!Lost(lost, false, false, true, true, 10) && lost == 0);
 //a side that is gone for good drops the pair after kLostSeconds of the other being here, either way round
 lost = 0;
 assert(!Lost(lost, true, false, true, false, 1) && !Lost(lost, true, false, true, false, 1.5f));
 assert(Lost(lost, true, false, true, false, 0.5f) && lost >= kLostSeconds);
 lost = 0;
 assert(!Lost(lost, false, true, true, false, 2.9f) && Lost(lost, false, true, true, false, 0.2f));
 //a trailer merely out of the loaded world behind a parked tug keeps the pair, behind a driven tug it does not
 lost = 0;
 for (int i = 0; i < 100; i++) assert(!Lost(lost, true, false, false, false, 1));
 assert(lost == 0);
 assert(!Lost(lost, true, false, false, true, 2) && Lost(lost, true, false, false, true, 1));
 //a missing tug that is not gone never drops the pair, nor does a tug driven while it is the one missing
 lost = 0;
 for (int i = 0; i < 100; i++) assert(!Lost(lost, false, true, false, true, 1));
 //the time must run unbroken, a frame with both here starts it again
 lost = 0;
 assert(!Lost(lost, true, false, true, false, 2.5f) && !Lost(lost, true, true, false, false, 0.1f) && lost == 0);
 assert(!Lost(lost, true, false, true, false, 2.5f));
 //a bad frame time never advances the clock
 lost = 0;
 assert(!Lost(lost, true, false, true, false, -1) && !Lost(lost, true, false, true, false, NAN) && lost == 0);
 std::puts("tow pair contracts passed");
}
'''

with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / 'test.cpp', Path(tmp) / 'test'
    cpp.write_text(checks, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2', f'-I{root}', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('tow pairs PASS')

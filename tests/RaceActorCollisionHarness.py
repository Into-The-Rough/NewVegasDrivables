"""Exercise the race collision policy and shipped checkpoint selection without FNV."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent/'esp-mcp-server'))
from espfmt.parser import PluginFile


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    for end in range(brace+1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end+1]
    raise AssertionError(signature)


race = (root/'drivables/Racing.cpp').read_text()
membership = r'''
#include <cassert>
using UInt32=unsigned;
enum Phase {Idle,Preparing,Countdown,Running,Results};
enum VehicleKind {InvalidVehicle,Cars,Bicycles,Horses};
Phase s_phase=Idle;
struct Racer {unsigned vehicle=0,base=0;} s_racers[8];
unsigned s_entrants=8;
VehicleKind VehicleForBase(unsigned base) {return base==100?Cars:base==200?Bicycles:base==300?Horses:InvalidVehicle;}
'''
membership += function(race, 'bool Active()') + '\n' + function(race, 'bool PassesActors(')
membership += r'''
int main() {
 for(unsigned i=0;i<8;++i)s_racers[i]={i+1,100};
 for(unsigned phase=Idle;phase<=Results;++phase) {
  s_phase=static_cast<Phase>(phase);
  for(unsigned i=1;i<=8;++i)assert(PassesActors(i)==(phase>=Preparing&&phase<=Running));
  assert(!PassesActors(0)&&!PassesActors(9));
 }
 s_phase=Running;
 for(unsigned base:{0u,200u,300u}) {s_racers[0].base=base;assert(!PassesActors(1));}
 s_entrants=4;assert(!PassesActors(5));
}
'''
membership = '#include <initializer_list>\n' + membership
assert 'RaceActorCollision::Reset();' in function(race, 'static void Stop(')
assert 'RaceActorCollision::Reset();' in function(race, 'void Reset()')

with tempfile.TemporaryDirectory(prefix='race-actor-collision-') as directory:
    work = Path(directory)
    (work/'membership.cpp').write_text(membership)
    for source in (root/'tests/RaceActorCollisionHarness.cpp', work/'membership.cpp'):
        for mode, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            exe = work/(source.stem+'-'+mode)
            subprocess.run(['g++', '-std=c++17', '-pthread', '-I', str(root), *flags, str(source), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
print('PASS actual race membership: player and seven opponents, active phases, other vehicles, bike/horse races and cleanup wiring')

plugin = PluginFile(str(root/'dist/New Vegas Drivables.esm'))
assets = (root/'drivables/RaceAssets.cpp').read_text()
for colour in ('Amber', 'Green', 'Finish'):
    edid = 'DrvRepconnArena'+colour
    row = re.search(r'\{"'+edid+r'","([^"]+)","([^"]+)"\}', assets)
    assert row, edid
    record = plugin.read_record(plugin.edid_index[edid])
    assert record[0].type == 'STAT'
    fields = {sub.type: sub.data for sub in record[1]}
    assert fields['MODL'].rstrip(b'\0').decode().lower() == row[1].replace('\\\\', '\\').lower()
    model = root/'mod/meshes/drivables/race/salvage'/row[2]
    assert model.is_file(), model
print('PASS all three actual Repconn STAT editor IDs and original paths select packaged salvage gates/finish')

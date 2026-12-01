"""a ride appears no nearer than its speed allows: bicycles and horses at fSpawnDistance, cars at
fSpawnDistanceFast, in proportion between, a hunter's short reach pulls the rings in, and the traffic
search walks those rings alone."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import re
import subprocess

root = Path(__file__).resolve().parents[1]
traffic = (root / 'drivables/Traffic.cpp').read_text(encoding='utf-8')
squash = lambda text: re.sub(r'\s+', '', text)
flat = squash(traffic)
assert 's_spawnDistance' not in traffic
assert 'intrings=SpawnRings::Radii(s_spawnRings,topSpeed,reach,radii,kMaxRings);' in flat
assert 'floattopSpeed=profile?profile->topSpeed:0;' in flat
assert 'SweepSamples(SpawnSafety::ViewHeading(),reach,topSpeed,anyDirection,samples)' in flat
assert 'RoadSamples(pc,SpawnSafety::ViewHeading(),reach,topSpeed,anyDirection,samples,&count)' in flat
for key in ('fSpawnDistance', 'fSpawnDistanceFast', 'fSpawnSlowSpeed', 'fSpawnFastSpeed'):
    assert f'IniFloat(path,"{key}",' in flat, key
assert 's_spawnRings=SpawnRings::Clamped(rings);' in flat

ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.optionxform = str
ini.read(root / 'config/DrivablesTraffic.ini', encoding='utf-8')
shipped = [float(ini['Traffic'][key]) for key in ('fSpawnDistance', 'fSpawnDistanceFast', 'fSpawnSlowSpeed', 'fSpawnFastSpeed')]
assert shipped == [2000, 3000, 700, 2100], shipped
assert float(ini['Traffic']['fEncounterSpawnReach']) >= shipped[1] / 0.7, 'a second ring fits inside the reach for the fastest ride'

profiles = configparser.ConfigParser(interpolation=None, strict=False)
profiles.optionxform = str
profiles.read(root / 'config/NewVegasDrivables.ini', encoding='utf-8')
speeds = {}
for section in profiles.sections():
    if re.fullmatch(r'Vehicle\d+', section) and 'fTopSpeed' in profiles[section]:
        speeds.setdefault(profiles[section].get('sClass', section), float(profiles[section]['fTopSpeed']))
for slow in ('Pedal bicycle', 'Saddle horse'):
    assert speeds[slow] <= shipped[2] + 10, (slow, speeds[slow])
for fast in ('Pre-war sedan', 'Off-road dune buggy', 'Pre-war motorcycle'):
    assert speeds[fast] >= shipped[3], (fast, speeds[fast])

checks = r'''
#include "drivables/SpawnRings.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace Drivables::SpawnRings;
static bool Near(float a, float b) { return std::fabs(a - b) < 0.5f; }
int main() {
 Tunables tune;
 assert(Near(Nearest(tune, 0), 2000) && Near(Nearest(tune, 690), 2000) && Near(Nearest(tune, 708.75f), 2006.25f));
 assert(Near(Nearest(tune, 2156), 3000) && Near(Nearest(tune, 5421), 3000) && Near(Nearest(tune, 1400), 2500));
 float radii[12];
 //an ambient spawn out to the encounter reach
 int rings = Radii(tune, 690, 5000, radii, 12);
 assert(rings == 2 && Near(radii[0], 2000) && Near(radii[1], 2000 / 0.7f));
 rings = Radii(tune, 2156, 5000, radii, 12);
 assert(rings == 2 && Near(radii[0], 3000) && Near(radii[1], 3000 / 0.7f));
 //no reach named is one step out
 rings = Radii(tune, 2156, 0, radii, 12);
 assert(rings == 2 && Near(radii[0], 3000) && Near(radii[1], 3000 / 0.7f));
 //a hunter held to 0.6 of a 3000 leash stays inside it
 rings = Radii(tune, 2156, 1800, radii, 12);
 assert(rings == 2 && Near(radii[0], 1260) && Near(radii[1], 1800));
 //a reach under the least distance is raised to it
 rings = Radii(tune, 2156, 300, radii, 12);
 assert(rings == 2 && Near(radii[0], 700) && Near(radii[1], 1000));
 //one distance for every ride, under the least it is raised to it
 Tunables old{700, 700, 0, 1};
 rings = Radii(Clamped(old), 2156, 5000, radii, 12);
 assert(rings == 4 && Near(radii[0], 1000) && Near(radii[3], 3000 / 0.7f));
 assert(Radii(tune, 690, 5000, radii, 1) == 1 && Radii(tune, 690, 5000, radii, 0) == 0);
 Tunables bad{-5, 10, -1, -1};
 Tunables fixed = Clamped(bad);
 assert(fixed.slow == kLeastDistance && fixed.fast == kLeastDistance && fixed.slowSpeed == 0 && fixed.fastSpeed == 1);
 std::puts("spawn ring contracts passed");
}
'''

with TemporaryDirectory(prefix='spawn-rings-') as folder:
    cpp = Path(folder) / 'harness.cpp'
    binary = Path(folder) / 'harness'
    cpp.write_text(checks)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(root), str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

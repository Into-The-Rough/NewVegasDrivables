"""Exercise the compiled pack routing and seated-axis selection used by the Flatbed."""

from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


car = (ROOT/'drivables/CarAnim.cpp').read_text()
rider = (ROOT/'drivables/RiderAnim.cpp').read_text()
constants = '\n'.join(re.findall(r'constexpr UInt32 k\w*BaseLow = [^;]+;', car+rider))
packs = re.search(r'static Pack s_packs\[\] = \{.*?\n\t\};', car, re.S)[0]
pack_ids = '\n'.join(re.findall(r'constexpr UInt8 k\w*Pack = \d+;', car))
names = re.search(r'static const char\* names\[kPackCount\] = \{(.*?)\};', car, re.S)[1].count('"drivables:')
axis = rider.split('&s_seatedRiderAxisCorrection,', 1)[1].split(');', 1)[0]
source = '''#include <cassert>
#include <cmath>
#include <cstring>
#include "dynamics/VehiclePresentation.h"
using UInt32 = unsigned int;
using UInt8 = unsigned char;
struct Pack { const char* folder; };
struct Config { unsigned driverIdleLow; bool boat; bool fixedWing; };
'''+constants+'\n'+packs+'\n'+pack_ids+'''
constexpr UInt8 kPackCount = sizeof(s_packs)/sizeof(s_packs[0]);
constexpr UInt8 kPackInvalid = 0xFF;
'''+function(car, 'static UInt8 ResolvePack')+'\n'+function(car, 'static UInt8 NamedDriver')+'''
float Axis(UInt32 s_seatedRiderBaseLow, Config s_cfg, UInt32 s_seatedRiderIdleFormID = 0) { return '''+axis+'''; }
int main() {
    assert(kPackCount == '''+str(names)+''');
    assert(ResolvePack(kTruckFlatbedBaseLow) == NamedDriver("drivables:truck_flatbed"));
    assert(!strcmp(s_packs[ResolvePack(kTruckFlatbedBaseLow)].folder, "truck_flatbed\\\\"));
    assert(NamedDriver("drivables:legacy_car") == 10);
    assert(!strcmp(s_packs[10].folder, ""));
    assert(ResolvePack(kCorvegaBaseLow) == 11);
    assert(ResolvePack(kBuggy736BaseLow) == 3);
    assert(ResolvePack(kHighwaymanBaseLow) == 4);
    assert(ResolvePack(0x24BA75) == ResolvePack(kHighwaymanBaseLow));
    assert(ResolvePack(0x0124BA75) == kPackInvalid);
    assert(ResolvePack(kDeathCarBaseLow) == 6);
    assert(ResolvePack(0) == kPackInvalid);
    assert(fabs(Axis(kTruckFlatbedBaseLow, {})-1.5707963268f) < 1e-6);
    assert(fabs(Axis(kTruckFlatbedBaseLow, {0xB48, false, false})-3.1415926536f) < 1e-6);
    assert(fabs(Axis(kFormID_GolfCartBaseLow, {0x24BA6F, false, false}, 0x2A24BA6F)-3.1415926536f) < 1e-6);
    assert(fabs(Axis(kFormID_GolfCartBaseLow, {0x24BA6F, false, false}, 0x3BCB)-1.5707963268f) < 1e-6);
    assert(fabs(Axis(kFormID_GolfCartBaseLow, {0x24BA6F, false, false})-1.5707963268f) < 1e-6);
    assert(fabs(Axis(kHighwaymanBaseLow, {})-1.5707963268f) < 1e-6);
}
'''
with tempfile.TemporaryDirectory(prefix='flatbed-pack-') as temp:
    path = Path(temp)/'harness.cpp'
    path.write_text(source)
    binary = Path(temp)/'harness'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(ROOT), str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
config = (ROOT/'config/NewVegasDrivables.ini').read_text().split('[Vehicle11]', 1)[1].split('\n[', 1)[0]
assert re.search(r'^sDriverIdleID=0$', config, re.M)
assert re.search(r'^fPassengerZOffset=15$', config, re.M)
assert 'fPassenger2ZOffset=-5.2' in config and 'fPassenger3ZOffset=-5.2' in config
print('PASS: dedicated Flatbed pack, correct body axis, legacy routes and rear passenger positions preserved')

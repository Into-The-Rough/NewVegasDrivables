"""a ride the player takes from traffic keeps only a small share of a tank: drawn between the two shares, never
more than the tank held, applied once when the player first gets in and before the ride counts as theirs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CapturedFuel.cpp').read_text(encoding='utf-8')
events = (root / 'drivables/RideEvents.cpp').read_text(encoding='utf-8')
traffic = (root / 'drivables/Traffic.cpp').read_text(encoding='utf-8')
project = (root / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8')
squash = lambda text: re.sub(r'\s+', '', text)


def block(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


mount = squash(block(events, 'void QueueVehicleEvent('))
assert mount.index('CapturedFuel::PlayerMounts(vehRefID);') < mount.index('VehicleAccess::Mounted(vehRefID);')
assert mount.index('actorRefID==pc->refID') < mount.index('CapturedFuel::PlayerMounts(vehRefID);')
taken = squash(block(source, 'void PlayerMounts(UInt32 vehRefID)'))
assert taken.index('VehicleAccess::IsRetained(vehRefID))return;') < taken.index('Persist(vehRefID,*profile)')
assert '!Traffic::Tracks(vehRefID)&&!RiderJourneys::Owns(vehRefID)&&!TrafficLeftovers::Tracks(vehRefID))return;' in taken
assert '!profile->fuelOn||profile->reactorCoolant)return;' in taken
assert 'CapturedFuel::ReadSettings(path);' in squash(traffic)
assert 'drivables\\CapturedFuel.cpp' in project and 'drivables\\CapturedFuel.h' in project

ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.optionxform = str
ini.read(root / 'config/DrivablesTraffic.ini', encoding='utf-8')
assert (ini['Traffic']['fCapturedFuelMin'], ini['Traffic']['fCapturedFuelMax']) == ('0.02', '0.08')
for key in ('fCapturedFuelMin', 'fCapturedFuelMax'):
    assert f'"{key}"' in source, key

checks = r'''
using UInt32 = unsigned;
#include "drivables/CapturedFuel.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace Drivables::CapturedFuel;
static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main() {
 assert(Near(Share(0.02f, 0.08f, 0), 0.02f) && Near(Share(0.02f, 0.08f, 0.5f), 0.05f) && Share(0.02f, 0.08f, 0.999f) < 0.08f);
 //off below zero, a most under the least is the least
 assert(Share(-1, 0.08f, 0.5f) < 0 && Share(1.5f, 2, 0.5f) < 0);
 assert(Near(Share(0.05f, 0.01f, 0.9f), 0.05f) && Near(Share(0.05f, 3, 0.9f), 0.05f));
 //a 55 tank holding 25 is cut to its share, one already lower keeps what it has
 assert(Near(Left(25, 55, 0.02f), 1.1f) && Near(Left(25, 55, 0.08f), 4.4f) && Near(Left(0.5f, 55, 0.08f), 0.5f));
 assert(Near(Left(0, 55, 0.08f), 0) && Near(Left(25, 55, -1), 25) && Near(Left(25, 0, 0.05f), 25));
 std::puts("captured fuel contracts passed");
}
'''

with TemporaryDirectory(prefix='captured-fuel-') as folder:
    cpp = Path(folder) / 'harness.cpp'
    binary = Path(folder) / 'harness'
    cpp.write_text(checks)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(root), str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

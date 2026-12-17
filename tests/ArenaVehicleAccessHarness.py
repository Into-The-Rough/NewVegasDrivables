"""Exercise production arena progress and delivery permission across save lifecycles."""
import os
import subprocess
import tempfile
from pathlib import Path

from RaceRewardsHarness import SERIALIZATION

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    begin = source.index(signature)
    end = source.index('{', begin) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    delivery = (ROOT / 'drivables/VehicleDelivery.cpp').read_text()
    with tempfile.TemporaryDirectory(prefix='arena-access-') as tmp:
        tmp = Path(tmp)
        (tmp / 'nvse').mkdir()
        (tmp / 'nvse/PluginAPI.h').write_text(SERIALIZATION)
        (tmp / 'delivery_refusal.h').write_text(function(delivery, 'const char* Refusal(UInt32 baseFormID)') + '\n' + function(delivery, 'const char* DebugRefusal(UInt32 baseFormID)'))
        for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            binary = tmp / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wno-multichar',
                '-include', str(ROOT / 'tests/msvc_compat.h'), '-include', str(ROOT / 'drivables/Config.h'),
                '-I', str(tmp), '-I', str(ROOT), *flags, str(ROOT / 'tests/ArenaVehicleAccessHarness.cpp'),
                str(ROOT / 'drivables/ArenaVehicleAccess.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
    core = (ROOT / 'Drivables.cpp').read_text()
    for name in ('OnWorldReset(loadingSave)', 'Save(ser)', 'PrepareLoad()', 'Load(ser, version, length)',
                 'ClearPersistent(loadingSave)', 'OnPostLoad(succeeded)', 'Update()'):
        assert f'ArenaVehicleAccess::{name}' in core
    spawn = function(core, 'static UInt32 CreateVehicle(')
    for call in ('kAddr_PlaceAtMe', '0x4698A0'):
        assert spawn.index('ArenaVehicleAccess::Refusal') < spawn.index(call)
    for wrapper in ('UInt32 SpawnVehicle(', 'UInt32 SpawnVehicleBeside('):
        assert 'CreateVehicle(' in function(core, wrapper)
    travel = (ROOT / 'drivables/RaceTravel.cpp').read_text()
    for name in ('bool Begin(', 'bool Go(', 'bool Return('):
        assert 'ArenaVehicleAccess::MayTravel' in function(travel, name)
    create = function(delivery, 'static UInt32 Create(')
    assert create.index('debug ? DebugRefusal(baseFormID) : Refusal(baseFormID)') < create.index('SpawnVehicle(baseFormID, pc)')
    print('PASS coordinator, low-level spawn, delivery and outbound/return travel wiring')


if __name__ == '__main__':
    main()

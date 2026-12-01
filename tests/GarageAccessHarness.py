"""Exercise production garage routing with native operations counted at the boundary."""
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BOUNDARY = r'''
#pragma once
#include <cstdint>
#include <cstring>
#define _TRUNCATE 0
 template<size_t N> void strncpy_s(char (&out)[N], const char* in, int){std::strncpy(out,in,N-1);out[N-1]=0;}
namespace Drivables {
 uint32_t BuiltinVehicleLow(uint32_t);
 struct Config { bool spawnDebug=false; };
 namespace ConfigMenu {bool GetGlobalConfig(Config&);}
 namespace VehicleGarage {bool IsStored(uint32_t);const char* Refusal(uint32_t);bool Retrieve(uint32_t,const char*&);bool Parked(uint32_t);}
 namespace CrashMarker {enum Cause{kCrash,kDelivery,kLocate};bool Place(uint32_t,Cause);}
 namespace VehicleAwards {bool Handles(uint32_t);bool Available(uint32_t);const char* Refusal(uint32_t);const char* Status(uint32_t);uint32_t Claim(uint32_t,const char**);}
 namespace RaceRewards {bool IsFormula(uint32_t);const char* Refusal(uint32_t);const char* Status(uint32_t);uint32_t Claim(uint32_t,const char**);}
 namespace AlienRecovery {bool IsCraft(uint32_t);const char* Refusal(uint32_t);void Request();}
 namespace VehicleDelivery {const char* Refusal(uint32_t);const char* RewardRefusal(uint32_t);const char* DebugRefusal(uint32_t);uint32_t Deliver(uint32_t,const char**);}
 namespace ArenaVehicleAccess {const char* Refusal(uint32_t);}
}
'''


def main():
    with tempfile.TemporaryDirectory(prefix='garage-access-') as directory:
        tmp = Path(directory)
        (tmp / 'Boundary.h').write_text(BOUNDARY)
        menu = (ROOT / 'drivables/ConfigMenu.cpp').read_text()
        recovery = re.search(r'if\s*\((!s_pendingSpawnRefID\s*&&\s*AlienRecovery::IsCraft\(s_pendingSpawnFormID\).*?)\)\s*\{', menu).group(1)
        (tmp / 'GarageMenuGate.h').write_text('namespace Drivables { bool MenuRecovers(uint32_t s_pendingSpawnFormID, uint32_t s_pendingSpawnRefID) { return ' + recovery + '; } }\n')
        for name in ['GarageAccess.cpp', 'GarageAccess.h']:
            shutil.copyfile(ROOT / 'drivables' / name, tmp / name)
        for name in ['VehicleGarage.h', 'VehicleAwards.h', 'VehicleDelivery.h', 'VehicleProfiles.h',
                     'RaceRewards.h', 'AlienRecovery.h', 'ConfigMenu.h', 'Config.h', 'ArenaVehicleAccess.h', 'CrashMarker.h']:
            (tmp / name).write_text('#include "Boundary.h"\n')
        for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            for mode in (0, 2):
                binary = tmp / f'{name}-{mode}'
                subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-I', str(tmp), *flags,
                                f'-DDRIVABLES_BUILD_MODE={mode}',
                                str(ROOT / 'tests/GarageAccessHarness.cpp'), str(tmp / 'GarageAccess.cpp'),
                                '-o', str(binary)], check=True)
                subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()

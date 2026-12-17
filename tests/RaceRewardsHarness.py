"""Exercise production reward state, race completion and save lifecycle."""
import os
import subprocess
import shutil
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERIALIZATION = r'''
#pragma once
#include <algorithm>
#include <cstring>
#include <vector>
struct NVSESerializationInterface {
    std::vector<unsigned char> data;
    unsigned type=0, version=0, cursor=0;
    bool OpenRecord(unsigned t,unsigned v){type=t;version=v;data.clear();cursor=0;return true;}
    void WriteRecord8(unsigned char n){data.push_back(n);}
    unsigned ReadRecordData(void* out,unsigned count){
        unsigned n=std::min(count,(unsigned)data.size()-cursor);
        if(n)std::memcpy(out,data.data()+cursor,n);
        cursor+=n;return n;
    }
};
'''


def main():
    source = (ROOT / 'drivables/Racing.cpp').read_text()
    start = source.index('\tstatic void Complete()')
    complete = source[start:source.index('\tstatic void FormatRaceTime', start)]
    menu = (ROOT / 'drivables/ConfigMenu.cpp').read_text()

    def block(signature):
        start = menu.index(signature)
        end = menu.index('{', start) + 1
        depth = 1
        while depth:
            depth += (menu[end] == '{') - (menu[end] == '}')
            end += 1
        return menu[start:end]

    claim_menu = block('const char* SpawnRefusal(UInt32 base)') + '\n' + block('void QueueSpawn(UInt32 vehicle, UInt32 fee = 0)')
    claim_menu += '\nvoid ProcessClaim(){' + block('if (s_spawnPending) {') + '}\n'
    with tempfile.TemporaryDirectory(prefix='race-rewards-') as tmp:
        tmp = Path(tmp)
        (tmp / 'nvse').mkdir()
        (tmp / 'drivables').mkdir()
        for name in ['RaceRewards.cpp', 'RaceRewards.h', 'VehicleAwards.h']:
            shutil.copyfile(ROOT / 'drivables' / name, tmp / 'drivables' / name)
        (tmp / 'drivables/VehicleDelivery.h').write_text(r'''
#pragma once
#include <cstdint>
using UInt8=uint8_t;
struct TESForm { UInt32 refID=0; unsigned typeID=0; };
struct TESObjectREFR:TESForm { TESForm* baseForm=nullptr; };
constexpr unsigned kFormType_TESObjectREFR=1;
namespace Drivables::VehicleDelivery {
 const char* Refusal(UInt32);
 UInt32 Deliver(UInt32,const char**);
 UInt32 DeliverReward(UInt32,const char**);
}
''')
        (tmp / 'drivables/VehicleProfiles.h').write_text('namespace Drivables { UInt32 BuiltinVehicleLow(UInt32); }\n')
        (tmp / 'drivables/RaceTravel.h').write_text('#include "dynamics/RaceCore.h"\nnamespace Drivables {namespace Racing {const RaceCore::Track* LoadedCourse();} namespace RaceTravel {bool Busy();bool InPlainWorld();}}\n')
        (tmp / 'drivables/VehicleAccess.h').write_text('namespace Drivables::VehicleAccess {bool GiveToPlayer(UInt32); }\n')
        (tmp / 'nvse/PluginAPI.h').write_text(SERIALIZATION)
        (tmp / 'drivables/SceneApi.h').write_text('namespace Drivables {TESForm* LookupForm(UInt32); }\n')
        (tmp / 'drivables/SpawnRetirement.h').write_text('namespace Drivables {bool SafeDeleteSpawnedRef(TESObjectREFR*,float fuse=2.f); }\n')
        (tmp / 'race_reward_finish.h').write_text(complete)
        (tmp / 'race_reward_menu.h').write_text(claim_menu)
        for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            binary = tmp / name
            command = [os.environ.get('CXX', 'g++'), '-std=c++17', '-Wno-multichar',
                       '-include', str(ROOT / 'tests/msvc_compat.h'),
                       '-include', str(ROOT / 'drivables/Config.h'),
                       '-I', str(tmp), '-I', str(ROOT), '-I', str(ROOT / 'drivables'), *flags,
                       str(ROOT / 'tests/RaceRewardsHarness.cpp'),
                       str(tmp / 'drivables/RaceRewards.cpp'), '-o', str(binary)]
            subprocess.run(command, check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()

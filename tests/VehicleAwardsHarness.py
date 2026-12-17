"""Run production award and notification state against native-boundary fixtures."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
STUB = r'''
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include <shared_mutex>
#include <functional>
using UInt32=uint32_t;
struct SRWLOCK { std::shared_mutex lock; };
#define SRWLOCK_INIT {}
inline void AcquireSRWLockExclusive(SRWLOCK* p){p->lock.lock();}
inline void ReleaseSRWLockExclusive(SRWLOCK* p){p->lock.unlock();}
inline void AcquireSRWLockShared(SRWLOCK* p){p->lock.lock_shared();}
inline void ReleaseSRWLockShared(SRWLOCK* p){p->lock.unlock_shared();}
#define _TRUNCATE 0
 template<size_t N> void strncpy_s(char (&out)[N],const char* in,int){std::strncpy(out,in,N-1);out[N-1]=0;}
struct NVSESerializationInterface {
 std::vector<uint8_t> data; unsigned cursor=0;
 bool OpenRecord(unsigned,unsigned){data.clear();cursor=0;return true;}
 bool WriteRecordData(const void* p,unsigned n){auto* b=static_cast<const uint8_t*>(p);data.insert(data.end(),b,b+n);return true;}
 unsigned ReadRecordData(void* p,unsigned n){n=std::min(n,unsigned(data.size())-cursor);std::memcpy(p,data.data()+cursor,n);cursor+=n;return n;}
};
enum {kFormType_TESQuest=1,kFormType_TESObjectREFR=2};
struct TESForm {unsigned typeID=0,refID=0;};
struct TESQuest:TESForm {enum {kFlag_Completed=2,kFlag_Failed=0x40};uint8_t questFlags=0;};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;bool deleted=false,destroyed=false;bool IsDeleted(){return deleted;}bool IsDestroyed(){return destroyed;}};
namespace Drivables {
 struct Config {UInt32 ridePopups=1;};
 TESForm* LookupForm(unsigned);
 const char* FormFullName(TESForm*);
 namespace RaceRewards {bool IsFormula(unsigned);}
 bool SafeDeleteSpawnedRef(TESObjectREFR*,float fuse=2.f);
 unsigned BuiltinVehicleLow(unsigned);
 namespace RaceTravel {bool Busy();bool InPlainWorld();}
 namespace Racing {void* LoadedCourse();}
 namespace VehicleAccess {bool GiveToPlayer(unsigned);bool IsRetained(unsigned);}
 namespace VehicleDelivery {unsigned DeliverReward(unsigned,const char**);}
}
void Log(const char*,...);
'''


def main():
    with tempfile.TemporaryDirectory(prefix='vehicle-awards-') as directory:
        tmp = Path(directory)
        (tmp / 'nvse').mkdir()
        (tmp / 'Boundary.h').write_text(STUB)
        for name in ['nvse/PluginAPI.h', 'nvse/GameForms.h', 'nvse/GameObjects.h',
                     'VehicleDelivery.h', 'VehicleAccess.h', 'VehicleProfiles.h', 'SceneApi.h', 'Config.h',
                     'RaceTravel.h', 'Log.h', 'windows.h', 'SpawnRetirement.h', 'FormName.h', 'RaceRewards.h']:
            (tmp / name).write_text('#include "Boundary.h"\n')
        for name in ['VehicleAwards.cpp', 'VehicleAwards.h', 'VehicleAwardPolicy.h',
                     'AwardNotification.cpp', 'AwardNotification.h']:
            shutil.copyfile(ROOT / 'drivables' / name, tmp / name)
        shutil.copyfile(ROOT / 'tests/VehicleAwardsHarness.cpp', tmp / 'Harness.cpp')
        for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g',
                '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            binary = tmp / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-pthread',
                            '-Wno-multichar', '-I', str(tmp), '-I', str(ROOT / 'drivables'),
                            *flags, str(tmp / 'Harness.cpp'), str(tmp / 'VehicleAwards.cpp'),
                            str(tmp / 'AwardNotification.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()

"""Replay non-coolant persistence against the frozen core; VehicleCoolantHarness covers v2 saves."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import sys

ROOT = Path(__file__).resolve().parents[1]
BASELINE = '2d159f85'
sys.path.insert(0, str(ROOT / 'tools'))
from core_inventory import inventory

parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
baseline = subprocess.check_output(['git', 'show', BASELINE + ':Drivables.cpp'], cwd=ROOT, text=True)


def function(source, name):
    row = next(row for row in inventory(source)['functions'] if row['short'] == name)
    return '\n'.join(source.splitlines()[row['start'] - 1:row['end']]) + '\n'


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


fixture = r'''
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <vector>
#include <map>
#include <set>
#include <limits>
#include <cassert>
#include <cmath>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
#else
using UInt32=unsigned;using UInt8=unsigned char;
#endif
static_assert(sizeof(UInt32)==4);
void Log(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);putchar('\n');va_end(args);}
std::vector<UInt8> bytes;unsigned cursor=0;UInt32 failOpen=0;bool failWrite=false;
bool openRecord(UInt32 type,UInt32 version){Log("open %08X %u",type,version);return type!=failOpen;}
bool writeData(const void* data,UInt32 length){
 Log("write %u",length);for(UInt32 i=0;i<length;++i){UInt8 value=((const UInt8*)data)[i];Log("byte %u",value);if(!failWrite)bytes.push_back(value);}return !failWrite;
}
void write32(UInt32 value){writeData(&value,4);}
void write8(UInt8 value){writeData(&value,1);}
UInt32 readData(void* out,UInt32 length){
 assert(cursor<=bytes.size());unsigned available=unsigned(bytes.size())-cursor,n=length<available?length:available;
 Log("read %u %u",length,n);if(n)std::memcpy(out,bytes.data()+cursor,n);cursor+=n;return n;
}
UInt32 read32(){UInt32 value=0;readData(&value,4);return value;}
UInt8 read8(){UInt8 value=0;readData(&value,1);return value;}
bool resolve(UInt32 id,UInt32* out){Log("resolve %u",id);if(!id||id==99)return false;*out=id+100;return true;}
struct NVSESerializationInterface {
 bool(*OpenRecord)(UInt32,UInt32)=openRecord;
 bool(*WriteRecordData)(const void*,UInt32)=writeData;
 void(*WriteRecord32)(UInt32)=write32;void(*WriteRecord8)(UInt8)=write8;
 UInt32(*ReadRecordData)(void*,UInt32)=readData;
 UInt32(*ReadRecord32)()=read32;UInt8(*ReadRecord8)()=read8;
 bool(*ResolveRefID)(UInt32,UInt32*)=resolve;
};
#include "drivables/VehiclePersistence.h"
namespace Drivables {
struct Config {bool oneBody=false;float fuelCap=100;bool reactorCoolant=false;};
unsigned randomState=0;
int Random(){randomState=randomState*1664525u+1013904223u;int value=(randomState>>8)&0x7FFF;Log("random %d",value);return value;}
namespace OneBody {
 UInt32 HullFor(UInt32 id){Log("hull %u",id);return id==3?900:0;}
 UInt32 MigratedHullFor(UInt32 id){Log("migrated %u",id);return id==103?900:0;}
}
}
#define rand Drivables::Random
'''
old = fixture + 'namespace Drivables {\nstd::map<UInt32,VehPersist> s_persist;\nstd::set<UInt32> s_lockedVehicles;\n'
for name in ['HasVehicleHistory', 'Persist', 'IsVehicleLocked', 'MoveVehicleState']:
    old += function(baseline, name)
old += r'''
namespace VehiclePersistence {
bool EmptyFuel(UInt32 id){auto fuel=s_persist.find(id);return fuel!=s_persist.end()&&fuel->second.fuel==0;}
void SetLocked(UInt32 id,bool locked){if(locked)s_lockedVehicles.insert(id);else s_lockedVehicles.erase(id);}
void Forget(UInt32 id){s_persist.erase(id);}
void Transfer(UInt32 from,UInt32 to){MoveVehicleState(s_persist,from,to);}
void Clear(){s_persist.clear();s_lockedVehicles.clear();}
'''
start = baseline.index("\t\tif (!ser->OpenRecord('DRVP', 1))")
end = baseline.index('\t\tSaveDoorDamage(ser);', start)
old += 'bool Save(NVSESerializationInterface* ser){\n' + baseline[start:end].replace('return;', 'return false;', 1) + 'return true;}\n'
for tag, name in [('DRVP', 'LoadFuel'), ('DRVL', 'LoadLocks')]:
    body = block(baseline, "else if (type == '" + tag + "')")
    old += 'void ' + name + '(NVSESerializationInterface* ser,UInt32 length' + (',UInt32 version' if name == 'LoadFuel' else '') + '){do {' + body[body.index('{') + 1:-1] + '}while(false);}\n'
old += '}\n}\n'
owner = (ROOT / 'drivables/VehiclePersistence.cpp').read_text()
new = fixture + '\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
scenarios = r'''
using namespace Drivables;
void dump(){for(auto& e:s_persist){UInt32 bits;std::memcpy(&bits,&e.second.fuel,4);Log("fuel %u %08X %u",e.first,bits,e.second.tier);}for(auto id:s_lockedVehicles)Log("lock %u",id);}
int main(){
 NVSESerializationInterface api;Config config;
 for(bool hull:{false,true})for(float cap:{0.f,10.f,33.f,34.f,35.f,100.f,10000.f}){
  VehiclePersistence::Clear();randomState=22;config={hull,cap};
  for(UInt32 id:{3ul,9ul,3ul,0ul,900ul,8ul}){
   Log("history %u %u",id,HasVehicleHistory(id));auto& p=Persist(id,config);
   p.tier=UInt8(id%8);Log("identity %u",&p==&Persist(id,config));dump();
  }
 }
 for(float fuel:{0.f,-0.f,1.f,-1.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){
  s_persist[7]={fuel,3};Log("empty %u %u",VehiclePersistence::EmptyFuel(7),VehiclePersistence::EmptyFuel(77));
 }
 VehiclePersistence::Clear();config={false,75};
 for(UInt32 id:{9ul,2ul,7ul,1ul}){Persist(id,config).tier=UInt8(id);VehiclePersistence::SetLocked(id,true);}
 VehiclePersistence::SetLocked(7,false);VehiclePersistence::Forget(9);dump();
 VehiclePersistence::Transfer(2,7);VehiclePersistence::Transfer(99,7);VehiclePersistence::Transfer(1,1);dump();
 //the v2 write contract is exercised by VehicleCoolantHarness, not the v1 byte comparison
 failOpen=0;failWrite=false;VehiclePersistence::Clear();dump();
 for(bool locks:{false,true}){
  bytes.clear();write32(5);
  for(UInt32 id:{2ul,3ul,99ul,0ul,2ul}){write32(id);if(!locks){float fuel=float(bytes.size())*.25f;writeData(&fuel,4);write8(UInt8(bytes.size()));}}
  for(unsigned length=0;length<=bytes.size();++length){
   VehiclePersistence::Clear();cursor=0;Log("load %u %u",locks,length);
   if(locks)VehiclePersistence::LoadLocks(&api,length);else VehiclePersistence::LoadFuel(&api,length);dump();Log("cursor %u",cursor);
  }
  UInt32 bad=0xFFFFFFFF;std::memcpy(bytes.data(),&bad,4);cursor=0;VehiclePersistence::Clear();
  if(locks)VehiclePersistence::LoadLocks(&api,UInt32(bytes.size()));else VehiclePersistence::LoadFuel(&api,UInt32(bytes.size()));dump();
 }
}
'''
work = ROOT / 'build/core_to_5000/vehicle_persistence'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='owner-', dir=work if args.native else None) as folder:
    folder = Path(folder)
    modes = ([('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else
             [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        outputs = []
        for name, code in [('baseline', old), ('owner', new)]:
            cpp = folder / (name + '.cpp')
            exe = folder / (name + '-' + mode + ('.exe' if args.native else ''))
            cpp.write_text(code + scenarios)
            if args.native:
                def windows(path):
                    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
                bat = folder / (name + '-' + mode + '.bat')
                command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags, '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
                bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
                subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=folder, check=True)
            else:
                subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)]))
        if outputs[0] != outputs[1]:
            import difflib
            raise AssertionError(''.join(difflib.unified_diff(outputs[0].decode().splitlines(True), outputs[1].decode().splitlines(True)))[:12000])
        print(mode + ': exact byte/event/state replay matches ' + BASELINE + ' (' + str(len(outputs[0].splitlines())) + ' records)')

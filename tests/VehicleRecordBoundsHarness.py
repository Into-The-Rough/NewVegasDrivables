"""Check real DRVP/DRVL loaders against the bounded NVSE record contract."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path)
parser.add_argument('--revision')
parser.add_argument('--expect-baseline-failure', action='store_true')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
source = (subprocess.check_output(['git', 'show', args.revision + ':Drivables.cpp'], cwd=ROOT, text=True)
          if args.revision else (args.source or ROOT / 'Drivables.cpp').read_text())


def block(text, marker):
    start = text.index(marker)
    opening = text.index('{', start)
    depth = 1
    for end in range(opening + 1, len(text)):
        depth += (text[end] == '{') - (text[end] == '}')
        if not depth:
            return text[start:end + 1]
    raise AssertionError(marker)


fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <map>
#include <set>
#include <stdexcept>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
#else
using UInt32=unsigned;using UInt8=unsigned char;
#endif
static_assert(sizeof(UInt32)==4);
constexpr UInt8 kNuclearRackUninitialized=255;
struct VehPersist {float fuel;UInt8 tier;bool coolantInitialized=false;UInt8 nuclearRounds=kNuclearRackUninitialized;};
std::map<UInt32,VehPersist> s_persist;
std::set<UInt32> s_lockedVehicles;
namespace OneBody {UInt32 MigratedHullFor(UInt32 id){return id==103?900:0;}}
void Log(const char*,...){}
std::vector<UInt8> bytes;unsigned cursor=0,reads=0,shortReads=0;
UInt32 readData(void* out,UInt32 length){
 if(++reads>64)throw std::runtime_error("unbounded record loop");
 unsigned available=unsigned(bytes.size())-cursor,n=length<available?length:available;
 if(n!=length)++shortReads;
 if(n)std::memcpy(out,bytes.data()+cursor,n);
 cursor+=n;return n;
}
UInt32 read32(){UInt32 value=0;readData(&value,4);return value;}
UInt8 read8(){UInt8 value=0;readData(&value,1);return value;}
bool resolve(UInt32 id,UInt32* out){if(!id||id==99)return false;*out=id+100;return true;}
struct NVSESerializationInterface {
 UInt32(*ReadRecord32)()=read32;
 UInt32(*ReadRecordData)(void*,UInt32)=readData;
 UInt8(*ReadRecord8)()=read8;
 bool(*ResolveRefID)(UInt32,UInt32*)=resolve;
};
void Load(NVSESerializationInterface* ser,UInt32 type,UInt32 length){do {
'''
if 'VehiclePersistence::LoadFuel(ser, length' in source:
    fixture = fixture.removesuffix('void Load(NVSESerializationInterface* ser,UInt32 type,UInt32 length){do {\n')
    owner = (ROOT / 'drivables/VehiclePersistence.cpp').read_text()
    fixture += 'namespace VehiclePersistence {\n'
    for name in ['LoadFuel', 'LoadLocks']:
        fixture += block(owner, 'void VehiclePersistence::' + name).replace('VehiclePersistence::', '', 1) + '\n'
    fixture += '}\nvoid Load(NVSESerializationInterface* ser,UInt32 type,UInt32 length){\n'
    fixture += "if(type=='DRVP')VehiclePersistence::LoadFuel(ser,length,1);else if(type=='DRVL')VehiclePersistence::LoadLocks(ser,length);}\n"
else:
    for tag in ['DRVP', 'DRVL']:
        fixture += block(source, "else if (type == '" + tag + "')").replace('else if', 'if', 1) + '\n'
    fixture += '}while(false);}\n'
fixture += r'''
void write32(UInt32 n){for(unsigned i=0;i<4;++i)bytes.push_back(UInt8(n>>(i*8)));}
void row(UInt32 id,float fuel,UInt8 tier,bool locks){
 write32(id);if(locks)return;UInt32 n;std::memcpy(&n,&fuel,4);write32(n);bytes.push_back(tier);
}
void reset(){bytes.clear();cursor=reads=shortReads=0;s_persist.clear();s_lockedVehicles.clear();}
int main(){
 unsigned checks=0,failures=0;
 auto check=[&](bool ok){++checks;if(!ok)++failures;};
 NVSESerializationInterface api;
 for(bool locks:{false,true}){
  UInt32 tag=locks?'DRVL':'DRVP';
  for(unsigned count:{0u,1u,2u,10u,0xFFFFFFFFu})for(unsigned length=0;length<22;++length){
   reset();write32(count);row(2,12.5f,3,locks);row(3,4.25f,7,locks);bytes.resize(length,0);
   bool malformed=length<4||(count>(length-4)/(locks?4u:9u));
   bool threw=false;
   try{Load(&api,tag,length);}catch(const std::runtime_error&){threw=true;}
   check(!threw&&!shortReads);
   if(malformed)check(s_persist.empty()&&s_lockedVehicles.empty());
  }
  reset();write32(4);row(2,12.5f,3,locks);row(2,17.25f,4,locks);row(99,88,5,locks);row(3,4.25f,7,locks);
  Load(&api,tag,UInt32(bytes.size()));check(!shortReads&&cursor==bytes.size());
  if(locks)check(s_lockedVehicles==std::set<UInt32>({102,103}));
  else check(s_persist.size()==2&&s_persist[102].fuel==17.25f&&s_persist[102].tier==4
             &&s_persist[900].fuel==4.25f&&s_persist[900].tier==7);
 }
 std::printf("VehicleRecordBounds: %u checks, %u failures\n",checks,failures);
 return failures?1:0;
}
'''
work = ROOT / 'build/core_to_5000/vehicle_persistence'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='bounds-', dir=work if args.native else None) as folder:
    folder = Path(folder)
    cpp = folder / 'bounds.cpp'
    cpp.write_text(fixture)
    modes = ([('win32', ['/O2']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else
             [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        exe = folder / (mode + ('.exe' if args.native else ''))
        if args.native:
            def windows(path):
                return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
            bat = folder / (mode + '.bat')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                             '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community'
                           '\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=folder, check=True)
        else:
            subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(exe)], check=True)
        result = subprocess.run([str(exe)])
        assert result.returncode == (1 if args.expect_baseline_failure else 0)

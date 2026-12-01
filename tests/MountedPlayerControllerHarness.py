"""Replay the complete gravity owner and actual controller primitives against 6c3826f5."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BASE = '6c3826f5'
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
parser.add_argument('--source-root', type=Path, default=ROOT)
args = parser.parse_args()


def read(name):
    path = args.source_root / name
    return (path if path.exists() else ROOT / name).read_text()


def frozen(name):
    return subprocess.check_output(['git', 'show', BASE + ':' + name], cwd=ROOT, text=True)


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def stripped(source):
    return '\n'.join(line for line in source.splitlines() if not line.startswith(('#include', '#pragma once')))


old = frozen('Drivables.cpp')
core = read('Drivables.cpp')
owner = read('drivables/MountedPlayerController.cpp')
assert 'CoreState' not in owner and 's_cur' not in owner
for name in ['LogPlayerControllerState', 'HoldMountedPlayerController', 'RestoreMountedPlayerController',
             's_playerGravityOwned', 's_playerGravityReassertLogged', 's_savedPlayerGravityMult']:
    assert name not in core, 'select the actual integrated source or explicit --source-root preview'
for name, count in [('Hold', 6), ('Restore', 4), ('Log', 3), ('Owned', 1)]:
    assert core.count('MountedPlayerController::' + name + '(') == count, name
assert 'else if (MountedPlayerController::Owned())\n\t\t\tMountedPlayerController::Restore(PlayerCharacter::GetSingleton(), "world-reset-orphan");' in core
helpers = []
for filename, marker in [('Drivables.cpp', 'UInt8* GetCharCtrl('),
                         ('Drivables.cpp', 'void ResetFallTime(Actor* actor, UInt8* rawCtrl)'),
                         ('Drivables.cpp', 'void ResetFallTime(Actor* actor)'),
                         ('drivables/ParkedVehicles.cpp', 'void SetWalkerVelocity('),
                         ('drivables/ParkedVehicles.cpp', 'void ClearWalkerVelocity('),
                         ('drivables/ParachuteRuntime.cpp', 'void ClearChutePeak()')]:
    actual = block(read(filename), marker)
    assert actual == block(frozen(filename), marker), marker
    event = marker.split('(')[0].split()[-1]
    if marker.endswith('rawCtrl)'):
        event += 'Cached'
    helpers.append(actual.replace('{', '{ Trace("' + event + '");', 1))

fixture = r'''
#ifdef _MSC_VER
#define NOMINMAX
#include "internal/prefix.h"
#else
#include <cstdint>
using UInt8=unsigned char;
using UInt32=std::uint32_t;
struct NiVector3 {float x,y,z;};
struct alignas(16) hkVector4 {float x,y,z,w;};
struct hkpCharacterProxy {unsigned char prefix[0x10];hkVector4 velocity;};
struct SurfaceInfo {UInt32 supportedState;unsigned char rest[0x3c];};
struct bhkCharacterController {
 unsigned char prefix[8];void*refObject;
 unsigned char beforeSupport[0x480-8-sizeof(void*)];SurfaceInfo surfaceInfo;
 unsigned char beforeVelocity[0x30];hkVector4 velocity;
 unsigned char beforeFall[0x44];float startingHeight,fallTimeElapsed,gravityMult;
};
struct BaseProcess {unsigned char prefix[0x28];UInt32 processLevel;unsigned char gap[0x138-0x2c];bhkCharacterController*charCtrl;};
using HighProcess=BaseProcess;
struct Actor {unsigned char prefix[0x0c];UInt32 refID;unsigned char beforePosition[0x20];NiVector3 position;unsigned char beforeProcess[0x2c];BaseProcess*baseProcess;};
struct PlayerCharacter:Actor {};
#endif
#include "drivables/MountedPlayerController.h"
#include <cassert>
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <limits>
#include <string>
#include <vector>
#include <type_traits>
static_assert(sizeof(UInt32)==4);
static_assert(offsetof(Actor,refID)==0x0c&&offsetof(Actor,position)==0x30&&offsetof(Actor,baseProcess)==0x68);
static_assert(offsetof(BaseProcess,processLevel)==0x28&&offsetof(HighProcess,charCtrl)==0x138);
static_assert(offsetof(bhkCharacterController,refObject)==8&&offsetof(bhkCharacterController,surfaceInfo)==0x480);
static_assert(offsetof(bhkCharacterController,velocity)==0x4f0&&offsetof(bhkCharacterController,startingHeight)==0x544);
static_assert(offsetof(bhkCharacterController,fallTimeElapsed)==0x548&&offsetof(bhkCharacterController,gravityMult)==0x54c);
static_assert(offsetof(hkpCharacterProxy,velocity)==0x10);
#ifdef _MSC_VER
static_assert(std::is_same_v<UInt32,unsigned long>);
//native SDK classes have engine vtables; these buffers bind only their actual data fields.
template<class T> struct Storage {alignas(16) unsigned char bytes[sizeof(T)]{};T*get(){return reinterpret_cast<T*>(bytes);}};
#else
template<class T> struct Storage {T value{};T*get(){return &value;}};
#endif
static Storage<PlayerCharacter> playerStorage;
static Storage<HighProcess> processStorage;
static Storage<bhkCharacterController> firstStorage,secondStorage;
static Storage<hkpCharacterProxy> firstProxyStorage,secondProxyStorage;
static PlayerCharacter*pc=playerStorage.get();
static HighProcess*process=processStorage.get();
static bhkCharacterController*cc=firstStorage.get(),*replacement=secondStorage.get();
static hkpCharacterProxy*proxy=firstProxyStorage.get(),*replacementProxy=secondProxyStorage.get();
static std::vector<std::string> events;
static unsigned getterCount=0,logCount=0,checks=0;
void Trace(const char*name){events.emplace_back(name);if(!std::strcmp(name,"GetCharCtrl"))++getterCount;}
void Log(const char*format,...){char buffer[1024];va_list ap;va_start(ap,format);std::vsnprintf(buffer,sizeof buffer,format,ap);va_end(ap);events.emplace_back(buffer);++logCount;}
namespace Drivables {
static float s_fallPeakVz=0;
HELPERS
namespace Frozen {
static bool s_playerGravityOwned=false;
static bool s_playerGravityReassertLogged=false;
static float s_savedPlayerGravityMult=1.0f;
FROZEN
void Hold(PlayerCharacter*p,const char*s=nullptr){HoldMountedPlayerController(p,s);}
void Restore(PlayerCharacter*p,const char*s){RestoreMountedPlayerController(p,s);}
void Log(const char*s,PlayerCharacter*p){LogPlayerControllerState(s,p);}
bool Owned(){return s_playerGravityOwned;}
}
}
OWNER
struct Api {void(*hold)(PlayerCharacter*,const char*);void(*restore)(PlayerCharacter*,const char*);void(*log)(const char*,PlayerCharacter*);bool(*owned)();};
static Api oldApi={Drivables::Frozen::Hold,Drivables::Frozen::Restore,Drivables::Frozen::Log,Drivables::Frozen::Owned};
static Api newApi={Drivables::MountedPlayerController::Hold,Drivables::MountedPlayerController::Restore,Drivables::MountedPlayerController::Log,Drivables::MountedPlayerController::Owned};
unsigned Bits(float value){unsigned bits;std::memcpy(&bits,&value,4);return bits;}
void Snapshot(const Api&a){char text[1024];std::snprintf(text,sizeof text,
 "state %u %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x",
 a.owned(),Bits(Drivables::s_fallPeakVz),Bits(cc->gravityMult),Bits(cc->startingHeight),Bits(cc->fallTimeElapsed),Bits(cc->velocity.x),Bits(cc->velocity.y),Bits(cc->velocity.z),Bits(cc->velocity.w),
 Bits(proxy->velocity.x),Bits(proxy->velocity.y),Bits(proxy->velocity.z),Bits(proxy->velocity.w),
 Bits(replacement->gravityMult),Bits(replacement->startingHeight),Bits(replacement->fallTimeElapsed),Bits(replacement->velocity.x),Bits(replacement->velocity.y),Bits(replacement->velocity.z),Bits(replacement->velocity.w),
 Bits(replacementProxy->velocity.x),Bits(replacementProxy->velocity.y),Bits(replacementProxy->velocity.z),Bits(replacementProxy->velocity.w),unsigned(pc->refID),unsigned(process->processLevel),getterCount,logCount);
 events.emplace_back(text);
}
void Connect(){pc->baseProcess=process;process->processLevel=0;process->charCtrl=cc;cc->refObject=reinterpret_cast<decltype(cc->refObject)>(proxy);replacement->refObject=reinterpret_cast<decltype(replacement->refObject)>(replacementProxy);}
void Motion(){cc->velocity={1,2,3,4};proxy->velocity={5,6,7,8};replacement->velocity={11,12,13,14};replacementProxy->velocity={15,16,17,18};cc->startingHeight=44;cc->fallTimeElapsed=55;replacement->startingHeight=144;replacement->fallTimeElapsed=155;Drivables::s_fallPeakVz=259.7f;}
void Reset(const Api&a){a.restore(nullptr,"reset");Connect();pc->refID=0x14;pc->position.x=13;pc->position.y=27;pc->position.z=123.25f;cc->surfaceInfo.supportedState=2;replacement->surfaceInfo.supportedState=1;cc->gravityMult=1;replacement->gravityMult=3;Motion();events.clear();getterCount=logCount=0;}
void Expect(bool value){assert(value);++checks;}
void ClearMotion(bhkCharacterController*c,hkpCharacterProxy*p){Expect(c->velocity.x==0&&c->velocity.y==0&&c->velocity.z==0&&c->velocity.w==0);Expect(p->velocity.x==0&&p->velocity.y==0&&p->velocity.z==0&&p->velocity.w==0);Expect(c->startingHeight==pc->position.z&&c->fallTimeElapsed==0&&Drivables::s_fallPeakVz==0);}
void Contracts(const Api&a){
 Reset(a);a.hold(nullptr,"null");Expect(events.empty()&&!a.owned()&&Drivables::s_fallPeakVz==259.7f);
 pc->baseProcess=nullptr;a.hold(pc,nullptr);Expect(getterCount==1&&logCount==0&&!a.owned()&&Drivables::s_fallPeakVz==259.7f);
 Connect();cc->gravityMult=2;a.hold(pc,nullptr);Expect(a.owned()&&cc->gravityMult==0);ClearMotion(cc,proxy);
 Motion();cc->gravityMult=std::numeric_limits<float>::quiet_NaN();a.hold(pc,nullptr);Expect(logCount==2);ClearMotion(cc,proxy);
 cc->gravityMult=.25f;a.hold(pc,nullptr);cc->gravityMult=std::numeric_limits<float>::infinity();a.hold(pc,nullptr);cc->gravityMult=-3;a.hold(pc,nullptr);a.hold(pc,nullptr);
 Expect(logCount==2);a.restore(pc,"release");Expect(!a.owned()&&cc->gravityMult==-3&&logCount==4);ClearMotion(cc,proxy);
 Reset(a);cc->gravityMult=std::numeric_limits<float>::quiet_NaN();a.hold(pc,nullptr);a.restore(pc,"release");Expect(cc->gravityMult==1);
 Reset(a);cc->gravityMult=-0.f;a.hold(pc,nullptr);a.restore(pc,"release");Expect(Bits(cc->gravityMult)==Bits(-0.f));
 Reset(a);cc->gravityMult=7;a.hold(pc,nullptr);process->charCtrl=nullptr;Motion();a.hold(pc,"absent");Expect(a.owned()&&Drivables::s_fallPeakVz==259.7f);a.restore(pc,"missing");Expect(!a.owned()&&Drivables::s_fallPeakVz==0&&cc->gravityMult==0);process->charCtrl=cc;cc->gravityMult=9;a.hold(pc,nullptr);a.restore(pc,"new");Expect(cc->gravityMult==9);
 Reset(a);cc->gravityMult=2;a.hold(pc,nullptr);process->charCtrl=replacement;replacement->gravityMult=0;a.restore(pc,"replacement");Expect(replacement->gravityMult==2&&cc->gravityMult==0);ClearMotion(replacement,replacementProxy);
 Reset(a);cc->gravityMult=8;a.restore(pc,"unowned");Expect(!a.owned()&&cc->gravityMult==8&&getterCount==4&&logCount==2);ClearMotion(cc,proxy);
 Reset(a);a.restore(nullptr,"null");Expect(getterCount==0&&logCount==2&&Drivables::s_fallPeakVz==0);
 Reset(a);a.hold(pc,nullptr);unsigned before=getterCount,logs=logCount;for(unsigned i=0;i<100;++i)a.hold(pc,nullptr);Expect(getterCount-before==200&&logCount==logs);
 Reset(a);Drivables::ResetFallTime(pc);Expect(cc->startingHeight==123.25f&&cc->fallTimeElapsed==0);Drivables::ResetFallTime(nullptr,nullptr);Snapshot(a);
}
void Sequence(const Api&a,unsigned seed){
 Reset(a);float values[]={1.f,-2.5f,0.f,-0.f,.25f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()};
 cc->gravityMult=values[seed%8];replacement->gravityMult=values[(seed/8)%8];
 for(unsigned frame=0;frame<24;++frame){unsigned mode=(seed+frame*7)%14;PlayerCharacter*p=pc;Connect();Motion();pc->position.z=float(seed)*.25f+float(frame);pc->refID=0x14+(seed%2);cc->surfaceInfo.supportedState=(seed+frame)%3;
  if(frame%4==1)cc->gravityMult=values[(seed+frame)%8];
  switch(mode){case 0:p=nullptr;break;case 1:pc->baseProcess=nullptr;break;case 2:process->processLevel=2;break;case 3:process->processLevel=3;break;case 4:process->processLevel=0xff;break;case 5:process->charCtrl=nullptr;break;case 6:cc->refObject=nullptr;break;case 7:process->charCtrl=replacement;break;case 8:process->processLevel=1;break;case 9:process->processLevel=0x100;break;}
  if(frame%9==7)a.restore(p,"restore");else if(frame%7==6)a.log("inspect",p);else a.hold(p,frame%3?nullptr:"hold");Snapshot(a);
 }
 Connect();a.restore(pc,"end");Snapshot(a);
}
int main(){
 Contracts(oldApi);auto contract=events;Contracts(newApi);Expect(events==contract);
 unsigned long long records=0;for(unsigned seed=0;seed<896;++seed){Sequence(oldApi,seed);auto expected=events;Sequence(newApi,seed);if(events!=expected){size_t i=0;while(i<events.size()&&i<expected.size()&&events[i]==expected[i])++i;std::printf("mismatch sequence %u event %zu\nold: %s\nnew: %s\n",seed,i,i<expected.size()?expected[i].c_str():"END",i<events.size()?events[i].c_str():"END");return 1;}records+=events.size();}
 std::printf("mounted player controller: 896 sequences, %llu exact ordered records; %u contract assertions; actual controller/velocity/fall/chute helpers; 14 core consumer sites\n",records,checks);
}
'''
old_bodies = '\n'.join(block(old, 'static void ' + name + '(') for name in
                       ['LogPlayerControllerState', 'HoldMountedPlayerController', 'RestoreMountedPlayerController'])
candidate = '#ifdef _MSC_VER\n#include "drivables/MountedPlayerController.cpp"\n#else\n' + stripped(owner) + '\n#endif'
fixture = fixture.replace('HELPERS', '\n'.join(helpers)).replace('FROZEN', old_bodies).replace('OWNER', candidate)
work = ROOT / 'build/core_to_10000/mounted_player_controller/replay' / ('native' if args.native else 'host')
work.mkdir(parents=True, exist_ok=True)
(work / 'replay.cpp').write_text(fixture)


def win(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


with tempfile.TemporaryDirectory(prefix='run-', dir=work if args.native else None) as directory:
    directory = Path(directory)
    cpp = directory / 'replay.cpp'
    cpp.write_text(fixture)
    modes = ([('optimized', ['/O2', '/fp:precise']), ('rtc', ['/Od', '/RTC1', '/fp:precise'])]
             if args.native else [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        exe = directory / (mode + ('.exe' if args.native else ''))
        if args.native:
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++20', '/EHsc', '/DRUNTIME', '/DRUNTIME_VERSION=0x040020D0',
                                               *flags, '/I' + win(args.source_root), '/I' + win(ROOT),
                                               '/I' + win(ROOT / 'drivables'),
                                               '/I' + win(ROOT / 'internal'), '/I' + win(ROOT / 'nvse'),
                                               win(cpp), '/Fe:' + win(exe)])
            bat = directory / (mode + '.bat')
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(bat)], cwd=directory, check=True)
        else:
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, '-I', str(args.source_root), '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

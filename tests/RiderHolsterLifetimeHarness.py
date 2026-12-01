"""Test native holster continuations against production ride identity checks."""
from pathlib import Path
import argparse
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--integration-preview', action='store_true')
parser.add_argument('--baseline', action='store_true')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
WORK = ROOT / 'build/core_to_5000/rider_holster/replay' / ('native' if args.native else 'host')
WORK.mkdir(parents=True, exist_ok=True)
base = ROOT / 'build/core_to_5000/rider_holster/integration_preview' if args.integration_preview else ROOT
source = (base / 'drivables/RiderAnim.cpp').read_text()
baseline_source = subprocess.check_output(['git', 'show', '78c93a79:drivables/RiderAnim.cpp'], cwd=ROOT, text=True)
if args.baseline:
    source = baseline_source
core = (ROOT / 'Drivables.cpp').read_text()
if 'RideContinuation::Token RideContinuation::Capture(' not in core:
    core = (ROOT / 'build/core_to_5000/rider_helpers/integration_preview/Drivables.cpp').read_text()


def function(text, marker):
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
#include <cstdint>
#include <functional>
#include <map>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
using UInt8=unsigned char;using UInt32=unsigned long;
#define __thiscall
#endif
#include "drivables/RideContinuation.h"
struct TESForm {UInt32 refID=0;};class TESObjectREFR:public TESForm {};
struct AnimData {};
std::vector<unsigned> calls;std::function<void()> callback;
unsigned callbackAt=0,callbacks=0,stale=0;bool invalidated=false;
void event(unsigned id){if(invalidated)++stale;calls.push_back(id);if(callback&&callbackAt==id){++callbacks;callback();}}
class Actor;
class BaseProcess {public:AnimData* data=nullptr;bool wants=true,out=true;unsigned action=0;
 AnimData* GetAnimData(){return data;}
 bool GetWantsWeaponOut(){event(10);return wants;}
 bool IsWeaponOut(){event(11);return out;}
 unsigned GetCurrentAction(){event(12);return action;}
 void SetWantsWeaponOut(bool value){wants=value;event(2);}
 void SetWeaponOut(Actor*,bool value){out=value;event(3);}
};
class Actor:public TESObjectREFR {public:BaseProcess* baseProcess=nullptr;
 void SetWantsWeaponOut(bool value){baseProcess->wants=value;event(1);}};
class PlayerCharacter:public Actor {public:AnimData* animData1stPerson=nullptr;
 static PlayerCharacter* current;static PlayerCharacter* GetSingleton(){return current;}};
PlayerCharacter player,replacementPlayer;PlayerCharacter* PlayerCharacter::current=&player;
TESObjectREFR vehicle,replacementVehicle;BaseProcess process,replacementProcess;
AnimData animation,replacementAnimation;std::map<UInt32,TESForm*> forms;
struct BSAnimGroupSequence {};
#ifdef _MSC_VER
void __fastcall Queue(Actor*,void*,UInt32,BSAnimGroupSequence*){event(4);}
#else
void Queue(Actor*,UInt32,BSAnimGroupSequence*){event(4);}
#endif
const std::uintptr_t kAddr_QueueAnimAction=(std::uintptr_t)&Queue;
void QueueAnimAction(Actor* actor,int action,BSAnimGroupSequence* sequence){Queue(actor,UInt32(action),sequence);}
enum {kAnimAction_None=0,kAnimAction_Equip_Weapon,kAnimAction_Unequip_Weapon,kAnimAction_Reload,
 kAnimAction_ReloadLoopStart,kAnimAction_ReloadLoopEnd,kAnimAction_ReloadLoop};
namespace Drivables {
struct Session {UInt32 vehicleID=77;bool driving=true,driveActive=true;}bank,otherBank;
Session* s_cur=&bank;unsigned s_cycleAPGeneration=0;
#define s_vehRefID (s_cur->vehicleID)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
TESForm* LookupForm(UInt32 id){auto found=forms.find(id);return found==forms.end()?nullptr:found->second;}
TESObjectREFR* ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
bool s_bicycleWeaponHolsterIssued=false;
void Log(const char*,...){event(13);}
'''
for marker in ['RideContinuation::Token RideContinuation::Capture(', 'bool RideContinuation::Current(']:
    fixture += function(core, marker) + '\n'
for marker in ['void HolsterBicycleWeapon(', 'void HolsterCarDriverWeapon(']:
    fixture += function(source, marker) + '\n'
    frozen = function(baseline_source, marker)
    frozen = re.sub(r'\b(HolsterBicycleWeapon|HolsterCarDriverWeapon)\b', r'Baseline\1', frozen)
    fixture += frozen + '\n'
fixture += r'''
}
using namespace Drivables;
unsigned failures=0,checks=0,path=0;
void Check(bool okay,const char* name){++checks;if(!okay){++failures;std::printf("FAIL %s path %u\n",name,path);}}
void Reset(){
 s_cur=&bank;bank=Session();otherBank=Session();++s_cycleAPGeneration;
 player.refID=replacementPlayer.refID=14;vehicle.refID=replacementVehicle.refID=77;
 forms={{14,&player},{77,&vehicle}};PlayerCharacter::current=&player;
 process=BaseProcess();process.data=&animation;replacementProcess.data=&replacementAnimation;
 player.baseProcess=&process;player.animData1stPerson=&animation;
 s_bicycleWeaponHolsterIssued=false;callback={};callbacks=stale=0;invalidated=false;calls.clear();
 callbackAt=path+1;if(path==1){process.wants=false;callbackAt=3;}
 if(path==2){callbackAt=2;process.action=kAnimAction_Equip_Weapon;}
 if(path==3){callbackAt=4;process.wants=false;process.action=kAnimAction_Reload;}
}
void Run(){if(path<2)HolsterBicycleWeapon(&player,false);else HolsterCarDriverWeapon(&player);}
void Baseline(){if(path<2)BaselineHolsterBicycleWeapon(&player,false);else BaselineHolsterCarDriverWeapon(&player);}
int main(){
 for(path=0;path<4;++path)for(unsigned flags=0;flags<16;++flags){
  auto seed=[&]{Reset();process.wants=(flags&1)!=0;process.out=(flags&2)!=0;
   s_bicycleWeaponHolsterIssued=(flags&4)!=0;process.action=(flags&8)?kAnimAction_Reload:0;};
  seed();Baseline();auto order=calls;bool wants=process.wants,out=process.out,issued=s_bicycleWeaponHolsterIssued;
  seed();Run();Check(calls==order&&process.wants==wants&&process.out==out&&s_bicycleWeaponHolsterIssued==issued,"valid holster retains exact reads/native order and outputs");
 }
 for(path=0;path<4;++path)for(unsigned kind=0;kind<10;++kind){
  Reset();callback=[&]{
   invalidated=true;
   if(kind==0)++s_cycleAPGeneration;
   if(kind==1)s_cur=&otherBank;
   if(kind==2)s_vehRefID=88;
   if(kind==3)forms[77]=&replacementVehicle;
   if(kind==4)forms.erase(14);
   if(kind==5)forms[14]=&replacementPlayer;
   if(kind==6)player.baseProcess=&replacementProcess;
   if(kind==7)process.data=&replacementAnimation;
   if(kind==8)s_driving=false;
   if(kind==9)s_driveActive=false;
   s_bicycleWeaponHolsterIssued=false;
  };
  Run();Check(callbacks==1&&!stale&&!s_bicycleWeaponHolsterIssued,"holster callback aborts before stale process read or latch publication");
 }
 std::printf("RiderHolsterLifetime: %u checks, %u failures\n",checks,failures);
 return failures?1:0;
}
'''
cpp = WORK / 'holster.cpp'
cpp.write_text(fixture)
modes = [] if args.native else [('optimized', ['-O2']),
    ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for name, flags in modes:
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    assert result.returncode == (1 if args.baseline else 0)
if args.native:
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    for name, flags in [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])]:
        exe = WORK / (name + '.exe')
        bat = WORK / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
            '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
            + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=WORK, check=True)
        result = subprocess.run([str(exe)])
        assert result.returncode == (1 if args.baseline else 0)

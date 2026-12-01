"""Exercise the actual action-stage animation tail and driving dispatcher on reentry."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from SuspensionFixtureSchema import legacy_bank_schema
from seated_rider_names import modernise

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path)
parser.add_argument('--revision')
parser.add_argument('--native', action='store_true')
parser.add_argument('--expect-baseline-failure', action='store_true')
args = parser.parse_args()
source = (modernise(subprocess.check_output(['git', 'show', args.revision + ':Drivables.cpp'], cwd=ROOT, text=True))
          if args.revision else (args.source or ROOT / 'Drivables.cpp').read_text())
source = legacy_bank_schema(source)


def block(marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


fixed = 'static bool UpdateDrivingActions(' in source
stage = block('static bool UpdateDrivingActions(' if fixed else 'static void UpdateDrivingActions(')
stage = stage[:stage.index('\n\t\tHopperRuntime::Advance' if 'HopperRuntime::Advance(' in stage else '\n\t\tfloat hopperIntent')] + '\n' + stage[stage.index('\t\t//CreatureMoveHook'):]
coordinator = block('static void UpdateDriving(float dt)')
assert ('if (!UpdateDrivingActions(frame, controls)) return;' in coordinator) == fixed
fixture = r'''
#include <cstdio>
#include <cmath>
#include <cstring>
#include <functional>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
#endif
#include "drivables/Config.h"
struct AnimData {};
struct BaseProcess {AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;}};
struct NiVector3 {float x=0,y=0,z=0;};
struct hkpRigidBody;
struct TESObjectREFR {UInt32 refID=77;bool actor=true;NiVector3 position;bool IsActor(){return actor;}};
struct Actor:TESObjectREFR {BaseProcess* baseProcess=nullptr;};
struct PlayerCharacter:Actor {AnimData* animData1stPerson=nullptr;static PlayerCharacter* GetSingleton();};
PlayerCharacter player;PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
#include "drivables/RideContinuation.h"
namespace Drivables {
struct Bank {bool driving=true,driveActive=true;UInt32 vehRefID=77;Config cfg;} bank,other;
Bank* s_cur=&bank;
#define s_cfg (s_cur->cfg)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_vehRefID (s_cur->vehRefID)
unsigned s_cycleAPGeneration=0;
Actor vehicle,replacement;TESObjectREFR* resolved=&vehicle;Actor* actorLookup=&vehicle;
AnimData animation,otherAnimation;BaseProcess process,otherProcess;
TESObjectREFR* ResolveVehicleRef(UInt32=77){return resolved;}
Actor* LookupForm(UInt32){return actorLookup;}
float s_prevSpeedCmd=0,s_speed=20,s_wheelspin=0,s_simDbgTimer=0,s_fvWX=0,s_fvWY=0,s_heading=0;
float s_dbgZ[4]={},s_wheelTravel[4]={},s_appliedPitch=0,s_appliedRoll=0,s_bounceOff=0,s_vz=0;
UInt8 s_curAnimGroup=0,s_gear=0,s_surface=0;
bool s_handbrake=false,s_airborne=false,s_seatedRiderActive=true;
bool invalidated=false,nativeAccepted=true;unsigned stale=0,plays=0,after=0,finish=0;
std::function<void()> callback;
void touch(){if(invalidated)++stale;}
bool PlayVehicleAnim(Actor*,UInt32){++plays;if(callback)callback();return nativeAccepted;}
UInt8* GetVehicleAnimData(Actor*){touch();return nullptr;}
bool HkActive(){return true;}
void SyncVehicleNode(Actor*){touch();}
void SyncSeatedRiderNode(TESObjectREFR*){touch();}
void RefreshHeadlightRenderData(TESObjectREFR*){touch();}
void HkLogPose(const char*,TESObjectREFR*){touch();}
void Log(const char*,...){}
struct DrivingFrame {float dt;TESObjectREFR* vehicle=nullptr;Actor* actor=nullptr;PlayerCharacter* player=nullptr;};
struct VehicleStepControls {float throttle=0,steerInput=0;};
struct DrivingBailoutFrame {};
bool PrepareDrivingFrame(DrivingFrame& f){f.vehicle=resolved;f.actor=&vehicle;f.player=&player;return true;}
bool ProduceDrivingControls(DrivingFrame&,VehicleStepControls&){return true;}
bool AdvanceDrivingPhysics(DrivingFrame&,VehicleStepControls&,DrivingBailoutFrame&){return true;}
bool UpdateDrivingWeapons(DrivingFrame&){return true;}
float UpdateDrivingCamera(DrivingFrame&){return 0;}
bool PresentDrivingRider(DrivingFrame&,float){touch();++after;return true;}
void FinishDrivingFrame(DrivingFrame&,DrivingBailoutFrame&){touch();++finish;}
Bank& s_playerSession=bank;
bool s_aiDriving=false,s_hkImpulsedThisFrame=false,s_hkPrevCmdValid=true;
UInt8* s_hkBody=nullptr;float s_hkImpScale=1;unsigned boundaries=0;
namespace HordeBoundary {bool Apply(UInt32,hkpRigidBody*,const NiVector3&,float,float){touch();++boundaries;return false;}}
'''
fixture += block('RideContinuation::Token RideContinuation::Capture(') + '\n'
fixture += block('bool RideContinuation::Current(') + '\n' + stage + '\n' + coordinator + '\n}\n'
fixture += r'''
using namespace Drivables;
int main(){
 unsigned failures=0,cases=0;
 for(bool accepted:{false,true})for(unsigned scenario=0;scenario<13;++scenario){
  bank=Bank{};other=Bank{};s_cur=&bank;bank.cfg.creatureAnims=true;
  s_cycleAPGeneration=0;resolved=&vehicle;actorLookup=&vehicle;
  process.animation=&animation;otherProcess.animation=&otherAnimation;vehicle.baseProcess=&process;
  s_curAnimGroup=0;s_speed=20;s_prevSpeedCmd=0;stale=plays=after=finish=0;invalidated=false;nativeAccepted=accepted;
  callback=[&](){
   invalidated=scenario!=0&&scenario!=12;
   switch(scenario){
    case 1:++s_cycleAPGeneration;break;
    case 2:s_cur=&other;break;
    case 3:bank.driving=false;break;
    case 4:bank.driveActive=false;break;
    case 5:bank.vehRefID=88;break;
    case 6:resolved=nullptr;break;
    case 7:resolved=&replacement;break;
    case 8:actorLookup=nullptr;break;
    case 9:actorLookup=&replacement;break;
    case 10:vehicle.baseProcess=&otherProcess;break;
    case 11:process.animation=&otherAnimation;break;
    case 12:s_speed=30;break;
   }
  };
  UpdateDriving(.016f);++cases;
  bool wantAbort=scenario!=0&&scenario!=12;
  if(plays!=1||stale||after!=(wantAbort?0u:1u)||finish!=(wantAbort?0u:1u))++failures;
 }
 callback={};bank=Bank{};bank.cfg.creatureAnims=false;s_cur=&bank;resolved=&vehicle;
 actorLookup=&vehicle;vehicle.baseProcess=&process;invalidated=false;plays=stale=after=finish=0;
 UpdateDriving(.016f);++cases;if(plays||stale||after!=1||finish!=1)++failures;
 std::printf("DrivingActionLifetime: %u cases, %u failures\n",cases,failures);return failures?1:0;
}
'''
work = ROOT / 'build/core_to_5000/actions_lifetime'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='actions-', dir=work if args.native else None) as folder:
    folder = Path(folder)
    cpp = folder / 'actions.cpp'
    cpp.write_text(fixture)
    modes = ([('win32', ['/O2']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else
             [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        exe = folder / (mode + ('.exe' if args.native else ''))
        if args.native:
            def windows(path):
                return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
            bat = folder / (mode + '.bat')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags, '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=folder, check=True)
        else:
            subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        result = subprocess.run([str(exe)])
        assert result.returncode == (1 if args.expect_baseline_failure else 0)

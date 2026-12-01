"""Run the production rider stage across synchronous animation callbacks."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import argparse
import re
import subprocess
from seated_rider_names import modernise

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/core_to_5000/rider_lifetime/replay'
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path)
parser.add_argument('--revision')
parser.add_argument('--native', action='store_true')
parser.add_argument('--expect-baseline-failure', action='store_true')
args = parser.parse_args()
WORK = WORK / ('native' if args.native else 'host')
WORK.mkdir(parents=True, exist_ok=True)
source = (legacy_bank_schema(legacy_transition_schema(args.source.read_text())) if args.source else
          modernise(subprocess.check_output(['git', 'show', args.revision + ':Drivables.cpp'], cwd=ROOT, text=True))
          if args.revision else legacy_bank_schema(legacy_transition_schema((ROOT / 'Drivables.cpp').read_text())))
for field, fake in [('keyForward', 'kFakeKeyForward'), ('keyBack', 'kFakeKeyBack'), ('keyLeft', 'kFakeKeyLeft'), ('keyRight', 'kFakeKeyRight'),
                    ('keyCrouch', 'kFakeKeyCrouch'), ('keyAction', 'kFakeKeyJump'), ('keyBoost', 'kFakeKeyBoost')]:
    source = source.replace('s_cfg.' + field, fake)


def function(marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


fixed = 'static bool PresentDrivingRider(' in source
stage = function('static bool PresentDrivingRider(' if fixed else 'static void PresentDrivingRider(')
coordinator = function('static void UpdateDriving(float dt)')
assert ('if (!PresentDrivingRider(frame, relAccel)) return;' in coordinator) == fixed
assert 'CoreState.h' not in stage
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
using UInt8=unsigned char;using UInt32=unsigned long;
#define __thiscall
#endif
#include "drivables/Config.h"
#include "drivables/RideControlsPolicy.h"
#include "drivables/CycleAnim.h"
#include "drivables/DeckAnim.h"
#include "camera/CameraMotionPolicy.h"
using Drivables::Config;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct TESObjectREFR {UInt32 refID=77;NiVector3 position;bool actor=true;UInt8 reserved[3]={};bool IsActor(){return actor;}};
struct Actor:TESObjectREFR {};
struct PlayerCharacter:Actor {
 UInt8 padding[0x64C-sizeof(Actor)]={};UInt8 byte64C=1;
 UInt8 more[0x670-0x64D]={};float worldFOV=90;bool thirdPerson=true;
 static PlayerCharacter* current;
 static PlayerCharacter* GetSingleton(){return current;}
 bool IsThirdPerson(){return thirdPerson;}
};
static_assert(offsetof(PlayerCharacter,byte64C)==0x64C);
static_assert(offsetof(PlayerCharacter,worldFOV)==0x670);
PlayerCharacter player,otherPlayer;PlayerCharacter* PlayerCharacter::current=&player;
TESObjectREFR vehicle,replacement;TESObjectREFR* resolved=&vehicle;
struct Bank {
 Config cfg;
 bool driving=true,driveActive=true,aiDriving=false,mountCarAnimated=false;
 UInt32 vehRefID=77;
 NiVector3 riderCameraOffset;
 float wheelieTime=0;
 struct {float velocity=2,kickPhase=.3f;bool reversing=false;}deck;
 float deckFlipTime=0;
 bool deckWinding=false;
 struct {float bankGain=1;}audio;
} bank,otherBank;
Bank* s_cur=&bank;
#define s_cfg (s_cur->cfg)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_aiDriving (s_cur->aiDriving)
#define s_vehRefID (s_cur->vehRefID)
unsigned s_cycleAPGeneration=0;
float s_hkSeatLift=0,s_heading=0,s_jumpGrace=0,s_speed=20;
struct {float forward=5;}s_dynamics;
float s_rpm=60;
struct {float throttle=1;}s_actions;
struct {float overloadTime=0;}s_riderBalance;
struct {bool flight=false;}s_landingGate;
bool s_seatedRiderActive=false,s_dbDrawn=true,s_dbCrosshair=true,s_boostActive=false;
bool s_airborne=false,s_cycleJumpFired=false,s_gunStowed=false;
namespace DrivingWeapons {bool Stowed(){return s_gunStowed;}}
UInt32 s_hkProxyID=0,s_mountPhase=0,s_seatedRiderBaseLow=0;
float s_fGndZ[4]={},s_fovApplied=0,s_fovPunch=0,s_zoomSavedFov=90,s_zoomCurFov=90;
bool s_gunZoomOn=false,s_lastCameraValid=false;
NiVector3 s_lastCameraWorld;NiMatrix33 s_lastCameraRotation;
namespace DrivingCameraMotion {struct State{bool lookBack=false;float swingScale=1;}state;const State& Read(){return state;}
 float placed=-1;void SeatPlaced(float lift){placed=lift;}}
bool cycleActive=true,deckActive=true,keys[256]={};
std::vector<unsigned> calls;std::function<void()> callback;
unsigned callbackAt=0,callbacks=0;bool invalidated=false;unsigned stale=0;
PlayerCharacter* lastPlayer=nullptr;TESObjectREFR* lastVehicle=nullptr;
void event(unsigned id,PlayerCharacter* pc=nullptr,TESObjectREFR* veh=nullptr){
 if(invalidated)++stale;
 calls.push_back(id);if(pc)lastPlayer=pc;if(veh)lastVehicle=veh;
 if(callback && id==callbackAt){++callbacks;callback();}
}
constexpr UInt32 kFakeKeyJump=1,kFakeKeyBoost=2,kFakeKeyRight=3,kFakeKeyLeft=4,kFakeKeyBack=5,kFakeKeyForward=17,kFakeKeyCrouch=29;
bool KeyHeld(UInt32 key){assert(key<256);return keys[key];}
namespace RideControls=Drivables::RideControls;
namespace Drivables::RideControls {bool Held(Action action){switch(action){
 case Action::MoveForward:return KeyHeld(kFakeKeyForward);case Action::MoveBack:return KeyHeld(kFakeKeyBack);
 case Action::MoveLeft:return KeyHeld(kFakeKeyLeft);case Action::MoveRight:return KeyHeld(kFakeKeyRight);
 case Action::Crouch:return KeyHeld(kFakeKeyCrouch);case Action::Jump:return KeyHeld(kFakeKeyJump);
 case Action::Boost:return KeyHeld(kFakeKeyBoost);default:assert(false);return false;}}}
bool HkActive(){return false;}
TESObjectREFR* ResolveVehicleRef(UInt32 id){return resolved&&resolved->refID==id?resolved:nullptr;}
TESObjectREFR* ResolveVehicleRef(){return ResolveVehicleRef(s_vehRefID);}
Bank& s_playerSession=bank;UInt8* s_hkBody=nullptr;float s_hkImpScale=1;bool s_hkImpulsedThisFrame=false,s_hkPrevCmdValid=false;
struct hkpRigidBody;namespace HordeBoundary {bool Apply(unsigned,hkpRigidBody*,const NiVector3&,float,float){return false;}}
namespace DrivingPause {void FollowRider(PlayerCharacter*,const NiVector3&){}}
bool ExposedRiderPosition(PlayerCharacter*,TESObjectREFR*,NiVector3&){return false;}
bool SealedRiderPosition(TESObjectREFR*,NiVector3&){return false;}
bool s_playerCabSeat=false;
namespace SealedCab {bool SealTarget(PlayerCharacter*,TESObjectREFR*){return false;}void UnsealTarget(UInt32,const char*){}}
namespace MountProxyPair {bool BindVehicle(PlayerCharacter*,TESObjectREFR*,UInt32){return false;}}
bool SeatedRiderPoseReady(){return true;}bool SeatedRiderVisualReady(){return true;}
void TeleportActor(PlayerCharacter* pc,const NiVector3&){event(15,pc);}
namespace MountedPlayerController {void Hold(PlayerCharacter* pc){event(16,pc);}}
void HoldMountedPlayerController(PlayerCharacter* pc){MountedPlayerController::Hold(pc);}
void HolsterBicycleWeapon(PlayerCharacter* pc,bool){event(1,pc);}
void SyncBicycleRiderNode(PlayerCharacter* pc,TESObjectREFR* veh){event(14,pc,veh);}
namespace CycleAnim {bool Active(){return cycleActive;}void Update(PlayerCharacter* pc,const Signals&,float){event(3,pc);}}
namespace DeckAnim {bool Active(){return deckActive;}void Update(PlayerCharacter* pc,const Signals&,float){event(2,pc);}}
namespace DeckGrindRuntime {bool Active(){return false;}int Across(){return 0;}}
namespace DeckSpinRuntime {bool Switch(){return false;}}
void MaintainBicycleBodyIdle(PlayerCharacter* pc,float){event(4,pc);}
void ResumeBicycleRiderIdle(){event(18);}
void MaintainBicycleRider(PlayerCharacter* pc,float){event(5,pc);}
void SuspendBicycleRiderIdle(PlayerCharacter* pc){event(6,pc);}
void MaintainSeatedRider(PlayerCharacter* pc,float){event(7,pc);}
void UpdateCompanionRide(float){event(8);}
namespace CarTransitionProfile {bool Supported(UInt32){return false;}}
void SetPlayerCulled(PlayerCharacter* pc,bool){event(11,pc);}
void CullBicycleViewModel(PlayerCharacter* pc){event(19,pc);}
void SetCrosshairVisible(bool){event(17);}
void AiNpcSeatFrame(TESObjectREFR* veh,float){event(9,nullptr,veh);}
void AiBrainFrame(TESObjectREFR* veh,float){event(10,nullptr,veh);}
namespace SeatOccupancy {bool UpdateVehicle(UInt32,float){return true;}}
namespace SoundPlayback {float ListenerGainTo(const NiVector3&){event(20);return 1;}}
float s_aiAudioGain=1;
void PlaceBankLoops(const NiVector3&){event(21);}
struct Interface {UInt8 data[256]={};};Interface* ui=nullptr;
const std::uintptr_t kAddr_InterfaceManager=(std::uintptr_t)&ui;
#ifdef _MSC_VER
UInt32* __fastcall Filter(Actor*,void*,UInt32* value){*value=0;return value;}
#else
UInt32* Filter(Actor*,UInt32* value){*value=0;return value;}
#endif
const std::uintptr_t kAddr_GetActorFilterInfo=(std::uintptr_t)&Filter;
bool ProbeGround(float,float,float,UInt32,float*,void*,void*,TESObjectREFR*,void*){return false;}
void Log(const char*,...){}
namespace MissileCamera {bool Active(){return true;}}
using DrivingDynamics::Approach;
struct OSInputGlobals {static OSInputGlobals* GetSingleton(){return nullptr;}};
namespace MountInput {bool MouseHeld(unsigned){return false;}}
void SetWorldFOV(float){}
namespace DrivingFov {struct Motion{float dt,speed,acceleration,swingScale;bool aiDriving,weaponStowed,boosting;};void Update(PlayerCharacter* pc,const Config&,const Motion&){event(12,pc);}}
struct DrivingFrame {float dt;PlayerCharacter* player=nullptr;TESObjectREFR* vehicle=nullptr;Actor* actor=nullptr;};
struct DrivingBailoutFrame {};struct VehicleStepControls {};
bool PrepareDrivingFrame(DrivingFrame& f){f.player=PlayerCharacter::GetSingleton();f.vehicle=resolved;f.actor=resolved&&resolved->IsActor()?(Actor*)resolved:nullptr;return true;}
bool AdvanceDrivingTransitions(DrivingFrame&){return true;}
bool ProduceDrivingControls(DrivingFrame&,VehicleStepControls&){return true;}
bool AdvanceDrivingPhysics(DrivingFrame&,const VehicleStepControls&,DrivingBailoutFrame&){return true;}
bool UpdateDrivingWeapons(DrivingFrame&){return true;}
float UpdateDrivingCamera(const DrivingFrame&){return 0;}
void UpdateDrivingActions(const DrivingFrame&,const VehicleStepControls&){}
PlayerCharacter* finishedPlayer=nullptr;TESObjectREFR* finishedVehicle=nullptr;Actor* finishedActor=nullptr;
void FinishDrivingFrame(const DrivingFrame& f,DrivingBailoutFrame&){event(13);finishedPlayer=f.player;finishedVehicle=f.vehicle;finishedActor=f.actor;}
'''
if 'if (!UpdateDrivingActions(frame, controls)) return;' in coordinator:
    fixture = fixture.replace('void UpdateDrivingActions(const DrivingFrame&,const VehicleStepControls&){}',
        'bool UpdateDrivingActions(DrivingFrame&,const VehicleStepControls&){return true;}')
if 'DrivingSeat::Place(' in stage:
    from RiderPresentationFixture import adapt
    fixture = adapt(fixture)
fixture += stage + '\n' + coordinator + '\n'
fixture += r'''
unsigned failures=0,checks=0;
void Check(bool okay,const char* name){++checks;if(!okay){++failures;std::printf("FAIL %s callback %u\n",name,callbackAt);}}
void reset(unsigned fence){
 s_cur=&bank;bank=Bank();otherBank=Bank();++s_cycleAPGeneration;
 s_cfg.bicycle=true;s_cfg.riderViewModel=true;s_cfg.deckPropulsion=fence==2;
 s_cfg.motorcycle=false;s_cfg.actionWheelie=true;
 keys[1]=true;keys[2]=false;s_airborne=false;s_dbDrawn=fence!=1;
 s_aiDriving=fence==9;player.thirdPerson=fence!=5;PlayerCharacter::current=&player;
 resolved=&vehicle;vehicle.refID=replacement.refID=77;vehicle.actor=true;
 callback={};callbackAt=fence;callbacks=stale=0;invalidated=false;calls.clear();
 finishedPlayer=nullptr;finishedVehicle=nullptr;finishedActor=nullptr;
 lastPlayer=nullptr;lastVehicle=nullptr;bank.wheelieTime=0;
}
int main(){
 const unsigned fences[]={1,2,3,4,5,6,7,8,9};
 for(unsigned fence:fences){
  reset(fence);UpdateDriving(.05f);
  Check(finishedPlayer==&player&&finishedVehicle==&vehicle&&finishedActor==(Actor*)&vehicle,"normal stage reaches finish with original borrows");
  auto normal=calls;
  reset(fence);callback=[]{};UpdateDriving(.05f);
  Check(callbacks==1&&calls==normal,"non-invalidating callback preserves exact stage call order");
  reset(fence);callback=[&]{PlayerCharacter::current=&otherPlayer;};UpdateDriving(.05f);
  Check(callbacks==1&&finishedPlayer==&otherPlayer&&finishedVehicle==&vehicle,"valid continuation refreshes the frame player");
  for(unsigned kind=0;kind<8;++kind){
   reset(fence);
   callback=[&]{
    invalidated=true;
    if(kind==0)s_driving=false;
    if(kind==1)s_driveActive=false;
    if(kind==2){++s_cycleAPGeneration;bank=Bank();bank.wheelieTime=2;}
    if(kind==3)s_cur=&otherBank;
    if(kind==4)s_vehRefID=88;
    if(kind==5)resolved=nullptr;
    if(kind==6)resolved=&replacement;
    if(kind==7)PlayerCharacter::current=nullptr;
   };
   UpdateDriving(.05f);
   Check(callbacks==1&&!stale&&!finishedPlayer,"callback invalidation aborts before subsequent presentation and finish");
   if(kind==2&&fence==3)Check(bank.wheelieTime==2,"old cycle callback cannot advance the new ride wheelie");
  }
 }
 reset(3);s_cur->driveActive=false;UpdateDriving(.05f);
 Check(calls.empty(),"inactive ride aborts before initial presentation");
 std::printf("RiderLifetime: %u checks, %u failures\n",checks,failures);
 return failures?1:0;
}
'''
if 'DrivingSeat::Place(' in stage:
    from RiderPresentationFixture import migrate
    fixture = migrate(fixture)
cpp = WORK / 'rider.cpp'
cpp.write_text(fixture)
modes = [] if args.native else [('optimized', ['-O2']),
    ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for name, flags in modes:
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    assert result.returncode == (1 if args.expect_baseline_failure else 0)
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
        assert result.returncode == (1 if args.expect_baseline_failure else 0)

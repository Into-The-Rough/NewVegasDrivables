#!/usr/bin/env python3
"""exercise production draw input against click, holster and vehicle-gun ownership."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path, default=ROOT/'drivables/VehicleCombat.cpp')
args = parser.parse_args()
source = args.source.read_text()
start = source.index('\tvoid UpdateDriveByFire(PlayerCharacter* pc, float dt, bool suppressAim)')
end = source.index('\n\t\tbool armed = !s_mountPhase && DriveByArmed(pc);', start) + 1
body = source[start:end] + '\t\tframeReached = true; frameFire = fire; framePressed = pressed;\n\t}\n'

# Replay the armed frame from the queue check through the decision to redraw.
armed_start = end
aim_start = source.index('\t\tContChangesEntry* aimEntry', armed_start)
yield_start = source.index('\t\tif (!armed)', aim_start)
yield_end = source.index('\t\tContChangesEntry* weapInfo', yield_start)
armed_frame = ('void UpdateArmedFrame(PlayerCharacter* pc){\nBaseProcess* process=pc->baseProcess;\n'
               + source[armed_start:aim_start] + source[yield_start:yield_end] + '}\n')

pose_source = (args.source.parent/'HorseGunPose.cpp').read_text()
queue_start = pose_source.index('\tbool WeaponChangeQueued(')
queue_end = pose_source.index('\n\t}', queue_start) + 3
queue_check = '\nnamespace HorseGunPose {\n' + pose_source[queue_start:queue_end] + '\n}\n'

fixture = r'''
#include "drivables/RideControlsPolicy.h"
#include <cstdio>
#include <cstdlib>
using UInt32 = unsigned int;
namespace HungParts { bool armed=false; bool Armed(UInt32) { return armed; } bool Toggle(UInt32, bool pressed) { return pressed; } }
struct Config { bool driveByWeapons=true,livingMount=false,bicycle=false; UInt32 weaponLow=0,keyWeaponToggle=34; } s_cfg;
enum { kFormType_TESObjectARMO = 0x18, kFormType_TESObjectWEAP = 0x28 };
struct TESForm { bool allowed=true; unsigned typeID=kFormType_TESObjectWEAP; } weapon;
struct QueuedItem { TESForm* itemForm; bool doEquip; };
struct EquipmentQueue {
 struct Node { QueuedItem* data; Node* next; };
 Node head;
 const Node* Head() const { return &head; }
};
struct ContChangesEntry { TESForm* type=&weapon; } entry;
struct BaseProcess {
 bool wants=false; EquipmentQueue* queuedEquipList=nullptr; ContChangesEntry* equipped=&entry;
 unsigned processLevel=0;
 bool GetWantsWeaponOut(){return wants;}
 ContChangesEntry* GetWeaponInfo(){return equipped;}
};
using MiddleHighProcess=BaseProcess;
struct PlayerCharacter {
 BaseProcess* baseProcess=nullptr; unsigned writes=0;
 void SetWantsWeaponOut(bool value){baseProcess->wants=value;++writes;}
} player;
namespace RaceWeapons { bool blocked=false;bool Blocked(PlayerCharacter*){return blocked;} }
struct OSInputGlobals {
 unsigned char currButtonStates[8]={};
 int currMouseWheelScroll=0;
 static OSInputGlobals* GetSingleton();
} input;
namespace CamTrim { bool hookLive=true; bool InputHookLive(){return hookLive;} }
UInt32 cameraOwner=42;
UInt32 RideCameraInputOwner(){return cameraOwner;}
namespace MountInput { bool MouseHeld(unsigned button){return input.currButtonStates[button]!=0;} }
bool KeyHeld(UInt32);
namespace RideControls {
 using namespace Drivables::RideControls;
 int weaponWheelSteps=0;
 int TakeWeaponWheelSteps(){int steps=weaponWheelSteps;weaponWheelSteps=0;return steps;}
 bool Held(Action action){
  switch(action){
  case Action::Fire:return MountInput::MouseHeld(0);
  case Action::WeaponToggle:return KeyHeld(s_cfg.keyWeaponToggle);
  default:std::printf("unmapped action %u\n",unsigned(action));std::abort();
  }
 }
}
BaseProcess process;
bool inputAvailable=true,console=false,toggle=false,readyHandled=false;
bool frameReached=false,frameFire=false,framePressed=false;
bool s_dbAimActive=false,s_dbDrawn=false,s_dbCrosshair=false,s_dbPrevFire=false;
bool s_dbLookFireBlocked=false,s_dbPrevToggleKey=false,s_dbSwapPending=false;
float s_dbFireTimer=0;
UInt32 s_mountPhase=0,s_vehRefID=42;
OSInputGlobals* OSInputGlobals::GetSingleton(){return inputAvailable?&input:nullptr;}
bool ConsoleIsOpen(){return console;}
bool KeyHeld(UInt32){return toggle&&!console;}
namespace HorseGunPose { enum {kRiderNone=0}; void Reset(){} }
namespace HorseMount { int SwingAdapter(){return 0;} }
namespace MountedMelee { bool Active(){return false;} void Reset(int){} }
bool swapAvailable=false;unsigned swaps=0,refusals=0,wheelCycles=0;int cycledDir=0;
bool EquipBestDriveByWeapon(PlayerCharacter*){++swaps;return swapAvailable;}
void RefuseDriveByWeapon(const char*){++refusals;}
void CycleDriveByWeapon(PlayerCharacter*,int dir){cycledDir=dir;++wheelCycles;}
int RiderGunMode(){return s_cfg.livingMount||s_cfg.bicycle?1:0;}
bool DriveByWeaponAllowed(TESForm* item){return item&&item->allowed;}
bool DriveByArmed(PlayerCharacter*){return s_dbDrawn;}
void UpdateMountedAim(PlayerCharacter*,bool){}
bool poseSwitchPending=false;
void UpdateRiderGunPose(PlayerCharacter*,bool,bool switching,float,bool){poseSwitchPending=switching;}
void ClearMountedReadyItem(){}
void ClearDriveByReload(){}
void SetCrosshairVisible(bool){}
int HudRootTile(){return 0;}
int HudTileChild(int,const char*){return 0;}
void TileFloat(int,const char*,float){}
void Log(const char*,...){}
bool UpdateMountedReadyItem(PlayerCharacter* pc,OSInputGlobals*,float){
 if(readyHandled){s_dbDrawn=false;pc->SetWantsWeaponOut(false);}
 return readyHandled;
}
'''
tests = r'''
unsigned checks=0;
void Check(bool value,const char* name){
 if(!value){std::printf("FAIL %s\n",name);std::exit(1);}
 ++checks;std::printf("PASS %s\n",name);
}
void Reset(){
 RaceWeapons::blocked=false;
 CamTrim::hookLive=true;cameraOwner=42;RideControls::weaponWheelSteps=0;
 s_cfg={};weapon={};entry={};process={};player={&process};input={};
 inputAvailable=true;console=toggle=readyHandled=false;
 s_dbAimActive=s_dbDrawn=s_dbCrosshair=s_dbPrevFire=false;
 s_dbLookFireBlocked=s_dbPrevToggleKey=s_dbSwapPending=false;
 s_dbFireTimer=0;s_mountPhase=0;swapAvailable=false;swaps=refusals=wheelCycles=0;cycledDir=0;
}
void Step(bool fire,bool look=false){
 input.currButtonStates[0]=fire?0x80:0;
 frameReached=frameFire=framePressed=false;
 UpdateDriveByFire(&player,1.f/60,look);
}
int main(){
 Reset();Step(true);
 Check(s_dbDrawn&&process.wants&&player.writes==1,"car draws on its first left click");
 Check(frameReached&&frameFire&&framePressed,"draw click keeps its edge for the existing firing path");
 Step(true);Check(s_dbDrawn&&player.writes==1&&!framePressed,"holding fire does not repeat the draw request or semi-auto edge");
 Step(false);Step(true);Check(framePressed&&player.writes==1,"next click supplies a new fire edge without toggling the weapon");
 toggle=true;Step(true);Check(!s_dbDrawn&&!process.wants,"G holsters while left click is held");
 toggle=false;Step(true);Check(!s_dbDrawn,"held click cannot undo a deliberate holster");
 Step(false);Step(true);Check(s_dbDrawn,"a fresh click draws after holstering");
 Reset();s_cfg.bicycle=true;Step(true);Check(s_dbDrawn&&framePressed,"bicycle retains first-click draw and fire input");
 Reset();s_cfg.livingMount=true;Step(true);Check(s_dbDrawn&&framePressed,"horse retains first-click draw and fire input");
 Reset();s_cfg.driveByWeapons=false;Step(true);Check(!s_dbDrawn&&player.writes==0,"disabled mounted weapons reject click-to-draw");
 Reset();RaceWeapons::blocked=true;toggle=true;Step(true);
 Check(!s_dbDrawn&&!frameReached,"race rejects shooting and draw toggle");
 s_dbDrawn=true;process.wants=true;Step(true);
 Check(!s_dbDrawn&&!process.wants,"race holsters an already drawn weapon");
 RaceWeapons::blocked=false;toggle=false;Step(false);Step(true);
 Check(s_dbDrawn&&frameReached,"mounted weapons work again after race restrictions clear");
 Reset();weapon.allowed=false;Step(true);Check(!s_dbDrawn&&player.writes==0&&refusals==1&&!swaps,"unsupported equipped weapon stays holstered and says why");
 weapon.allowed=true;Step(true);Check(!s_dbDrawn,"a held click does not become a delayed draw after eligibility changes");
 Step(false);Step(true);Check(s_dbDrawn,"eligible replacement draws on a fresh click");
 Reset();weapon.allowed=false;toggle=true;Step(false);Check(!s_dbDrawn&&swaps==1&&refusals==1,"G with no allowed weapon refuses after the swap search");
 Reset();weapon.allowed=false;swapAvailable=true;toggle=true;Step(false);Check(s_dbDrawn&&swaps==1&&!refusals&&player.writes==0,"G swaps to an allowed weapon and draws once it lands");
 Reset();process.equipped=nullptr;Step(true);Check(!s_dbDrawn,"missing equipped weapon stays holstered");
 Reset();entry.type=nullptr;Step(true);Check(!s_dbDrawn,"empty equipment entry stays holstered");
 Reset();s_cfg.weaponLow=1;Step(true);Check(!s_dbDrawn&&player.writes==0,"configured vehicle gun retains left-click ownership");
 s_cfg.livingMount=true;Step(false);Step(true);Check(!s_dbDrawn,"exposed rider does not override a configured vehicle gun");
 toggle=true;Step(false);Check(s_dbDrawn,"explicit G toggle remains available on an armed vehicle");
 Reset();HungParts::armed=true;Step(true);Check(!s_dbDrawn&&player.writes==0&&!refusals,"fitted gun part retains left-click ownership");HungParts::armed=false;
 Reset();s_mountPhase=1;Step(true);s_mountPhase=0;Step(true);
 Check(!s_dbDrawn,"mounting click is consumed through the transition");
 Step(false);Step(true);Check(s_dbDrawn,"fresh click after mounting draws");
 Reset();Step(true,true);Step(true);Check(!s_dbDrawn&&s_dbLookFireBlocked,"free-look click remains blocked until release");
 Step(false);Step(true);Check(s_dbDrawn&&!s_dbLookFireBlocked,"fresh click after free-look draws");
 Reset();console=true;Step(true);console=false;Step(true);
 Check(!s_dbDrawn,"console click is not replayed when the console closes");
 Step(false);Step(true);Check(s_dbDrawn,"fresh gameplay click after console draws");
 Reset();Step(true);readyHandled=true;Step(false);Step(true);
 Check(!s_dbDrawn,"ready-item holster takes priority over simultaneous fire");
 readyHandled=false;Step(true);Check(!s_dbDrawn,"holding fire after ready-item holster cannot redraw");
 TESForm hat{false,kFormType_TESObjectARMO};
 QueuedItem hatChange{&hat,true},gunChange{&weapon,true};
 EquipmentQueue queue{{&hatChange,nullptr}};
 Reset();s_cfg.livingMount=true;process.queuedEquipList=&queue;Step(true);
 Check(s_dbDrawn&&process.wants,"queued clothing equip allows a mounted draw");
 Reset();s_cfg.livingMount=true;hatChange.doEquip=false;process.queuedEquipList=&queue;Step(true);
 Check(s_dbDrawn&&process.wants,"queued clothing unequip allows a mounted draw");
 process.wants=false;UpdateArmedFrame(&player);
 Check(process.wants&&!s_dbSwapPending,"a drawn rider keeps the pistol out during a clothing change");
 console=true;poseSwitchPending=true;Step(false);
 Check(!poseSwitchPending,"console update keeps the rider pose during a clothing change");
 EquipmentQueue::Node gunNode{&gunChange,nullptr};
 queue.head.next=&gunNode;
 Reset();s_cfg.livingMount=true;process.queuedEquipList=&queue;Step(true);
 Check(!s_dbDrawn&&!process.wants,"weapon behind clothing still has priority");
 s_dbDrawn=true;UpdateArmedFrame(&player);
 Check(!process.wants&&s_dbSwapPending,"a drawn rider allows a real weapon switch to holster");
 process.queuedEquipList=nullptr;UpdateArmedFrame(&player);
 Check(process.wants&&!s_dbSwapPending,"a drawn rider resumes after the weapon queue clears");
 process.queuedEquipList=&queue;console=true;Step(false);
 Check(poseSwitchPending,"a drawn rider yields the pose to a queued weapon change");
 queue.head={&gunChange,nullptr};gunChange.doEquip=false;
 process.processLevel=2;Check(!HorseGunPose::WeaponChangeQueued(&process),"lower process levels do not read the equipment queue");
 process.processLevel=1;Check(HorseGunPose::WeaponChangeQueued(&process),"middle-high process can queue a weapon");
 Check(!HorseGunPose::WeaponChangeQueued(nullptr),"missing process has no queued weapon");
 Reset();process.queuedEquipList=&queue;Step(true);
 Check(!s_dbDrawn&&player.writes==0,"queued weapon switch keeps control of holstering");
 process.queuedEquipList=nullptr;Step(true);Check(!s_dbDrawn,"switch completion does not replay an earlier click");
 Step(false);Step(true);Check(s_dbDrawn,"fresh click after weapon switch draws");
 Reset();s_cfg.livingMount=true;Step(true);Check(s_dbDrawn,"horse draw setup for wheel checks");
 for(int f=0;f<60;++f){input.currMouseWheelScroll=(f&1)?1:-1;Step(false);}
 Check(wheelCycles==0,"synthetic main-loop ScrollMouseWheel writes never cycle mounted weapons when poll hook is live");
 RideControls::weaponWheelSteps=1;Step(false);
 Check(wheelCycles==1&&cycledDir==1&&RideControls::weaponWheelSteps==0,"polled wheel up cycles drive-by weapon forward once");
 RideControls::weaponWheelSteps=-1;Step(false);
 Check(wheelCycles==2&&cycledDir==-1&&RideControls::weaponWheelSteps==0,"polled wheel down cycles drive-by weapon backward once");
 RideControls::weaponWheelSteps=1;Step(false,true);
 Check(wheelCycles==2&&RideControls::weaponWheelSteps==0,"suppressed aim drains polled weapon wheel without cycling");
 RideControls::weaponWheelSteps=1;toggle=true;Step(false);toggle=false;
 Check(!s_dbDrawn&&wheelCycles==2&&RideControls::weaponWheelSteps==0,"holster frame drains polled weapon wheel without cycling");
 Step(true);cameraOwner=0;RideControls::weaponWheelSteps=1;Step(false);
 Check(wheelCycles==2,"unowned ride camera ignores weapon wheel steps");
 CamTrim::hookLive=false;input.currMouseWheelScroll=-120;Step(false);
 Check(wheelCycles==3&&cycledDir==-1&&input.currMouseWheelScroll==0,"fallback without poll hook still cycles and zeroes wheel");
 Reset();inputAvailable=false;Step(true);Check(!s_dbDrawn&&!frameReached,"missing input is ignored");
 Reset();player.baseProcess=nullptr;Step(true);Check(!s_dbDrawn,"missing process is ignored");
 UpdateDriveByFire(nullptr,1.f/60,false);Check(!s_dbDrawn,"missing player is ignored");
 std::printf("%u checks passed\n",checks);
}
'''
with tempfile.TemporaryDirectory(prefix='driveby-draw-') as temp:
    cpp = Path(temp)/'draw.cpp'
    exe = Path(temp)/'draw'
    cpp.write_text(fixture+queue_check+body+armed_frame+tests)
    subprocess.run(['g++','-std=c++17','-O2','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

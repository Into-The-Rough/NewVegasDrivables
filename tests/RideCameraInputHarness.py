"""Exercise production camera gates and the deferred recovery handoff with engine stubs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
def block(file,signature):
    text=(root/file).read_text();start=text.index(signature);end=text.index('{',start)+1;depth=1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
prefix=r'''
#include <cassert>
#include <cstring>
#include <cstdio>
#include "drivables/RideControlsPolicy.h"
using UInt32=unsigned;
namespace Drivables {
struct Config {bool car=true,livingMount=false;};
struct {bool rememberVehiclePOV=false;} s_cfgGlobal;
struct Session {bool driving=true;unsigned vehRefID=42;struct {unsigned phase=0;} transition;Config cfg;} s_playerSession, other;
Session* s_cur=&other;
struct BankScope{Session* before;BankScope(Session* s):before(s_cur){s_cur=s;}~BankScope(){s_cur=before;}};
bool missingPlayer=false,missingUI=false,console=false,menu=false,chute=false,missile=false,beam=false;
struct PlayerCharacter {bool dead=false,byte64C=true;unsigned refID=20,calls=0;
 bool GetDead(){return dead;}void ToggleFirstPerson(bool first){++calls;byte64C=!first;}
 static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return missingPlayer?nullptr:&player;}
void RequestThirdPerson(PlayerCharacter* pc){pc->ToggleFirstPerson(false);}
struct InterfaceManager {unsigned currentMode=1,pipBoyMode=0;static InterfaceManager* GetSingleton();} ui;
InterfaceManager* InterfaceManager::GetSingleton(){return missingUI?nullptr:&ui;}
struct TimeGlobal {float secondsPassed=0.016f;static TimeGlobal* Get(){static TimeGlobal time;return &time;}};
struct VATSCameraData {unsigned mode=0;static VATSCameraData* Get();} vats;
VATSCameraData* VATSCameraData::Get(){return &vats;}
struct {bool active=false;} s_cameraTransition;
UInt32 s_povRestoreFrames=0;
bool ChuteFallActive(){return chute;}bool ConsoleIsOpen(){return console;}
namespace ConfigMenu {bool IsOpen(){return menu;}}
namespace MissileCamera {bool Active(){return missile;}}
namespace BeamStation {bool CameraActive(){return beam;}}
namespace RideControls {
 bool tap=false;int wheel=0;unsigned cancelled=0;Ride ride=Ride::Car;
 void CancelCameraInput(){tap=false;++cancelled;}
 bool TakeCameraTap(){bool result=tap;tap=false;return result;}
 int TakeWheelSteps(){int result=wheel;wheel=0;return result;}
 Ride CurrentRide(){return ride;}Ride RideFor(const Config& c){return c.car?Ride::Car:Ride::Horse;}
}
namespace Hints {const char* learned="";void Used(const char* id){learned=id;}}
void Log(const char*,...){}
namespace CameraLookDiagnostics {unsigned ticks=0;void Tick(UInt32,bool){++ticks;}}
namespace DrivingFov {void HandBack(PlayerCharacter*,float,bool){}}
namespace FovProbe {void Tick(PlayerCharacter*,float){}}
unsigned GetTickCount(){return 4321;}
namespace RideViews {int saved=-1;void RememberPov(bool third){saved=third;}
 unsigned rested=0,restedAt=0;void Tick(unsigned now){++rested;restedAt=now;}
 bool Cycles(const Config&){return false;}bool FramesHull(const Config& c){return !c.livingMount;}bool Step(const Config&,int){return false;}void EnterFromFirst(const Config&){}bool Advance(const Config&){return false;}const char* Name(const Config&){return "";}}
namespace ChaseOrbit {bool HasBounds(UInt32){return true;}}
void StepRideView(PlayerCharacter* pc,bool tap,int wheel);
unsigned recoveries=0;
bool RequestManualRecovery(){assert(s_cur==&s_playerSession);++recoveries;return true;}
'''
body='\n'.join(block(f,s) for f,s in [
 ('drivables/DriveCamera.cpp','\tUInt32 RideCameraInputOwner()'),
 ('drivables/DriveCamera.cpp','\tvoid UpdateRideCameraInput()'),
 ('drivables/DriveCamera.cpp','\tvoid StepRideView('),
 ('drivables/VehicleRecovery.cpp','\tUInt32 PlayerRecoveryVehicle()'),
 ('drivables/VehicleRecovery.cpp','\tbool RequestPlayerRecovery(')])
tests=r'''
void Run(){
 assert(RideCameraInputOwner()==42);
 //the views file is written from the camera input tick, whether or not a ride owns the input
 missingPlayer=true;unsigned before=RideViews::rested;UpdateRideCameraInput();
 assert(RideViews::rested==before+1&&RideViews::restedAt==4321);missingPlayer=false;
 for(bool* gate:{&missingPlayer,&missingUI,&console,&menu,&missile,&beam,&player.dead,&s_cameraTransition.active}){
  *gate=true;RideControls::tap=true;unsigned calls=player.calls;UpdateRideCameraInput();
  assert(player.calls==calls&&!RideControls::tap);*gate=false;
 }
 for(unsigned* gate:{&ui.pipBoyMode,&vats.mode,&s_playerSession.transition.phase}){
  *gate=1;assert(!RideCameraInputOwner());*gate=0;
 }
 ui.currentMode=2;assert(!RideCameraInputOwner());ui.currentMode=1;
 RideControls::tap=true;UpdateRideCameraInput();assert(!player.byte64C&&player.calls==1);
 assert(RideViews::saved==-1);
 s_cfgGlobal.rememberVehiclePOV=true;
 UpdateRideCameraInput();assert(player.calls==1);
 RideControls::tap=true;UpdateRideCameraInput();assert(player.byte64C&&player.calls==2);
 assert(RideViews::saved==1);
 assert(!strcmp(Hints::learned,"any.camera"));
 assert(RequestPlayerRecovery(42)&&recoveries==1&&s_cur==&other);
 assert(!RequestPlayerRecovery(43)&&recoveries==1);
 s_playerSession.transition.phase=1;assert(!RequestPlayerRecovery(42));
 s_playerSession.cfg.livingMount=true;assert(RideCameraInputOwner()==42);
 //POV toggle works during a third-person horse climb even while the climb camera transition is active
 s_cameraTransition.active=true;assert(RideCameraInputOwner()==42);
 bool beforePov=player.byte64C;unsigned beforeCalls=player.calls;
 RideControls::tap=true;UpdateRideCameraInput();
 assert(player.byte64C!=beforePov&&player.calls==beforeCalls+1&&!s_cameraTransition.active);
 assert(RideViews::saved==0);
 s_playerSession.transition.phase=6;s_cameraTransition.active=true;assert(RideCameraInputOwner()==42);
 s_cameraTransition.active=false;
 s_playerSession.transition.phase=2;assert(!RideCameraInputOwner());
 s_playerSession.cfg.livingMount=false;s_playerSession.transition.phase=0;
 s_playerSession.cfg.car=false;assert(!PlayerRecoveryVehicle());s_playerSession.cfg.car=true;
 s_playerSession.driving=false;assert(!RideCameraInputOwner()&&!RequestPlayerRecovery(42));
 chute=true;RideControls::ride=RideControls::Ride::Parachute;
 assert(RideCameraInputOwner()==20);RideControls::tap=true;UpdateRideCameraInput();
 assert(!strcmp(Hints::learned,"chute.camera")&&RideViews::saved==0);
 puts("production camera: gates, requested POV, one-shot tap, chute and recovery owner/bank validation PASS");
}
}
int main(){Drivables::Run();}
'''
with TemporaryDirectory() as folder:
    ride_transition = (root / 'drivables/RideTransition.cpp').read_text()
    assert 'glides off the horse' not in ride_transition
    core_text = (root / 'Drivables.cpp').read_text()
    commit_exit = block('Drivables.cpp', '\t\tvoid CommitExit(')
    assert 'StandingExitYaw()' not in commit_exit and 'SetAngleZ(pc, livePitch, 0, liveYaw)' in commit_exit
    cpp=Path(folder)/'camera-input.cpp';cpp.write_text('#include <initializer_list>\n'+prefix+body+tests)
    exe=Path(folder)/'camera-input'
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

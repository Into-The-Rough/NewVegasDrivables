"""Check native Pip-Boy states yield both vehicle input and the driver viewmodel."""

from pathlib import Path
import subprocess
import DrivingPauseFixture

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/driving_navigation_20260917'
WORK.mkdir(parents=True, exist_ok=True)
camera = (ROOT / 'drivables/DriveCamera.cpp').read_text()
drive = (ROOT / 'Drivables.cpp').read_text()
start = camera.index('\tint __fastcall CameraUpdateHook(')
camera = camera[start:camera.index('\n\t\tbool missileCamera =', start)]
camera += '\n ++vehicleCameraWrites; return -1;\n}\n'
start = drive.index('\tstatic bool PrepareDrivingFrame(')
end = '\n\t\tif (s_recoveryCooldown > 0)' if 'DrivingPause::Prepare(' in drive else '\n\t\tif (s_menuPaused)'
update = drive[start:drive.index(end, start)]
update = update.replace('static bool PrepareDrivingFrame(DrivingFrame& frame)', 'static void UpdateDriving(float dt)').replace('\n\t\tfloat dt = frame.dt;', '').replace('PlayerCharacter*& pc = frame.player;\n\t\tpc =', 'PlayerCharacter* pc =').replace('return false;', 'return;')
update += '\n ++vehicleInputUpdates;\n}\n'

prefix = r'''
#include <cassert>
#include <cstdio>
#include "audio/PostLoadFade.h"
#define __fastcall
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct TESObjectREFR {};
struct NiNode { unsigned flags=0xA4; void SetHidden(bool b){flags=b?flags|1u:flags&~1u;} bool hidden() const{return flags&1;} };
struct NiVector3 { float x=0,y=0,z=0; };
using Vec = NiVector3;
struct NiAVObject { struct { NiVector3 translate; } m_transformLocal; };
struct Cell { UInt32 refID=42; };
struct PlayerCharacter {
 NiNode* node1stPerson=nullptr; NiNode* body=nullptr; Vec position; Cell* parentCell=nullptr;
 NiNode* GetRefNiNode(){return body;}
 static PlayerCharacter* GetSingleton();
};
struct Menu { UInt32 id=1002; };
struct InterfaceManager {
 UInt32 currentMode=1,pipBoyMode=0; Menu* activeMenu=nullptr;
 static InterfaceManager* GetSingleton();
};
static PlayerCharacter* player=nullptr;
static InterfaceManager* uiInstance=nullptr;
PlayerCharacter* PlayerCharacter::GetSingleton(){return player;}
InterfaceManager* InterfaceManager::GetSingleton(){return uiInstance;}
static struct {bool driving=false; unsigned vehRefID=0; struct {bool livingMount=false;} cfg;} s_playerSession;
struct DialogMenu {static bool Get(){return false;}};
namespace PipBoyPoseTrace { bool Camera(unsigned,unsigned){return false;} void Sample(const char*,unsigned){} }
static bool s_aiDriving=false,s_menuPaused=false;
static Vec s_menuPlayerPos;
static UInt32 s_menuPlayerCellID=0;
static int originals=0,vehicleCameraWrites=0,vehicleInputUpdates=0,disarms=0,pausedAudio=0,logs=0;
static bool dropPlayer=false;
static VehicleAudio::PostLoadFade s_loadAudioFade;
namespace VehicleRadio {void DisarmInput(){++disarms;}}
namespace VehicleAudio {void UpdatePaused(float dt){assert(dt==0.016f);++pausedAudio;}}
void Log(const char*,...){++logs;}
static int NativeCamera(void* node,void* data) {
 assert(node==(void*)1 && data==(void*)2);
 if(player && player->node1stPerson) assert(!player->node1stPerson->hidden());
 if(player && player->body) assert(player->body->hidden());
 ++originals;
 if(dropPlayer) player=nullptr;
 return 123;
}
using CameraUpdateFn=int(*)(void*,void*);
static CameraUpdateFn s_originalCameraUpdate=NativeCamera;
static int holds=0,heldBegins=0,eyeQueries=0;
static bool s_pipBoyCameraLogged=false;
static unsigned s_cameraFinalCalls=0;
struct RideContinuation { static RideContinuation Capture(PlayerCharacter*){return {};} };
namespace CameraLookDiagnostics { enum class Stage { CameraBefore }; void Camera(Stage,NiAVObject*){} }
namespace SeatNodeEpoch { void Begin(){} }
namespace RiderFirstPerson { void Reset(){} bool BodyEyePosition(PlayerCharacter*,NiVector3&){++eyeQueries;return false;} }
namespace DrivingCameraClearance { void Reset(){} }
namespace DrivingCameraHandoff { void Reset(){} }
static bool HorseCameraLocalPosition(NiAVObject*,const NiVector3&,NiVector3&){assert(false);return false;}
static void PipBoyCameraTrace(PlayerCharacter*,NiAVObject*,const NiVector3&){assert(false);}
static void HoldFirstPersonArms(PlayerCharacter*,NiAVObject*){assert(false);}
struct VATSCameraData { UInt32 mode=0; static VATSCameraData* Get(){static VATSCameraData d;return &d;} };
static struct {bool active=false;} s_cameraTransition;
namespace DrivingCameraMotion { struct Director {bool active=false;float weight=0;}; struct Motion {Director director;}; const Motion& Read(){static Motion m;return m;} }
namespace Drivables::DrivingPauseAccess { void HoldStill(bool begin,float){++holds;heldBegins+=begin;} void BeginTravel(){} }
namespace HorseGateTransit { bool Hold(PlayerCharacter*,float){return false;} }
namespace HopperGateTransit { bool Active(){return false;} }
namespace TankFlamer { void Stop(){} }
namespace IndustrialControls { void Pause(){} }
'''

suffix = r'''
int main() {
 InterfaceManager ui; uiInstance=&ui;
 PlayerCharacter pc; player=&pc; NiNode arms,body; pc.body=&body; Cell cell; Menu menu;
 pc.node1stPerson=&arms; pc.parentCell=&cell; pc.position={1,2,3};
 ui.activeMenu=&menu; s_playerSession.driving=true;
 //native states 1/2 precede the open menu; 4/5 still own the closing animation
 for(UInt32 mode=1;mode<=5;++mode) {
  ui.currentMode=mode==3?2:1; ui.pipBoyMode=mode;
  s_menuPaused=false; arms.SetHidden(true); body.SetHidden(false);
  int before=originals;
  assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==123);
  assert(originals==before+1 && !arms.hidden() && !vehicleCameraWrites);
  assert(body.flags==0xA5 && arms.flags==0xA4);
  s_loadAudioFade.Begin(true);s_loadAudioFade.Update(100);s_loadAudioFade.Update(110);
  const auto elapsed=s_loadAudioFade.elapsed;const auto gain=s_loadAudioFade.gain;
  UpdateDriving(0.016f);
  assert(!s_loadAudioFade.clockStarted && s_loadAudioFade.elapsed==elapsed && s_loadAudioFade.gain==gain);
  assert(s_menuPaused && !vehicleInputUpdates && s_menuPlayerCellID==42 && s_menuPlayerPos.z==3);
  int logged=logs;
  UpdateDriving(0.016f); assert(logs==logged);
 }
 //the arm raise and the open menu hold the world itself, only states 1, 4 and 5 drive the hull still
 assert(holds==6 && heldBegins==3);
 ui.pipBoyMode=0; ui.currentMode=1; arms.SetHidden(true); body.SetHidden(false);
 assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==-1 && arms.hidden());
 UpdateDriving(0.016f); assert(vehicleInputUpdates==1 && vehicleCameraWrites==1);
 ui.currentMode=2; s_menuPaused=false; UpdateDriving(0.016f);
 assert(s_menuPaused && vehicleInputUpdates==1);
 //ai passes wait without stealing the player's pause bookkeeping
 s_aiDriving=true; s_menuPaused=false; ui.currentMode=1; ui.pipBoyMode=1;
 int audio=pausedAudio,disarmed=disarms;
 s_loadAudioFade.Update(120);
 UpdateDriving(0.016f);
 assert(!s_menuPaused && pausedAudio==audio && disarms==disarmed);
 assert(s_loadAudioFade.clockStarted);
 assert(holds==6);
 s_aiDriving=false; uiInstance=nullptr;
 UpdateDriving(0.016f); assert(s_menuPaused);
 assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==-1);
 uiInstance=&ui; pc.node1stPerson=nullptr; pc.body=nullptr;
 assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==123);
 player=nullptr; assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==123);
 player=&pc; pc.node1stPerson=&arms; pc.body=&body; arms.SetHidden(true); body.SetHidden(false); dropPlayer=true;
 assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==123 && !player);
 s_originalCameraUpdate=nullptr;
 assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==0);
 s_originalCameraUpdate=NativeCamera; s_playerSession.driving=false;
 assert(CameraUpdateHook((void*)1,nullptr,(void*)2)==-1);
 std::puts("native Pip-Boy opening/open/closing camera and vehicle-input contracts passed");
}
'''

path = WORK / 'driving_pipboy_harness.cpp'
pause = DrivingPauseFixture.owner(drive, pause_only=True)
if pause:
    prefix += '\nstruct {bool livingMount=false,hopper=false;} s_cfg; UInt32 s_vehRefID=1;\n'
path.write_text(prefix + camera + pause + update + (DrivingPauseFixture.aliases() if pause else '') + suffix)
exe = WORK / 'driving_pipboy_harness'
subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', '-no-pie', '-I', str(ROOT), str(path), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)

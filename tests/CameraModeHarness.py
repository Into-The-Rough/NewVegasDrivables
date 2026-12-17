"""Check the production chase-camera gates and their diagnostic flags together."""
from pathlib import Path
import subprocess
import tempfile
ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/DriveCamera.cpp').read_text()
gate = source[source.index('bool mountedDialogue ='):source.index('bool shotAllowed =')]
start = source.index('\t\tPlayerCharacter* clearancePlayer =')
end = source.index('\n\t\tCameraLookDiagnostics::Camera(', start)
stubs = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "camera/CameraLookDiagnostics.h"
using UInt32=uint32_t;
using namespace Drivables;
struct PlayerCharacter { bool third=true,byte64C=true,dead=false; bool GetDead(){return dead;} bool IsThirdPerson(){return third;} static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct { bool driving=true; struct { unsigned phase=0; } transition; struct {bool livingMount=false;} cfg; } s_playerSession;
auto* s_cur=&s_playerSession;
bool s_aiDriving=false,shotCamera=false,riderHeadCamera=false;
bool loopCamera=false,flybyCamera=false,missileCamera=false,beamCamera=false;
unsigned s_mountPhase=0;
void* cameraNode=&player;
struct { bool active=false,bicycleMount=false; } s_cameraTransition;
struct VATSCameraData { unsigned mode=0; static VATSCameraData* Get(){static VATSCameraData data;return &data;} };
namespace ThermalView { bool active=false; bool Active(){return active;} }
namespace Drivables::DrivingCameraHandoff { bool onFoot=false; bool HorseExitActive(){return onFoot;} void Reset(){} }
namespace PlayerSeat {unsigned id=0;unsigned Vehicle(){return id;}}
struct {unsigned currentMode=1,pipBoyMode=0;} menu;auto* ui=&menu;
namespace Drivables::DrivingCameraMotion { struct { struct { bool active=false; float weight=0; } director; } state; const auto& Read(){return state;} }
bool handoff=false,horseExit=false;
struct DialogMenu {static inline bool open=false; static bool Get(){return open;}};
unsigned Flags(){
'''
checks = r'''
horseExit=horseExitCamera;handoff=bicycleHandoff;return cameraTraceFlags;
}
int main(){
 using namespace CameraLookDiagnostics;
 assert(Flags()==Clearance);
 DialogMenu::open=true;assert(Flags()==0&&!handoff&&!horseExit);
 s_playerSession.cfg.livingMount=true;assert(Flags()==0&&!handoff&&!horseExit);
 DialogMenu::open=false;assert(Flags()==Clearance);
 s_playerSession.cfg.livingMount=false;
 for(unsigned phase:{6u,2u}){
  s_mountPhase=s_playerSession.transition.phase=phase;s_playerSession.cfg.livingMount=true;
  assert((Flags()&Clearance)!=0);player.third=false;assert((Flags()&Clearance)==0);player.third=true;
  s_playerSession.cfg.livingMount=false;assert((Flags()&Clearance)==0);
 }
 s_mountPhase=s_playerSession.transition.phase=0;
 VATSCameraData::Get()->mode=4;assert(Flags()==Vats);VATSCameraData::Get()->mode=0;
 ThermalView::active=true;assert(Flags()==Thermal);ThermalView::active=false;
 DrivingCameraMotion::state.director.active=true;assert(Flags()==Director);DrivingCameraMotion::state.director.active=false;
 DrivingCameraMotion::state.director.weight=.01f;assert(Flags()==Director);DrivingCameraMotion::state.director.weight=0;
 s_playerSession.transition.phase=1;assert(Flags()==RideTransition);s_playerSession.transition.phase=0;
 s_mountPhase=1;assert(Flags()==Mount);s_mountPhase=0;
 s_cameraTransition.active=true;assert(Flags()==Transition);s_cameraTransition.active=false;
 s_playerSession.transition.phase=1;s_mountPhase=1;s_cameraTransition.bicycleMount=true;
 Flags();assert(handoff);
 DialogMenu::open=true;Flags();assert(!handoff);DialogMenu::open=false;Flags();assert(handoff);
 for(unsigned phase:{0u,2u,5u,7u}){s_playerSession.transition.phase=phase;Flags();assert(!handoff);}
 s_playerSession.transition.phase=1;
 for(bool* gate:{&s_aiDriving,&shotCamera,&ThermalView::active,&DrivingCameraMotion::state.director.active}){
  *gate=true;Flags();assert(!handoff);*gate=false;
 }
 player.third=false;Flags();assert(!handoff);player.third=true;
 VATSCameraData::Get()->mode=4;Flags();assert(!handoff);VATSCameraData::Get()->mode=0;
 DrivingCameraMotion::state.director.weight=.1f;Flags();assert(!handoff);DrivingCameraMotion::state.director.weight=0;
 s_playerSession.driving=false;Flags();assert(!handoff);s_playerSession.driving=true;
 cameraNode=nullptr;Flags();assert(!handoff);cameraNode=&player;
 s_cameraTransition.bicycleMount=false;s_playerSession.transition.phase=0;s_mountPhase=0;
 shotCamera=true;
 loopCamera=true;assert(Flags()==(Shot|LoopShot));loopCamera=false;
 flybyCamera=true;assert(Flags()==(Shot|FlybyShot));flybyCamera=false;
 missileCamera=true;assert(Flags()==(Shot|MissileShot));missileCamera=false;
 beamCamera=true;assert(Flags()==(Shot|BeamShot));beamCamera=false;
 shotCamera=false;assert(Flags()==Clearance);
 DrivingCameraHandoff::onFoot=true;Flags();assert(!horseExit);
 s_playerSession.driving=false;Flags();assert(horseExit);
 player.byte64C=false;Flags();assert(!horseExit);player.byte64C=true;
 ui->pipBoyMode=1;Flags();assert(!horseExit);ui->pipBoyMode=0;
 VATSCameraData::Get()->mode=4;Flags();assert(!horseExit);VATSCameraData::Get()->mode=0;
 PlayerSeat::id=7;Flags();assert(!horseExit);PlayerSeat::id=0;
 player.dead=true;Flags();assert(!horseExit);player.dead=false;

 puts("PASS camera modes: native VATS, thermal, director, mount and all shot owners explain the chase-clearance bypass");
}
'''
with tempfile.TemporaryDirectory(prefix='buggy-camera-modes-') as directory:
    cpp=Path(directory)/'modes.cpp';exe=Path(directory)/'modes'
    cpp.write_text(stubs+gate+source[start:end]+checks)
    subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

"""Replay the recorded 340-to-120 jogging dismount through the mounted camera settings."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
motion = (root / "camera/DrivingCameraMotion.cpp").read_text()
pin = (root / "drivables/DriveCamera.cpp").read_text()
framing = pin[pin.index("static float OnFootZoom("):pin.index("static void RestoreCameraPin(")]
boom = motion[motion.index("void MountBoom("):motion.index("void InitializeMount(")]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include "camera/DrivingCameraHandoffPolicy.h"
#include "drivables/LivingMount.h"
#include "drivables/HorseBoarding.h"
struct NiVector3 {float x,y,z;};
namespace Drivables {
struct Config {
 float camFrameGap=0, camDistMin=340, seatZOffset=0, camOffsetZ=79;
 bool mountLowSeat=false;
};
struct State { float distance=340; } s_state;

NiVector3 s_exitLanding{};
float s_exitPhase=0, s_savedChaseZoom=120, s_savedVanityMin=30, s_savedChaseMax=600;
float s_savedShoulderX=15, s_savedShoulderZ=3;
bool s_camPinned=true;
float zoom, maxDist[2], minDist[2], sx[2], sz[2];
auto kEngine_ChaseZoom=(uintptr_t)&zoom, kSetting_ChaseCameraMax=(uintptr_t)maxDist,
 kSetting_VanityWheelMin=(uintptr_t)minDist, kSetting_OverShoulderPosX=(uintptr_t)sx,
 kSetting_OverShoulderPosZ=(uintptr_t)sz;
unsigned GetPlayerVehicle(){return 1;}

namespace RideViews {bool Cycles(const Config&){return false;} float Gap(const Config&){return 0;}}
namespace CamTrim {float Dist(){return 0;} float Height(){return 0;}}
namespace RideTransition {float phase;float HorseExitPhase(unsigned,NiVector3&){return phase;}}
namespace ChaseOrbit {void Arm(const Config&,unsigned,unsigned,bool,float,bool,float,bool,float,const NiVector3*){}}
'''
checks = r'''
}
int main(){
 using namespace Drivables;
 for(float hz:{30.f,60.f,144.f}){
  Config cfg;
  float dt=1/hz, last=340;
  s_exitPhase=RideTransition::phase=0;
  MountBoom(cfg,dt,80,false,false,true);
  assert(zoom==340 && sz[1]==79);
  for(int i=1;i<=std::ceil(hz*34.f/30.f);++i){
   RideTransition::phase=std::fmin(i*dt/(34.f/30.f),1.f);
   MountBoom(cfg,dt,80,false,false,true);
   assert(zoom<=last && (last-zoom)*hz<310.f && zoom==minDist[1] && zoom==maxDist[1]);
   if(RideTransition::phase>=.5f) assert(zoom<260);
   last=zoom;
  }
  assert(std::fabs(zoom-120)<3 && std::fabs(sx[1]-15)<1 && std::fabs(sz[1]-3)<2);
  RideTransition::phase=0;
  MountBoom(cfg,dt,80,false,false,true);
  assert(zoom<240);
  MountBoom(cfg,dt,80,true,false,true);
  assert(zoom==340 && sx[1]==0);
 }
}
'''
with TemporaryDirectory() as directory:
    cpp = Path(directory) / "jog.cpp"
    cpp.write_text(fixture + framing + boom + checks)
    exe = cpp.with_suffix("")
    subprocess.run(["g++", "-std=c++17", "-O2", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

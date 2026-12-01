"""Replay logged flat-ground wheelspin through the production unstick coordinator."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


physics = (ROOT / 'drivables/HavokPhysics.cpp').read_text()
core = (ROOT / 'drivables/CoreState.h').read_text()
fixture = r'''
#include "drivables/Config.h"
#include "dynamics/HavokBody.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#define __declspec(x) alignas(16)
using namespace Drivables;
void Log(const char*, ...) {}
struct TESForm { UInt32 refID=0; };
struct TESObjectREFR { struct { float x=0,y=0,z=0; } position; };
struct hkpRigidBody { struct { float bodyMassInv=1.f/5500; } motion; } body;
struct Session { struct {
 bool fWheelGnd[4]={true,true,true,true};
 float fWheelSupport[4]={1,1,1,1},suspensionReachExcess[4]={},fGndZ[4]={};
} springs; } session;
Session* s_cur=&session;
Config s_cfg;
DrivingDynamics::State s_dynamics;
HavokBody::Frame s_hkFrame;
SNAG_STATE;
SnagRuntime s_snag;
SNAG_CONSTANTS
bool HkActive(){return true;}
namespace SupportRide { bool OffLevel(){return false;} }
bool s_airborne=false,s_rollover=false,s_snagRampNear=false;
float s_fWallNear=0,s_fCollTimer=0,s_landCaptureTime=0,s_landReboundTime=0;
float s_fPitchApply=0,s_fRollApply=0,s_fAlpha=0,s_fVertVel=0,s_hkImpScale=1;
struct { bool flight=false,candidate=false; } s_landingGate;
unsigned s_snagProbeCount=0,s_snagAssistCount=0,queries=0,impulses=0;
bool s_hkImpulsedThisFrame=false;
TESObjectREFR* s_hkRef=nullptr;
void* s_hkWorldObj=nullptr;
void* s_hkBody=&body;
constexpr unsigned kFunc_ApplyLinearImpulse=1;
float lift=0;
bool ProbeGround(float,float,float,UInt32,float* height,void*,TESForm** base,TESObjectREFR*,TESObjectREFR*) {
 ++queries;*height=0;*base=nullptr;return true;
}
template<class T> T ThisCall(unsigned,void*,float (*v)[4]) {
 ++impulses;assert((*v)[0]==0 && (*v)[1]==0);lift+=(*v)[2]*body.motion.bodyMassInv;
}
COORDINATOR
int main() {
 s_hkFrame.upDot=1;
 s_cfg.wheelRadF=s_cfg.wheelRadR=69.38115f;
 s_cfg.dynamicsFrontDistance=s_cfg.dynamicsRearDistance=123.2f;
 TESObjectREFR vehicle;
 unsigned cases=0;
 for(float dt : {1.f/30,1.f/75,1.f/144})
  for(float direction : {-1.f,1.f})
   for(float speed : {.12f,.49f,.89f})
    for(bool active : {false,true}) {
     for(bool native : {false,true}) {
      s_cfg.nativeTyreCollision=native;
      s_snag={};queries=impulses=0;lift=0;s_hkImpulsedThisFrame=false;
      s_dynamics.patch[2].slipRatio=s_dynamics.patch[3].slipRatio=.90f;
      if(active){s_snag.kind=HavokBody::kSnagSeam;s_snag.stalledTime=1;s_snag.supportMode=HavokBody::kSnagSupportFull;}
      for(int frame=0;frame<int(.9f/dt);++frame)
       HkApplySnagAssist(&vehicle,dt,direction,0,0,direction*speed,0);
      if(native) {
       assert(!queries && !impulses && lift==0 && !s_hkImpulsedThisFrame);
       assert(s_snag.kind==HavokBody::kSnagNone && s_snag.stalledTime==0);
       assert(s_snag.gateMask & kSnagGateVehicle);
      } else {
       assert(queries>0 && impulses>0 && lift>.7f);
      }
     }
     ++cases;
    }
 printf("PASS bounce: %u logged-speed/direction/frame-rate/start-state cases reproduce old lift; native tyres receive zero unstick probes or impulses\n",cases);
}
'''
fixture = fixture.replace('SNAG_STATE', block(core, 'struct SnagRuntime'))
start = physics.index('constexpr float kSnagDemandMin')
end = physics.index('\n\tUInt8* HkResolveBody', start)
fixture = fixture.replace('SNAG_CONSTANTS', physics[start:end])
fixture = fixture.replace('COORDINATOR', '\n'.join(block(physics, marker) for marker in [
    'const char* HkSnagName(', 'const char* HkSnagSupportName(',
    'static void HkFinishSnag(', 'void HkApplySnagAssist(']))
with tempfile.TemporaryDirectory(prefix='hummer-bounce-') as directory:
    cpp = Path(directory) / 'bounce.cpp'
    cpp.write_text(fixture)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(directory) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-include', 'tests/msvc_compat.h', '-I', str(ROOT), str(cpp), '-o', str(exe)], cwd=ROOT, check=True)
        subprocess.run([str(exe)], cwd=ROOT, check=True)

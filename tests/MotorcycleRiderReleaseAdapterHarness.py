from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/HavokPhysics.cpp").read_text()
start = source.index("\t\tHkBodyTouch riderTouch;")
end = source.index("\t\tHavokBody::PhysicalRolloverEvent event", start)
prefix = r"""#include "dynamics/MotorcycleRiderRelease.h"
#include <cassert>
#include <initializer_list>
struct HkBodyTouch {};
namespace DrivingDynamics {constexpr unsigned kHandlingBalanced=1;}
bool s_driving=true,s_rollover=false,s_airborne=false;
float s_jumpGrace=0,angularSpeed=3;
struct {bool candidate=false,flight=false;} s_landingGate;
struct {bool easyRoads=false;} s_cfgGlobal;
bool touch=false, engaged=true, s_aiDriving=false, s_mountPhase=false, s_impactBailoutPending=false;
struct {bool passiveMotion=false;float motorcycleSideFallTime=0;
 bool flightAuthority=false;
 MotorcycleRiderRelease::Landing motorcycleLanding;
 struct {bool raised=false,stoppie=false,gestureArmed=false;float leanBack=0;} motorcyclePitch;
} session;
auto s_cur=&session;auto& s_playerSession=session;
struct {bool motorcycle=true,bicycle=true,hoverBike=false;unsigned handlingPreset=1;} s_cfg;
struct {float upDot=.39f;} s_hkFrame;
struct {float tippedTime=0;bool active=false;} s_hkRollover;
namespace SupportRide { bool Engaged(){return engaged;} float Up(float u){return u;} }
bool HkRecentBodyTouch(float, HkBodyTouch&){return touch;}
void Log(const char*,...){}
struct {struct {struct {struct {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};} rotation;} transform;} motionState;} motionFixture;
struct {decltype(motionFixture) motion;} rigid;auto body=&rigid;
void step(bool clearAir=false,float linearSpeed=20) {float dt=1.f/60;bool nearGround=true;
"""
suffix = r"""
}
int main(){
for (unsigned preset:{0u,1u,2u}) {
 s_cfg.handlingPreset=preset;
 s_airborne=s_landingGate.flight=true;engaged=false;step(true);
 assert(session.motorcycleLanding.air==(preset==1));
 s_airborne=false;s_landingGate.candidate=engaged=true;step();
 assert(s_impactBailoutPending==(preset!=1));
 for(int i=0;i<8;i++)step();
 assert(s_impactBailoutPending);
 s_impactBailoutPending=false;
 s_landingGate={};
}
s_cfg.handlingPreset=1;
step();assert(s_impactBailoutPending);
s_impactBailoutPending=false;s_aiDriving=true;step();assert(!s_impactBailoutPending);s_aiDriving=false;
session.passiveMotion=true;step();assert(!s_impactBailoutPending);session.passiveMotion=false;
s_mountPhase=true;step();assert(!s_impactBailoutPending);s_mountPhase=false;
s_cfg.motorcycle=false;step();assert(!s_impactBailoutPending);s_cfg.motorcycle=true;
s_cfg.hoverBike=true;step();assert(!s_impactBailoutPending);s_cfg.hoverBike=false;
step(true);assert(!s_impactBailoutPending);
engaged=false;step();assert(!s_impactBailoutPending);
touch=true;step();assert(s_impactBailoutPending);
s_impactBailoutPending=false;s_hkFrame.upDot=.94f;touch=false;engaged=true;
auto& r=body->motion.motionState.transform.rotation.cr;r[2][2]=.438f;r[1][2]=.895f;
for(int i=0;i<20;i++)step(false,.1f);assert(!s_impactBailoutPending);
s_mountPhase=true;step(false,.1f);assert(session.motorcycleSideFallTime==0);s_mountPhase=false;
for(int i=0;i<20;i++)step(false,.1f);assert(!s_impactBailoutPending);
for(int i=0;i<11;i++)step(false,.1f);assert(s_impactBailoutPending);
step(false,.1f);assert(session.motorcycleSideFallTime==0);
engaged=false;touch=false;r[1][2]=0;
for(bool inAir:{false,true}) {
 s_impactBailoutPending=false;
 for(int i=0;i<=30;i++) {
  float angle=i*12*.0174532925f;
  s_hkFrame.upDot=r[2][2]=std::cos(angle);r[0][2]=-std::sin(angle);
  step(inAir);
 }
 assert(s_impactBailoutPending==!inAir);
}
s_hkFrame.upDot=r[2][2]=1;engaged=true;step();assert(!s_impactBailoutPending);
s_hkFrame.upDot=r[2][2]=-.9f;engaged=false;step();assert(s_impactBailoutPending);
}
"""
with tempfile.TemporaryDirectory() as folder:
    cpp = Path(folder) / "adapter.cpp"
    exe = Path(folder) / "adapter"
    cpp.write_text(prefix + source[start:end] + suffix)
    subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined", "-no-pie", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    for mode, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-fsanitize=address,undefined', '-no-pie'])]:
        binary = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', *flags, str(ROOT / 'tests/MotorcycleRiderReleaseHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
print("PASS production rider-release adapter: player/AI, passive, mounting, motorcycle/car/hover, air, tyre/hull contact")

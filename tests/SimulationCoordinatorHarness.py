"""Exercise whole production coordinators against ordered stage boundary contracts.

Stage bodies are doubles; follower/native cancellation is exercised by its own
lifetime harness. These checks prove the real coordinators honor stage results.
"""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/simulation_coordinators'
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT / 'Drivables.cpp').read_text()
rider_abort = 'if (!PresentDrivingRider(frame, relAccel)) return;' in source


def extract(marker, structure=False):
    if marker == 'struct VehicleStepGeometry {' and 'using VehicleStepGeometry = RoadSupportRuntime::Geometry;' in source:
        header = (ROOT / 'drivables/RoadSupportRuntime.h').read_text()
        first = header.index('struct Geometry\n')
        end = header.index('};', first) + 2
        return header[first:end].replace('struct Geometry', 'struct VehicleStepGeometry') + '\n'
    start = source.index(marker)
    brace = source.index('{', start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1] + (';' if structure else '') + '\n'
    raise AssertionError(marker)


prefix = r'''
#include <cassert>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
using UInt32 = unsigned;
#endif
struct NiVector3 {float x=1,y=2,z=3;};
struct TESObjectREFR { unsigned refID=17; bool actor=false; NiVector3 position; bool IsActor(){return actor;} };
struct Actor : TESObjectREFR {};
struct PlayerCharacter : Actor {};
struct Config { bool fixedWing=false, boat=false; float crashDamageMult=.04f; unsigned scaled=0; } s_cfg;
namespace DrivingDynamics { struct Parameters {}; struct AirborneContact {}; }
namespace SteeringRuntime { struct Frame {}; }
struct SuspensionContactFrame {};
struct BailoutSnapshot { unsigned token=0; };
bool s_engineOn=true, s_aiDriving=false, s_airborne=false; float s_engStartTimer=0, s_fCollVel=3;
struct Bank {bool driving=false,passiveMotion=false;struct {float speed=-12;} planarMotion;};
Bank s_playerSession,otherSession;Bank* s_cur=&otherSession;
std::vector<int> calls,extraCalls;
unsigned flags=0; int abortStage=0;
Actor hull, refreshedHull; PlayerCharacter player, refreshedPlayer;
void note(int id){calls.push_back(id);}
bool flag(unsigned bit){return (flags & (1u << bit))!=0;}
namespace RiderFitness {
 struct Factors {unsigned scale=0;};
 Factors Evaluate(Actor* pc,TESObjectREFR* veh,const Config& cfg){
  assert(pc==&player && veh==&hull && &cfg==&s_cfg);extraCalls.push_back(31);return {2};
 }
 void ScaleConfig(Config& cfg,const Factors& f){
  assert(&cfg!=&s_cfg && cfg.scaled==0 && f.scale==2);extraCalls.push_back(32);cfg.scaled=f.scale;
 }
}
RiderFitness::Factors s_riderStep;
void config(const Config& c){
 bool scaled=s_cur==&s_playerSession && !s_aiDriving;
 assert(scaled ? &c!=&s_cfg && c.scaled==2 : &c==&s_cfg && c.scaled==0);
}
namespace CarCrushClimb {
 struct Input {float dt,throttle,brake;UInt32 filter;bool powered=true;float driveImpulse=0;};
 bool Begin(TESObjectREFR* veh,const Config& cfg,const Input& in){
  assert(veh==&hull && in.dt==.02f && in.throttle==.6f && in.brake==.3f && in.filter==23);
  assert(in.powered==(s_engineOn && !s_airborne && !flag(4) && !s_cur->passiveMotion));
  assert(in.driveImpulse==0);config(cfg);extraCalls.push_back(33);return abortStage!=12;
 }
}
bool HkDrainBumpCandidate(TESObjectREFR* veh,const Config& cfg,const CarCrushClimb::Input& in,float speed){
 assert(veh==&hull && in.filter==23 && in.throttle==.6f && speed==12);config(cfg);
 extraCalls.push_back(34);return abortStage!=13;
}
struct hkpRigidBody {};
hkpRigidBody body;void* s_hkBody=&body;float s_hkImpScale=2;
UInt32 s_vehRefID=17;
bool hordeActive=false,hordeAccept=false,hordeResolve=true,s_hkImpulsedThisFrame=false,s_hkPrevCmdValid=true;
bool HkActive(){extraCalls.push_back(41);return hordeActive;}
TESObjectREFR* ResolveVehicleRef(){extraCalls.push_back(42);return hordeResolve ? &refreshedHull : nullptr;}
namespace HordeBoundary {
 bool Apply(unsigned id,hkpRigidBody* b,const NiVector3& p,float scale,float dt){
  assert(id==17 && b==&body && &p==&refreshedHull.position && scale==2 && dt==.02f);
  extraCalls.push_back(43);return hordeAccept;
 }
}
void EngineCut(const char*){note(91);}
bool DamageVehicle(TESObjectREFR* p,float amount){assert(p==&hull && amount==25);note(92);return abortStage!=9;}
float VehicleBaseHealth(TESObjectREFR*){return 100;}
namespace OneBody { float Health(unsigned id){assert(id==17);return 100;} }
template<class... T> void Log(const char*,T...){note(93);}
namespace Plane {
 struct Impact {float damage=0,speed=4;bool cutEngine=false;} impact;
 Impact Step(TESObjectREFR* p,float dt,float brake){assert(p==&hull && dt==.02f && brake==.2f);note(90);return impact;}
 bool EnginesFailed(unsigned id){assert(id==17);return flag(0);}
}
bool StepBoat(TESObjectREFR* p,float dt,float throttle,float steer){assert(p==&hull && dt==.02f && throttle==.8f && steer==-.4f);note(94);return abortStage!=11;}
'''
frames = ''.join(extract('struct ' + name + ' {', True) for name in [
    'VehicleStepContext', 'VehicleStepMotion', 'VehicleStepGeometry',
    'VehicleStepSupport', 'VehicleStepLanding', 'VehicleStepAttitudeModes',
    'VehicleStepLean', 'VehicleStepPose', 'VehicleStepControls', 'VehicleStepDrive',
    'DrivingFrame', 'DrivingBailoutFrame'])

boundaries = r'''
void context(const VehicleStepContext& c) {
 assert(c.vehicle==&hull && c.player==&player && c.actor==(hull.actor?&hull:nullptr));
 config(c.config);assert(c.dt==.02f);
}
VehicleStepDrive PrepareVehicleStepDynamics(VehicleStepContext& c,VehicleStepControls& in,VehicleStepMotion& m,VehicleStepLean& l) {
 context(c);assert(c.filterInfo==0 && m.forward==0 && l.roll==0);
 assert(in.throttle==.8f && in.serviceBrake==.2f && in.handbrake==.3f && in.steerInput==-.4f && in.boost);
 note(1);c.filterInfo=23;in.throttle=.6f;m.verticalSpeed=7;l.roll=8;
 VehicleStepDrive d={};d.tyreContact=flag(0);d.selfRightingAttitude=flag(1);d.stabilizedAttitude=flag(2);
 d.balanceSteering=flag(3);d.rolloverActive=flag(4);d.tyreSurfaceFx=flag(5);d.inclineAngle=9;return d;
}
bool ResolveVehicleStepCollisions(const VehicleStepContext& c,VehicleStepMotion& m,bool tyre,float& throttle,float& roll) {
 context(c);assert(c.filterInfo==23 && tyre==flag(0) && m.verticalSpeed==7 && throttle==.6f && roll==8);
 note(2);m.verticalSpeed=10;throttle=.5f;roll=11;return abortStage!=14;
}
void SampleVehicleStepSupport(const VehicleStepContext& c,float vz,bool self,VehicleStepGeometry& g,VehicleStepSupport& s) {
 context(c);assert(vz==10 && self==flag(1) && g.dynamicsFront==0 && s.releaseForce[3]==0);
 note(3);g.dynamicsFront=12;s.planePitch=13;
}
VehicleStepLanding AdvanceVehicleStepLanding(const VehicleStepContext& c,const VehicleStepGeometry& g,VehicleStepSupport& s,VehicleStepMotion& m,bool self,bool stable,float incline) {
 context(c);assert(g.dynamicsFront==12 && s.planePitch==13 && m.verticalSpeed==10);
 assert(self==flag(1) && stable==flag(2) && incline==9);note(4);
 m.verticalSpeed=14;s.planePitch=15;return {flag(6),16,17,abortStage!=8};
}
VehicleStepPose ApplyVehicleStepPose(const VehicleStepContext& c,const VehicleStepGeometry& g,VehicleStepSupport& s,VehicleStepMotion& m,const DrivingDynamics::Parameters&,bool landed,VehicleStepAttitudeModes modes,VehicleStepLean& l) {
 context(c);assert(g.dynamicsFront==12 && s.planePitch==15 && m.verticalSpeed==14 && l.roll==11);
 assert(landed==flag(6) && modes.selfRighting==flag(1) && modes.stabilized==flag(2) && modes.balanceSteering==flag(3));
 note(5);m.verticalSpeed=18;l.roll=19;VehicleStepPose p={};p.posePitch=20;p.continuation=abortStage!=10;return p;
}
void PresentVehicleStepWheels(const VehicleStepContext& c,const VehicleStepMotion& m,VehicleStepSupport& s,VehicleStepPose& p,bool balance,bool rollover,bool fx) {
 context(c);assert(m.verticalSpeed==18 && s.planePitch==15 && p.posePitch==20);
 assert(balance==flag(3) && rollover==flag(4) && fx==flag(5));note(6);p.posePitch=21;
}
void FinishVehicleStep(const VehicleStepContext& c,const VehicleStepControls& in,const VehicleStepMotion& m,const VehicleStepDrive& d,const VehicleStepSupport& s,const VehicleStepLanding& land,const VehicleStepPose& p,const VehicleStepLean& l) {
 context(c);assert(in.throttle==.5f && m.verticalSpeed==18 && d.inclineAngle==9 && s.planePitch==15);
 assert(land.landedThisFrame==flag(6) && land.carrierForward==16 && land.carrierLeft==17 && p.posePitch==21 && l.roll==19);note(7);
}
bool PrepareDrivingFrame(DrivingFrame& f) {
 assert(f.dt==.02f && !f.player && !f.vehicle && !f.actor);note(11);
 f.player=&player;f.vehicle=&hull;f.actor=&hull;return abortStage!=1;
}
bool ProduceDrivingControls(DrivingFrame& f,VehicleStepControls& in) {
 assert(f.player==&player && f.vehicle==&hull && f.actor==&hull);note(12);
 //model successful native re-resolution without changing the original actor borrow
 f.player=&refreshedPlayer;f.vehicle=&refreshedHull;in={.8f,.2f,.3f,-.4f,true};return abortStage!=2;
}
void drivingContext(const DrivingFrame& f) {
 assert(f.dt==.02f && f.player==&refreshedPlayer && f.vehicle==&refreshedHull && f.actor==&hull);
}
void controls(const VehicleStepControls& in) {
 assert(in.throttle==.8f && in.serviceBrake==.2f && in.handbrake==.3f && in.steerInput==-.4f && in.boost);
}
bool AdvanceDrivingPhysics(const DrivingFrame& f,const VehicleStepControls& in,DrivingBailoutFrame& b) {
 drivingContext(f);controls(in);assert(!b.armed && !b.hopperCrash);note(13);
 b.snapshot.token=73;b.armed=flag(0);b.hopperCrash=flag(1);return abortStage!=3;
}
bool UpdateDrivingWeapons(DrivingFrame& f){drivingContext(f);note(14);return abortStage!=4;}
float UpdateDrivingCamera(const DrivingFrame& f){drivingContext(f);note(15);return -3.5f;}
void UpdateDrivingActions(const DrivingFrame& f,const VehicleStepControls& in){drivingContext(f);controls(in);note(16);}
void PresentDrivingRider(const DrivingFrame& f,float accel){drivingContext(f);assert(accel==-3.5f);note(17);}
void FinishDrivingFrame(const DrivingFrame& f,DrivingBailoutFrame& b){drivingContext(f);assert(b.snapshot.token==73 && b.armed==flag(0) && b.hopperCrash==flag(1));note(18);}
'''
checks = r'''
int main(){
 for(unsigned actor=0;actor<2;++actor)for(flags=0;flags<128;++flags){
  hull.actor=actor;calls.clear();VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f);
  assert((calls==std::vector<int>{1,2,3,4,5,6,7}));
 }
 abortStage=8;calls.clear();assert(!VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));assert((calls==std::vector<int>{1,2,3,4}));abortStage=0;
 abortStage=10;calls.clear();assert(!VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));assert((calls==std::vector<int>{1,2,3,4,5}));abortStage=0;
 abortStage=14;calls.clear();assert(!VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));assert((calls==std::vector<int>{1,2}));abortStage=0;
 for(int stop=12;stop<=13;++stop){
  abortStage=stop;calls.clear();extraCalls.clear();assert(!VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));
  assert((calls==std::vector<int>{1}));
  assert(extraCalls==(stop==12?std::vector<int>{33}:std::vector<int>{33,34}));
 }
 abortStage=0;
 for(int ai=0;ai<2;++ai){
  s_cur=&s_playerSession;s_aiDriving=ai;calls.clear();extraCalls.clear();
  assert(VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));
  assert((calls==std::vector<int>{1,2,3,4,5,6,7}));
  assert(extraCalls==(ai?std::vector<int>{33,34}:std::vector<int>{31,32,33,34}));
 }
 s_cur=&otherSession;s_aiDriving=false;
 s_cfg.boat=true;calls.clear();VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f);
 assert((calls==std::vector<int>{94}));
 abortStage=11;calls.clear();assert(!VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));
 assert((calls==std::vector<int>{94}));abortStage=0;
 s_cfg.fixedWing=true;flags=0;Plane::impact={};calls.clear();VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f);
 assert((calls==std::vector<int>{90}) && s_fCollVel==0);
 flags=1;Plane::impact={.25f,4,true};calls.clear();VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f);
 assert((calls==std::vector<int>{90,91,91,92,93}));
 abortStage=9;calls.clear();assert(!VehicleStep(&hull,&player,.02f,.8f,.2f,.3f,true,-.4f));assert((calls==std::vector<int>{90,91,91,92}));abortStage=0;
 for(flags=0;flags<4;++flags)for(abortStage=0;abortStage<=4;++abortStage){
  calls.clear();UpdateDriving(.02f);std::vector<int> expected;
  for(int i=1;i<=(abortStage?abortStage:8);++i)expected.push_back(10+i);
  assert(calls==expected);
 }
 for(int mode=0;mode<6;++mode){
  abortStage=0;s_aiDriving=mode==0;s_playerSession.driving=mode!=1;
  hordeActive=mode>=3;hordeResolve=mode>=4;hordeAccept=mode==5;
  s_hkImpulsedThisFrame=false;s_hkPrevCmdValid=true;calls.clear();extraCalls.clear();UpdateDriving(.02f);
  assert((calls==std::vector<int>{11,12,13,14,15,16,17,18}));
  std::vector<int> expected;
  if(mode>=2)expected.push_back(41);
  if(mode>=3)expected.push_back(42);
  if(mode>=4)expected.push_back(43);
  assert(extraCalls==expected);
  assert(s_hkImpulsedThisFrame==hordeAccept && s_hkPrevCmdValid!=hordeAccept);
 }
 for(int stop=1;stop<=4;++stop){
  abortStage=stop;calls.clear();extraCalls.clear();UpdateDriving(.02f);assert(extraCalls.empty());
 }
 s_playerSession.driving=false;s_aiDriving=false;
 puts("PASS collision/pose/boat continuation aborts, crush short-circuit, rider scaling and six horde-tail gates");
 puts("PASS 256 ground-mode sequences, boat/plane routing and damage, 20 driving order/abort cases, native pointer refresh, frame mutation, camera and bailout propagation");
}
'''
cpp = WORK / 'coordinators.cpp'
if 'if (!UpdateDrivingActions(frame, controls)) return;' in source:
    boundaries = boundaries.replace(
        'void UpdateDrivingActions(const DrivingFrame& f,const VehicleStepControls& in){drivingContext(f);controls(in);note(16);}',
        'bool UpdateDrivingActions(DrivingFrame& f,const VehicleStepControls& in){drivingContext(f);controls(in);note(16);return abortStage!=6;}')
    checks = checks.replace(' puts("PASS 256',
        ' abortStage=6;calls.clear();UpdateDriving(.02f);assert((calls==std::vector<int>{11,12,13,14,15,16}));\n puts("PASS action-stage callback abort before rider/finish");\n puts("PASS 256')
if rider_abort:
    boundaries = boundaries.replace(
        'void PresentDrivingRider(const DrivingFrame& f,float accel){drivingContext(f);assert(accel==-3.5f);note(17);}',
        'bool PresentDrivingRider(DrivingFrame& f,float accel){drivingContext(f);assert(accel==-3.5f);note(17);return abortStage!=7;}')
    assert 'bool PresentDrivingRider(DrivingFrame&' in boundaries
    checks = checks.replace(
        ' puts("PASS 256',
        ' abortStage=7;calls.clear();UpdateDriving(.02f);assert((calls==std::vector<int>{11,12,13,14,15,16,17}));\n puts("PASS rider-stage callback abort before finish");\n puts("PASS 256')
cpp.write_text(prefix + frames + boundaries + extract('static bool VehicleStep(')
               + extract('static void UpdateDriving(float dt)') + checks)
modes = [] if '--native' in sys.argv else [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for name, args in modes:
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *args, str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

if '--native' in sys.argv:
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()

    for name, flags in [('win32', ['/O2']), ('win32_rtc', ['/Od', '/RTC1'])]:
        exe = WORK / (name + '.exe')
        bat = WORK / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                          '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                       + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=WORK, check=True)
        subprocess.run([str(exe)], check=True)

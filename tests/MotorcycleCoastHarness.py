"""Exercise the production coast boundary without pretending to simulate Havok."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
source = legacy_bank_schema((root / 'Drivables.cpp').read_text())
if len(sys.argv) == 3 and sys.argv[1] == '--baseline':
    source = subprocess.check_output(['git', 'show', sys.argv[2] + ':Drivables.cpp'], cwd=root, text=True)
start = source.index('\tbool UpdatePassiveVehiclePhysics(')
end = source.index('\n\tstatic void UpdateVehicleAudio(', start)
parked = legacy_bank_schema((root / 'drivables/ParkedVehicles.cpp').read_text())
guard_start = parked.index('\tvoid UpdateUnoccupiedCoast(float dt)')
guard_end = parked.index('\n\t\tfor (int i =', guard_start)
guard = parked[guard_start:guard_end] + '\n ++coastTicks;\n}\n'
handoff_start = parked.index('\t\t\tif (s_cfg.motorcycle && s_cfg.oneBody && !s_cfg.hoverBike)')
handoff_end = parked.index('\n\t\t\tLog("coast: began', handoff_start)
handoff = 'void Handoff(TESObjectREFR* veh){\n' + parked[handoff_start:handoff_end] + '\n}\n'
squash = lambda text: ''.join(text.split())
loop = squash(parked[parked.index('\tvoid UpdateUnoccupiedCoast(float dt)'):parked.index('\tvoid ClearUnoccupiedCoasts()')])
assert 'boolcapped=(slot.state.departingHeld+=dt)>=VehicleBailout::kDepartingRiderHoldSeconds;if(gone||capped||BicycleFall::Separated(' in loop, \
    'a departing rider holds the hull apart for at most the cap'
assert loop.index('slot.state.age+=dt;') < loop.index('if(!UpdatePassiveVehiclePhysics(veh,dt)){'), 'the coast clock runs while the proxy is missing'
assert 'slot.state.speed=linearSpeed;if(slot.bank.departingRiderID)continue;if(slot.state.rest.Advance(linearSpeed,angularSpeed,dt))FinishUnoccupiedCoastSlot(slot,"settled",true);' \
    'elseif(VehicleBailout::CoastTimedOut(slot.state.age,s_cfgGlobal.coastMaxSeconds,OneBody::IsHull(vehRefID),linearSpeed,s_cfg.takeControlSpeedMax))' \
    'FinishUnoccupiedCoastSlot(slot,"timeout",true);' in loop, 'a coast settles or times out, never while a rider is still held apart'
stub = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>
#include "dynamics/HavokBody.h"
#include "dynamics/DynamicsCore.h"
using UInt8=unsigned char;
struct Vec { float x=0,y=0,z=0; };
struct hkVector4 {
 float x,y,z,w;
 hkVector4(float x=0,float y=0,float z=0,float w=0):x(x),y(y),z(z),w(w){}
};
struct TESObjectREFR { unsigned refID=1; Vec position; };
struct PlayerCharacter { static PlayerCharacter* GetSingleton(){return nullptr;} };
struct DriveActions {};
struct Session {bool passiveMotion=true;} session,*s_cur=&session;
#include "drivables/Config.h"
using Drivables::Config;
using Drivables::UsesHoverBikeThrusters;
Config s_cfg=[] {Config c;c.motorcycle=1;c.oneBody=1;return c;}();
struct hkpRigidBody {
 struct {
  struct {struct {Vec translation;struct {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};} rotation;} transform;} motionState;
  unsigned type=2,sets=0;hkVector4 linVelocity,angVelocity;
  void SetAngularVelocity(hkVector4* v){angVelocity=*v;++sets;}
 } motion;
 unsigned wakes=0;void UpdateMotion(){++wakes;}
} body;
void* s_hkBody=&body;
DriveActions s_actions;
bool s_handbrake=false,available=true,console=false;
float s_speed=0,s_fvWX=1.3f,s_fvWY=0,s_fVertVel=0,s_hkTelem=0;
float s_wheelAng=0,s_rearWheelAng=0;
float s_bicycleLean=.3f,s_fWheelSupport[4]={1,1,1,1},s_hkSuspN[4]={752,752,752,752};
bool s_airborne=false,s_fWheelGnd[4]={true,true,true,true},s_fPhHit[4]={true,true,true,true};
int resets=0;void ResetParkedPoseChannels(TESObjectREFR*){++resets;}
constexpr float kGameUnitsPerHavok=1/.0699219f;
HavokBody::Frame s_hkFrame;
DrivingDynamics::State s_dynamics;
int steps=0,presents=0,poses=0,coastTicks=0,prep=0;
bool HkFramePrep(TESObjectREFR*,float){++prep;return available;}
bool HkActive(){return available;}
void UpdateHkRollover(float){}
namespace VehicleImpact {void FrameBegin(float){} void FramePresent(){++presents;}}
bool VehicleStep(TESObjectREFR*,PlayerCharacter*,float dt,float,float,float,bool,float){
 ++steps;s_fVertVel+=9.81f*dt;return true;
}
void HkPoseVehicle(TESObjectREFR*){++poses;}
using Drivables::IsMotorized;
enum {kRunOver_RagdollOnly,kRunOver_Damage};
void UpdateRunOver(TESObjectREFR*,float,int){}
void Log(const char*,...){}
UInt8* GetVehicleNode(TESObjectREFR*){return nullptr;}
struct SuspensionWheelVisualFrame {};
void PoseSuspensionWheels(UInt8*,const float*,SuspensionWheelVisualFrame&){}
struct InterfaceManager {
 unsigned currentMode=1,pipBoyMode=0;
 static InterfaceManager* GetSingleton();
} ui;
bool haveUI=true;
InterfaceManager* InterfaceManager::GetSingleton(){return haveUI?&ui:nullptr;}
bool ConsoleIsOpen(){return console;}
bool frozen=false;
#include "drivables/WorldClockPolicy.h"
//the frame clock's gates over this fixture's interface
namespace WorldClock {
 bool Held(){
  Drivables::WorldClockPolicy::Gates gates;
  gates.present=haveUI;
  gates.mode=ui.currentMode;gates.pipBoy=ui.pipBoyMode;gates.freeze=frozen;gates.secondsPassed=.01f;
  return Drivables::WorldClockPolicy::GatesHold(gates);
 }
}
'''
cases = r'''
int main(){
 TESObjectREFR vehicle;
 body.motion.linVelocity={1,2,3,0};body.motion.angVelocity={0,0,2,0};
 Handoff(&vehicle);
 assert(body.wakes==1 && body.motion.sets==1 && resets==1);
 assert(body.motion.angVelocity.x==.35f && body.motion.angVelocity.z==2);
 assert(body.motion.linVelocity.x==1 && body.motion.linVelocity.y==2 && body.motion.linVelocity.z==3);
 for(int w=0;w<4;++w)assert(!s_fWheelSupport[w]&&!s_hkSuspN[w]&&!s_fWheelGnd[w]&&!s_fPhHit[w]);
 body.motion.angVelocity={2,1,3,0};Handoff(&vehicle);
 assert(body.motion.sets==1 && body.motion.angVelocity.x==2);
 s_airborne=true;body.motion.angVelocity={0,0,2,0};Handoff(&vehicle);
 assert(body.motion.sets==1 && body.motion.angVelocity.x==0);s_airborne=false;
 int before=resets;s_cfg.motorcycle=false;Handoff(&vehicle);assert(resets==before);
 s_cfg.motorcycle=true;s_cfg.hoverBike=true;Handoff(&vehicle);assert(resets==before);
 s_cfg.hoverBike=false;
 for(int hz:{30,60,144})for(float vz:{-5.f,0.f,3.f}){
  steps=poses=presents=0;s_fVertVel=vz;
  s_dynamics.patch[0].wheelOmega=s_dynamics.patch[2].wheelOmega=20;
  //the engine deliberately supplies no motion between callbacks in this fixture
  for(int frame=0;frame<hz*3;++frame)assert(UpdatePassiveVehiclePhysics(&vehicle,1.f/hz));
  assert(steps==0 && s_fVertVel==vz && vehicle.position.z==0);
  assert(poses==hz*3 && presents==hz*3 && s_dynamics.patch[0].wheelOmega<1.01f);
 }
 s_cfg.motorcycle=false;assert(UpdatePassiveVehiclePhysics(&vehicle,.01f));assert(steps==1);
 s_cfg.motorcycle=true;s_cfg.hoverBike=true;
 for(int hz:{30,60,144})for(float vz:{-5.f,0.f,3.f}){
  s_fVertVel=vz;int oldPoses=poses;
  for(int frame=0;frame<hz*3;++frame)assert(UpdatePassiveVehiclePhysics(&vehicle,1.f/hz));
  assert(steps==1 && s_fVertVel==vz && poses==oldPoses+hz*3);
 }
 s_cfg.rotorcraftPresentation=1;UpdatePassiveVehiclePhysics(&vehicle,.01f);assert(steps==2);
 s_cfg.rotorcraftPresentation=0;
 s_cfg.hoverBike=false;s_cfg.oneBody=false;UpdatePassiveVehiclePhysics(&vehicle,.01f);assert(steps==3);
 s_cfg.oneBody=true;available=false;assert(!UpdatePassiveVehiclePhysics(&vehicle,.01f));assert(steps==3);
 available=true;s_cur->passiveMotion=false;assert(!UpdatePassiveVehiclePhysics(&vehicle,.01f));assert(steps==3);
 s_cur->passiveMotion=true;
 UpdateUnoccupiedCoast(.01f);assert(coastTicks==1);
 ui.currentMode=2;UpdateUnoccupiedCoast(.01f);assert(coastTicks==1);
 //the console is menu mode 3
 ui.currentMode=3;UpdateUnoccupiedCoast(.01f);assert(coastTicks==1);
 ui.currentMode=1;ui.pipBoyMode=2;UpdateUnoccupiedCoast(.01f);assert(coastTicks==1);
 //the pip-boy request and lower leave the world running, and the coast with it
 for(unsigned pip:{1u,4u,5u}){ui.pipBoyMode=pip;UpdateUnoccupiedCoast(.01f);}
 assert(coastTicks==4);
 ui.pipBoyMode=0;frozen=true;UpdateUnoccupiedCoast(.01f);assert(coastTicks==4);
 frozen=false;haveUI=false;UpdateUnoccupiedCoast(.01f);assert(coastTicks==4);
 haveUI=true;for(float dt:{0.f,-1.f,std::numeric_limits<float>::quiet_NaN()})UpdateUnoccupiedCoast(dt);
 assert(coastTicks==4);UpdateUnoccupiedCoast(.01f);assert(coastTicks==5);
 for(float yaw:{0.f,.7f,1.57f,3.f,4.8f})for(float side:{-1.f,1.f}){
  float c=cosf(yaw),s=sinf(yaw),m[9]={c,-s,0,s,c,0,0,0,1};
  float a[3]={-s*.7f,c*.7f,1.2f},out[3];
  assert(HavokBody::ReleaseMotorcycleBalance(m,a,side*.3f,out));
  assert(fabsf(out[0]*c+out[1]*s-side*.35f)<.00001f);
  assert(fabsf(-out[0]*s+out[1]*c-.7f)<.00001f && out[2]==a[2]);
  a[0]=c*side*2;a[1]=s*side*2;
  assert(!HavokBody::ReleaseMotorcycleBalance(m,a,side,out));
  m[8]=.4f;a[0]=a[1]=0;assert(!HavokBody::ReleaseMotorcycleBalance(m,a,side,out));
  m[8]=1;m[6]=.5f;assert(!HavokBody::ReleaseMotorcycleBalance(m,a,side,out));
  m[6]=0;a[0]=std::numeric_limits<float>::quiet_NaN();
  assert(!HavokBody::ReleaseMotorcycleBalance(m,a,side,out));
 }
 puts("PASS native motorcycle and hoverbike coast: no drive impulses, retained motion, departure roll, menu gate, other profiles");
}
'''
with tempfile.TemporaryDirectory(prefix='motorcycle-coast-') as directory:
    path = Path(directory)
    cpp = path / 'coast.cpp'
    cpp.write_text(stub + source[start:end] + guard + handoff + cases)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        exe = path / name
        subprocess.run(['g++', '-std=c++17', '-I', str(root), *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/BicycleStability.cpp").read_text()
source = source[source.index("namespace Drivables::BicycleStability"):]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "dynamics/BicyclePitch.h"
#include "dynamics/EasyRoads.h"
struct hkVector4 {float x,y,z,w; hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}};
struct hkpMotion {
 enum {kMotionType_Sphere=2,kMotionType_Box=3};
 int type=kMotionType_Sphere;
 struct {struct {struct {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};} rotation;} transform;} motionState;
 hkVector4 angVelocity{0,-2,0,0};
 int writes=0;
 void SetAngularVelocity(hkVector4* p){angVelocity=*p;++writes;}
};
struct hkpRigidBody {hkpMotion motion;};
struct {bool bicycle=true,motorcycle=false,rigidDeck=false,deckPropulsion=false;
 int handlingPreset=1;float dynamicsFrontDistance=43,dynamicsRearDistance=43,
 dynamicsHalfTrack=0,probeHalfWidth=35,travelF=14,travelR=14;} s_cfg;
struct Session {
 bool passiveMotion=false;
 struct {float wheelieTime=0;} cyclePresentation;
 struct {float fGndZ[4]={},fWheelSupport[4]={1,1,1,1};} springs;
} bank, *s_cur=&bank;
hkpRigidBody body;
hkpRigidBody* s_hkBody=&body;
struct Ref {struct {float z=0;} position;unsigned refID=1;} ref, *s_hkRef=&ref;
bool s_mountPhase=false,s_airborne=false,s_rollover=false;
float s_jumpGrace=0;
struct {bool active=false;} s_hkRollover;
bool s_landingGate=false;
namespace DrivingDynamics {constexpr int kHandlingSim=2;bool InClearAir(bool v){return v;}}
bool HkActive(){return s_hkBody!=nullptr;}
namespace TravelStop {bool valid=true;bool GroundNormal(float,float,float,float* out){
 out[0]=out[1]=0;out[2]=1;return valid;}}
namespace SupportRide {bool enabled=false;bool Enabled(){return enabled;}}
void Log(const char*,...){}
namespace EasyBikes {bool hold=false,active=false;bool Hold(){return hold;}bool Active(){return active;}int Preset(const decltype(s_cfg)& c){return c.handlingPreset;}}
'''
tests = r'''
int main(){
 using Drivables::BicycleStability::Update;
 {
  //easy roads: a bicycle leaning past the limit on level ground cannot lean further, coming back is free
  auto& cr=body.motion.motionState.transform.rotation.cr;
  float angle=EasyRoads::kLeanLimit+0.2f,c=std::cos(angle),s=std::sin(angle);
  cr[1][0]=0;cr[1][1]=c;cr[1][2]=s;cr[2][0]=0;cr[2][1]=-s;cr[2][2]=c;
  hkVector4 keep=body.motion.angVelocity;int writes=body.motion.writes;
  body.motion.angVelocity={3,0,0,0};EasyBikes::hold=true;Update(0.01f,false);
  float further=body.motion.angVelocity.x;
  body.motion.angVelocity={3,0,0,0};EasyBikes::hold=false;Update(0.01f,false);
  float loose=body.motion.angVelocity.x;
  body.motion.angVelocity={-3,0,0,0};EasyBikes::hold=true;Update(0.01f,false);
  float back=body.motion.angVelocity.x;
  body.motion.angVelocity={-3,0,0,0};EasyBikes::hold=false;Update(0.01f,false);
  assert(std::fabs(further)<1e-3f && loose>1 && back==body.motion.angVelocity.x && back<-1);
  //easy roads: a bicycle rolled 0.3 rad with no roll rate is turned back toward upright at the return rate
  c=std::cos(0.3f);s=std::sin(0.3f);cr[1][1]=c;cr[1][2]=s;cr[2][1]=-s;cr[2][2]=c;
  body.motion.angVelocity={0,0,0,0};EasyBikes::active=true;Update(0.01f,false);
  assert(std::fabs(body.motion.angVelocity.x+EasyRoads::kRollReturn*0.3f)<1e-3f);
  body.motion.angVelocity={0,0,0,0};EasyBikes::active=false;Update(0.01f,false);
  assert(std::fabs(body.motion.angVelocity.x)<1e-3f);
  cr[1][1]=1;cr[1][2]=0;cr[2][1]=0;cr[2][2]=1;body.motion.angVelocity=keep;body.motion.writes=writes;
 }
 Update(0.01f,false);assert(body.motion.writes==1 && body.motion.angVelocity.y>-2);
 for(bool* flag:{&s_cfg.motorcycle,&s_cfg.rigidDeck,&s_cfg.deckPropulsion,
  &s_cur->passiveMotion,&s_mountPhase,&s_airborne,&s_rollover,&s_hkRollover.active,
  &s_landingGate,&SupportRide::enabled}){
  int before=body.motion.writes;*flag=true;Update(0.01f,false);assert(body.motion.writes==before);*flag=false;
 }
 int before=body.motion.writes;
 s_cfg.bicycle=false;Update(0.01f,false);s_cfg.bicycle=true;
 s_cfg.handlingPreset=2;Update(0.01f,false);s_cfg.handlingPreset=1;
 s_jumpGrace=0.1f;Update(0.01f,false);s_jumpGrace=0;
 s_cur->cyclePresentation.wheelieTime=0.1f;Update(0.01f,false);s_cur->cyclePresentation.wheelieTime=0;
 s_hkBody=nullptr;Update(0.01f,false);s_hkBody=&body;
 s_hkRef=nullptr;Update(0.01f,false);s_hkRef=&ref;
 TravelStop::valid=false;Update(0.01f,false);TravelStop::valid=true;
 ref.position.z=150;Update(0.01f,false);ref.position.z=0;
 body.motion.type=5;Update(0.01f,false);body.motion.type=2;
 assert(body.motion.writes==before);
 body.motion.type=3;Update(0.01f,true);assert(body.motion.writes==before+1);
 puts("PASS: production bicycle gates exclude stunts, air, parked bikes, other rides and simulation handling");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / "test.cpp"
    path.write_text("#include <initializer_list>\n" + fixture + source + tests)
    binary = Path(temp) / "test"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root), str(path), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

"""Occupied mass, native inertia contract and bicycle ownership transitions."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
physics = (ROOT / "drivables/HavokPhysics.cpp").read_text()
parked = (ROOT / "drivables/ParkedVehicles.cpp").read_text()
core = (ROOT / "Drivables.cpp").read_text()
source = (ROOT / "src/BicycleMass.cpp").read_text()
source = source[source.index("namespace Drivables::BicycleMass"):]


def function(text, marker):
    start = text.index(marker)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


prep = function(physics, "bool HkFramePrep(")
assert prep.index("BicycleMass::Apply(") < prep.index("if (poseSeeded)")
assert re.search(r"BicycleMass::Apply\([^;]*!s_cur->passiveMotion", prep)
stop = function(physics, "void HkDespawnProxy(")
assert stop.index("BicycleMass::Release(") < stop.index("OneBody::ReleaseParked(")
coast = function(parked, "void BeginUnoccupiedCoast(")
assert coast.index("BicycleMass::Release(") < coast.index("HkReleaseDriverFilter(")
parameters = function(core, "DrivingDynamics::Parameters DynamicsParameters(")
assert re.search(r"BuildDynamicsParameters\(s_cfg,\s*!s_cur->passiveMotion\)", parameters)
project = (ROOT / "DrivablesNVSE.vcxproj").read_text()
assert 'ClCompile Include="src\\BicycleMass.cpp"' in project
assert 'ClInclude Include="src\\BicycleMass.h"' in project

fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include "src/BicycleMass.h"
#include "drivables/ProfileConfig.h"
#include "drivables/ConfigDocument.h"
struct alignas(16) hkMatrix3x4 {float cr[3][4];};
struct hkpMotion {
 enum {kMotionType_Sphere=2,kMotionType_Box=3};
 int type=kMotionType_Sphere;
 float bodyMassInv=1.f/30, inv[3]={.001f,.001f,.001f};
 float linear[4]={4,5,6,0},angular[4]={1,2,3,0},center[4]={0,0,5,0};
 unsigned reads=0,massWrites=0,inertiaWrites=0;
 //ida: c86480 writes only massinv, d1e390/d1e7b0 emit aligned diagonal matrices
 void SetBodyMass(float mass){bodyMassInv=1.f/mass;++massWrites;}
 void GetInertiaInvLocal(hkMatrix3x4* out){
  assert(reinterpret_cast<uintptr_t>(out)%16==0);
  std::memset(out,0,sizeof(*out));
  for(unsigned i=0;i<3;++i)out->cr[i][i]=inv[type==kMotionType_Sphere?0:i];
  ++reads;
 }
 //ida: d1e320 takes the smallest diagonal, d1e810 copies it without changing massinv
 void SetInertiaInvLocal(hkMatrix3x4* value){
  for(unsigned i=0;i<3;++i)inv[i]=type==kMotionType_Sphere
   ?std::min({value->cr[0][0],value->cr[1][1],value->cr[2][2]}):value->cr[i][i];
  ++inertiaWrites;
 }
};
struct hkpWorldObject {unsigned collisionType=1;};
class hkpRigidBody:public hkpWorldObject {public:hkpMotion motion;};
struct bhkWorldObject {hkpWorldObject* refObject=nullptr;};
struct bhkNiCollisionObject {bhkWorldObject* worldObj=nullptr;};
struct NiAVObject {bhkNiCollisionObject* m_collisionObject=nullptr;};
struct TESForm {bool reference=true;bool GetIsReference(){return reference;}};
class TESObjectREFR:public TESForm {public:NiAVObject* root=nullptr;NiAVObject* GetRefNiNode(){return root;}};
TESForm* live=nullptr;
TESForm* LookupForm(UInt32 id){return id==1?live:nullptr;}
unsigned logs=0;
void Log(const char*,...){++logs;}
#include "drivables/HavokBodyApi.h"
'''
resolver = "namespace Drivables {\n" + "\n".join(
    function(physics, marker) for marker in
    ("UInt8* HkResolveBody(", "UInt8* HkResolveBodyByID(")) + "\n}\n"
tests = r'''
void Near(float actual,float expected){assert(std::fabs(actual-expected)<=std::fabs(expected)*.0001f);}
void DriveProfile(){
 using namespace Drivables;
 using namespace DrivingDynamics;
 std::ifstream file("config/NewVegasDrivables.ini");assert(file);
 ConfigSource source;auto document=source.Read(file);Config global;document.ApplyGlobals(global);
 bool found=false;
 for(const auto& raw:document.rawVehicles){
  if(raw.section!="Vehicle3")continue;
  found=true;auto config=FinishLoadedProfile(raw.section.c_str(),document.AuthoredProfile(raw,global));
  auto p=BuildDynamicsParameters(config);Near(p.mass,110);
  State state;Reset(state,p);FrameInput input;
  input.dt=1.f/75;input.integrate=input.drivetrain=input.positivePowerAllowed=input.engineOn=true;
  input.throttle=input.driveDirection=1;
  for(int wheel=0;wheel<kPatchCount;++wheel){
   bool active=PatchActive(p,wheel);input.hit[wheel]=input.supported[wheel]=active;
   input.support[wheel]=active?1:0;input.surfaceFriction[wheel]=config.gripHard;input.freeRolling[wheel]=true;
  }
  for(unsigned frame=0;frame<4500;++frame){
   input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
   assert(StepFrame(state,p,input));
  }
  float speed=state.forward;assert(speed>config.topSpeed/70*.8f);
  input.throttle=0;input.brake=1;input.parkHold=true;
  unsigned frames=0;
  while(std::fabs(state.forward)>.05f && frames<750){
   input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
   assert(StepFrame(state,p,input));++frames;
  }
  assert(frames<750 && !state.nanCount && !state.negativeLoadCount && !state.capacityCount);
  printf("Vehicle3 occupied model: %.2f m/s after 60 s, braking %.2f s\n",speed,frames*input.dt);
 }
 assert(found);
}
int main(){
 using namespace Drivables;
 using namespace BicycleMass;
 Config config;config.bicycle=true;config.mass=30;
 for(int type:{hkpMotion::kMotionType_Sphere,hkpMotion::kMotionType_Box}){
  hkpRigidBody bike;auto& m=bike.motion;m.type=type;
  if(type==hkpMotion::kMotionType_Box){m.inv[1]=.002f;m.inv[2]=.004f;}
  auto original=m;
  for(unsigned cycle=0;cycle<500;++cycle){
   Apply(&bike,config,true,1);
   Near(1.f/m.bodyMassInv,110);
   Near(BuildDynamicsParameters(config).mass,110);
   for(unsigned axis=0;axis<3;++axis)Near(m.inv[axis],original.inv[axis]*30/110);
   unsigned writes=m.massWrites,reads=m.reads,records=logs;
   for(unsigned frame=0;frame<200;++frame)Apply(&bike,config,true,1);
   assert(m.massWrites==writes && m.reads==reads && logs==records);
   Apply(&bike,config,false,1);
   Near(1.f/m.bodyMassInv,30);Near(BuildDynamicsParameters(config,false).mass,30);
   for(unsigned axis=0;axis<3;++axis)Near(m.inv[axis],original.inv[axis]);
   assert(std::memcmp(m.linear,original.linear,sizeof(m.linear))==0);
   assert(std::memcmp(m.angular,original.angular,sizeof(m.angular))==0);
   assert(std::memcmp(m.center,original.center,sizeof(m.center))==0);
  }
  assert(m.massWrites==1000 && m.inertiaWrites==1000);
 }
 hkpRigidBody first,second;
 bhkWorldObject wrapper{&first};bhkNiCollisionObject collision{&wrapper};
 NiAVObject root{&collision};TESObjectREFR ref;ref.root=&root;live=&ref;
 Apply(&first,config,true,1);Release(1,config);Near(1.f/first.motion.bodyMassInv,30);
 Apply(&first,config,true,1);
 auto* replacement=new TESObjectREFR;replacement->root=&root;live=replacement;wrapper.refObject=&second;
 Apply(&second,config,true,1);Release(1,config);Near(1.f/second.motion.bodyMassInv,30);
 Near(1.f/first.motion.bodyMassInv,110);
 second.motion=hkpMotion();Apply(&second,config,true,1);Near(1.f/second.motion.bodyMassInv,110);
 replacement->root=nullptr;Release(1,config);Near(1.f/second.motion.bodyMassInv,110);
 replacement->root=&root;second.collisionType=2;Release(1,config);Near(1.f/second.motion.bodyMassInv,110);
 second.collisionType=1;replacement->reference=false;Release(1,config);Near(1.f/second.motion.bodyMassInv,110);
 delete replacement;live=nullptr;Release(1,config);Release(0,config);
 Apply(nullptr,config,true,1);
 for(int type:{1,4,5,6,7}){hkpRigidBody body;body.motion.type=type;Apply(&body,config,true,1);assert(!body.motion.massWrites);}
 for(float inverse:{0.f,-1.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
  hkpRigidBody body;body.motion.bodyMassInv=inverse;Apply(&body,config,true,1);assert(!body.motion.massWrites);
 }
 for(float invalid:{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
  hkpRigidBody body;body.motion.inv[0]=invalid;Apply(&body,config,true,1);assert(!body.motion.massWrites);
 }
 config.mass=std::numeric_limits<float>::infinity();
 hkpRigidBody invalid;Apply(&invalid,config,true,1);assert(!invalid.motion.massWrites);
 config.mass=5;hkpRigidBody light;Apply(&light,config,true,1);
 Near(1.f/light.motion.bodyMassInv,95);Near(BuildDynamicsParameters(config).mass,95);
 Apply(&light,config,false,1);Near(1.f/light.motion.bodyMassInv,15);
 config.mass=30;
 for(auto flag:{&Config::motorcycle,&Config::rigidDeck,&Config::deckPropulsion,&Config::hoverBike}){
  Config other=config;other.*flag=true;hkpRigidBody body;
  Apply(&body,other,true,1);assert(!body.motion.massWrites);
  Near(BuildDynamicsParameters(other).mass,BuildDynamicsParameters(other,false).mass);
 }
 config.bicycle=false;config.mass=1200;hkpRigidBody car;Apply(&car,config,true,1);
 assert(!car.motion.massWrites);Near(BuildDynamicsParameters(config).mass,1200);
 DriveProfile();
 puts("PASS: occupied/empty mass, inertia, remounts, repeated frames, body replacement, unload and excluded profiles");
}
'''
with tempfile.TemporaryDirectory(prefix="bicycle-mass-") as directory:
    path = Path(directory) / "test.cpp"
    path.write_text(fixture + resolver + source + tests)
    binary = Path(directory) / "test"
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(["g++", "-std=c++17", "-no-pie", *flags, "-I", str(ROOT),
                        "-include", "tests/msvc_compat.h", str(path),
                        "drivables/ProfileConfig.cpp", "drivables/ConfigKeys.cpp", "drivables/ConfigDocument.cpp", "-o", str(binary)],
                       cwd=ROOT, check=True)
        subprocess.run([str(binary)], check=True)

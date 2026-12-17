"""Exercise production wheel support and compare its calls with the confirmed baseline."""
from pathlib import Path
import argparse
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--sanitize", action="store_true")
args = parser.parse_args()


def without_includes(source):
    return "\n".join(line for line in source.splitlines() if not line.startswith("#include"))


def function(source, marker):
    start = source.index(marker)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


baseline = subprocess.check_output(
    ["git", "show", "0b5f95e7:drivables/SupportRide.cpp"], cwd=root, text=True
)
coarse_contact = subprocess.check_output(
    ["git", "show", "7941fa57:drivables/SupportRide.cpp"], cwd=root, text=True
)
current = (root / "drivables/SupportRide.cpp").read_text()
core = (root / "Drivables.cpp").read_text()
fixture = r'''
#include "drivables/Config.h"
#include "drivables/SupportRide.h"
#include "drivables/SupportEnergyDiagnostics.h"
#include "drivables/SupportDiagnostics.h"
#include "drivables/SuspensionSpringState.h"
#include "dynamics/HavokUnits.h"
#include "dynamics/HavokBody.h"
#include "dynamics/SupportFrameCore.h"
#include "dynamics/SupportSuspension.h"
#include "dynamics/RollingWheelContact.h"
#include "dynamics/TravelStopCore.h"
#include "dynamics/CompliantTravelStop.h"
#include "dynamics/CompliantSuspension.h"
#include "dynamics/CompliantTyre.h"
#include "dynamics/RoadHandling.h"
#include "dynamics/EasyRoads.h"
#include "drivables/HullStrikes.h"
#include "dynamics/MotorcycleRoadRecovery.h"
#include "dynamics/RestingSuspension.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/PatchContactInput.h"
#include <xmmintrin.h>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#define __declspec(x)
using LONG=long;
static void InterlockedExchange(volatile LONG* p,LONG v){*p=v;}
static void MemoryBarrier(){}
constexpr UInt32 kVtbl_hkpListShape=1,kVtbl_hkpConvexVerticesShape=2;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiAVObject {};
struct TESObjectREFR {unsigned refID=7;NiVector3 position;};
struct hkVector4 {float x=0,y=0,z=0,w=0;hkVector4()=default;hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}};
struct hkMatrix3x4 {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};};
static std::vector<float> events;
static std::vector<std::string> logs;
static unsigned probes=0,impulses=0,queries=0,setters=0,frame=1,hitMask=15;
static float compression[4]={},dt=.016f;
static float roadsideHeight=0, stepEdge=1e6f, stepHeight=0, surfaceGrade=0;
static bool reverseStep=false;
static void Record(float tag,const hkVector4& a,const hkVector4& b) {
 events.push_back(tag);for(float f:{a.x,a.y,a.z,a.w,b.x,b.y,b.z,b.w})events.push_back(f);
}
struct hkpMotion {
 enum {kMotionType_Sphere=2,kMotionType_Box=3};
 unsigned type=kMotionType_Box;
 float bodyMassInv=1.f/1200,invInertia=.000002f;
 hkVector4 linVelocity,angVelocity;
 struct {struct {hkMatrix3x4 rotation;hkVector4 translation;}transform;
  struct {hkVector4 centerOfMass1;}sweptTransform;}motionState;
 void GetProjectedPointVelocity(hkVector4* p,hkVector4* n,float* speed,float* inverse) {
  ++queries;Record(2,*p,*n);
  const auto& com=motionState.sweptTransform.centerOfMass1;
  __m128 r=_mm_sub_ps(_mm_loadu_ps(&p->x),_mm_loadu_ps(&com.x));
  __m128 normal=_mm_loadu_ps(&n->x);
  __m128 first=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xC9),_mm_shuffle_ps(r,r,0xD2));
  __m128 second=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xD2),_mm_shuffle_ps(r,r,0xC9));
  //0xd1e5ef forms n cross r; 0xd1ebef forms r cross n
  __m128 lever=type==kMotionType_Sphere?_mm_sub_ps(first,second):_mm_sub_ps(second,first);
  float angular[4],linear[4],squared[4];
  _mm_storeu_ps(angular,_mm_mul_ps(_mm_loadu_ps(&angVelocity.x),lever));
  _mm_storeu_ps(linear,_mm_mul_ps(_mm_loadu_ps(&linVelocity.x),normal));
  _mm_storeu_ps(squared,_mm_mul_ps(lever,lever));
  *speed=(angular[2]+(angular[1]+angular[0]))+(linear[2]+(linear[1]+linear[0]));
  *inverse=bodyMassInv+(squared[2]+(squared[1]+squared[0]))*invInertia;
 }
 void ApplyPointImpulse(hkVector4* impulse,hkVector4* point) {
  ++impulses;Record(3,*impulse,*point);
  linVelocity.x+=impulse->x*bodyMassInv;linVelocity.y+=impulse->y*bodyMassInv;linVelocity.z+=impulse->z*bodyMassInv;
  const auto& com=motionState.sweptTransform.centerOfMass1;
  float x=point->x-com.x,y=point->y-com.y,z=point->z-com.z;
  //both native point-impulse paths apply r cross impulse
  angVelocity.x+=(y*impulse->z-z*impulse->y)*invInertia;
  angVelocity.y+=(z*impulse->x-x*impulse->z)*invInertia;
  angVelocity.z+=(x*impulse->y-y*impulse->x)*invInertia;
 }
 void SetAngularVelocity(hkVector4* v) { ++setters;Record(5,*v,{});angVelocity=*v; }
 void GetInertiaInvWorld(hkMatrix3x4* out) {
  events.push_back(4);for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)out->cr[i][j]=i==j?invInertia:0;
 }
};
struct hkpWorld {hkVector4 gravity{0,0,-98.1f,0};};
struct hkpRigidBody {unsigned char prefix[0x10]{};void* shape=nullptr;hkpMotion motion;hkpWorld* pWorld=nullptr;};
static_assert(offsetof(hkpRigidBody,shape)==0x10);
static hkpRigidBody rigid,replacement;
static NiAVObject node;
static TESObjectREFR vehicle;
namespace Drivables {
 namespace SupportEnergyDiagnostics { Wheel captured[4]; void Observe(Part) {} void TraceWheel(const Wheel& w) {captured[w.index]=w;} }
 namespace LooseBodies { bool SeeThrough(UInt8*,TESObjectREFR*) { return false; } }
 Config s_cfg,s_cfgGlobal;
 namespace HullStrikes { bool Eligible(const Config& c) {return !c.bicycle&&!c.motorcycle;} }
 namespace EasyBikes { bool hold=false,active=false; bool Hold() {return hold;} bool Active() {return active;} UInt32 Preset(const Config& c) {return c.handlingPreset;} }
 namespace RideControls {enum class Action {Jump}; bool jump=false; bool Held(Action) {return jump;}}
 struct Session {bool flightAuthority=false,passiveMotion=false;struct {bool raised=false,stoppie=false,backHeld=false,leanBack=false,gestureArmed=false;}motorcyclePitch;struct {bool air=false;float remaining=0;}motorcycleLanding;struct {float speed=400;}planarMotion;};
 Session s_playerSession,otherSession;Session* s_cur=&s_playerSession;
 UInt8* s_hkBody=reinterpret_cast<UInt8*>(&rigid);
 NiAVObject* s_hkRoot=&node;
 bool active=true,s_hkImpulsedThisFrame=false,s_airborne=false,s_rollover=false;
 unsigned s_mountPhase=0;float s_jumpGrace=0;
 struct {bool active=false;}s_hkRollover;
 DrivingDynamics::LandingContactGate s_landingGate;
 float s_hkSuspN[4]={},s_hkImpScale=1,s_hkComX=0;
 constexpr float kGameUnitsPerHavok=HavokUnits::kGameUnitsPerPosition,kHavokPerGameVel=.0699219f;
 bool HkActive(){return active && s_hkBody;}
 UInt32 DrivablesFrame(){return frame;}
 UInt32 VehicleFilterInfo(TESObjectREFR* ref,UInt8 layer){assert(ref==&vehicle && layer==37);events.push_back(0);return layer;}
}
#include "drivables/SceneQueries.h"
namespace Drivables::SupportDiagnostics {
 void RecordRay(const SceneQueries::Context& context,const SceneQueries::RayRequest& request,const RaySample& sample) {
  assert(context.frame==frame && sample.vehicle==vehicle.refID && sample.wheel<4);
  assert(request.filterInfo==37 && std::isfinite(sample.fraction));
 }
}
namespace Drivables::SceneQueries {
 bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& out) {
  ++probes;assert(probes<=84);assert(context.driveBody==s_hkBody);
  const auto& transform=reinterpret_cast<hkpRigidBody*>(s_hkBody)->motion.motionState.transform;
  float along=0,across=0;
  for(unsigned i=0;i<3;++i) {
   float offset=(&request.from.x)[i]-(&transform.translation.x)[i]*kGameUnitsPerHavok;
   along+=offset*transform.rotation.cr[0][i];across+=offset*transform.rotation.cr[1][i];
  }
  unsigned w=(along>0?0:2)+(across<-.5f?1:0);
  Record(1,{request.from.x,request.from.y,request.from.z,0},{request.to.x,request.to.y,request.to.z,0});
  float travel=w<2?s_cfg.travelF:s_cfg.travelR;if(travel<3.5f)travel=3.5f;
  float radius=w<2?s_cfg.wheelRadF:s_cfg.wheelRadR;
  float above=travel+(radius>0?radius:0);
  float ground=compression[w]+(std::fabs(across)>20?roadsideHeight:0)
   +((reverseStep?along<=stepEdge:along>=stepEdge)?stepHeight:0)
   +surfaceGrade*(along-(w<2?121.422f:-121.422f));
  *out.fraction=(above-ground)/(above+travel+SupportFrameCore::kReleaseOvertravel);
  *out.actorRefID=0;*out.normal=context.up;*out.support=true;
  for(int i=0;i<3;++i) (&out.normal->x)[i]=( (&context.up.x)[i]-surfaceGrade*transform.rotation.cr[0][i])/std::sqrt(1+surfaceGrade*surfaceGrade);
  return (hitMask&(1u<<w))!=0;
 }
 bool ProbeSupportRay(const Context& context,const RayRequest& request,const RayOutputs& out) {
  return ProbeRay(context,request,out);
 }
}
static void Log(const char* fmt,...) {
 char buffer[1024];va_list args;va_start(args,fmt);std::vsnprintf(buffer,sizeof(buffer),fmt,args);va_end(args);logs.emplace_back(buffer);
}
'''
fixture += "\nnamespace Drivables {\n" + function(core, "float Remap(") + "\n}\n"
fixture += without_includes(baseline).replace("namespace Drivables::SupportRide", "namespace Drivables::BaselineSupport")
fixture += "\n" + without_includes(coarse_contact).replace("namespace Drivables::SupportRide", "namespace Drivables::CoarseSupport")
fixture += "\n" + without_includes(current)
checks = r'''
using namespace Drivables;
static void Prepare(unsigned motion,float pitch,float squash,unsigned mask) {
 rigid={};replacement={};s_hkBody=reinterpret_cast<UInt8*>(&rigid);s_hkRoot=&node;
 RideControls::jump=false;
 s_cur=&s_playerSession;s_playerSession={};active=true;s_hkImpulsedThisFrame=false;
 s_cfg={};s_cfg.handlingPreset=DrivingDynamics::kHandlingSim;s_cfg.supportRide=1;s_cfg.travelF=30;s_cfg.travelR=25;s_cfg.wheelRadF=32;s_cfg.wheelRadR=28;
 s_cfg.rideFrequencyHz=1.8f;s_cfg.rideDampingRatio=.3f;s_cfg.supportSteepTravel=0;
 rigid.motion.type=motion;rigid.motion.motionState.transform.translation={1000,2000,3000,0};
 rigid.motion.motionState.sweptTransform.centerOfMass1={1001,1999,3002,0};
 float c=std::cos(pitch),s=std::sin(pitch);
 rigid.motion.motionState.transform.rotation={{{c,0,-s,0},{0,1,0,0},{s,0,c,0}}};
 rigid.motion.linVelocity={12,-3,-18,0};rigid.motion.angVelocity={.3f,-.6f,.1f,0};
 frame=1;hitMask=mask;dt=.016f;roadsideHeight=0;stepEdge=1e6f;stepHeight=0;s_hkComX=0;
 for(unsigned w=0;w<4;++w){compression[w]=squash;s_hkSuspN[w]=0;}
 probes=impulses=queries=setters=0;events.clear();logs.clear();
 s_airborne=s_rollover=s_hkRollover.active=false;s_mountPhase=0;s_jumpGrace=0;s_landingGate={};
}
static void Step(bool baseline) {
 probes=0;
 if(baseline)BaselineSupport::Apply(&vehicle,dt,100,90,45);
 else SupportRide::Apply(&vehicle,dt,100,90,45);
 assert(probes==4);
}
static std::vector<float> Replay(bool baseline,unsigned motion,float pitch,float squash,unsigned mask) {
 Prepare(motion,pitch,squash,mask);
 if(baseline)BaselineSupport::Reset();else SupportRide::Reset();
 for(unsigned step=0;step<5;++step) {
  frame=step+1;dt=step==2?.033f:.016f;
  rigid.motion.linVelocity={};rigid.motion.angVelocity={};
  Step(baseline);
  for(float f:s_hkSuspN)events.push_back(f);
  events.push_back(s_hkImpulsedThisFrame);
  SuspensionSprings::State springs;
  float forward=0,left=0,yaw=0,velocity[3]={},angular[3]={};
  if(baseline){BaselineSupport::PublishEvidence(springs);BaselineSupport::SeedSolver(forward,left,yaw);
   events.push_back(BaselineSupport::TangentDrive(.1f,.2f,.03f,velocity,angular));}
  else{SupportRide::PublishEvidence(springs);SupportRide::SeedSolver(forward,left,yaw);
   events.push_back(SupportRide::TangentDrive(.1f,.2f,.03f,velocity,angular));}
  for(float f:springs.fWheelSupport)events.push_back(f);
  for(float f:{forward,left,yaw,velocity[0],velocity[1],velocity[2],angular[0],angular[1],angular[2]})events.push_back(f);

 }
 for(const auto& log:logs)assert(log.find("skid 0/0 peak 0@0/0")!=std::string::npos
  || log.find("hull contacts havok, wheel stops 4")!=std::string::npos);
 return events;
}
static void PrepareMotorcycle(unsigned motion,float pitch,float timestep,float comX=10.5f) {
 Prepare(motion,pitch,0,15);SupportRide::Reset();
 s_cfg.bicycle=s_cfg.motorcycle=1;s_cfg.travelF=10;s_cfg.travelR=7.5f;
 s_cfg.wheelRadF=s_cfg.wheelRadR=23.5f;s_cfg.rideDampingRatio=.65f;
 s_cfg.suspensionHalfTrackF=40;s_cfg.suspensionHalfTrackR=50;
 s_hkComX=comX;dt=timestep;
 rigid.motion.bodyMassInv=1.f/300;rigid.motion.invInertia=.000116f;
 rigid.motion.linVelocity={};rigid.motion.angVelocity={};
 const auto& t=rigid.motion.motionState.transform;
 for(unsigned i=0;i<3;++i)
  (&rigid.motion.motionState.sweptTransform.centerOfMass1.x)[i]=
   (&t.translation.x)[i]+t.rotation.cr[0][i]*comX/kGameUnitsPerHavok+t.rotation.cr[2][i]*6.3f;
}
static void MotorcycleStep() {
 probes=0;SupportRide::Apply(&vehicle,dt,71,50,35);assert(probes==18);
 assert(!SupportRide::s_state.wheel[1].valid && !SupportRide::s_state.wheel[3].valid);
 assert(s_hkSuspN[1]==0 && s_hkSuspN[3]==0);
}
static void CheckMotorcycle() {
 unsigned cases=0;
 for(unsigned motion:{2u,3u})for(float pitch:{0.f,.7f,1.5707963f,3.14159265f})
  for(float timestep:{1.f/30,1.f/60,1.f/144})for(float comX:{-5.f,0.f,10.5f,20.f}) {
   PrepareMotorcycle(motion,pitch,timestep,comX);MotorcycleStep();
   assert(impulses==2 && queries==2 && SupportRide::Engaged());
   const auto& t=rigid.motion.motionState.transform;
   const auto& state=SupportRide::s_state;
   assert(state.frame.mask==5);
   for(unsigned w:{0u,2u}) {
    float along=0,across=0;
    for(unsigned i=0;i<3;++i) {
     float offset=state.wheel[w].point[i]-(&t.translation.x)[i]*kGameUnitsPerHavok;
     along+=offset*t.rotation.cr[0][i];across+=offset*t.rotation.cr[1][i];
    }
    assert(std::fabs(along-(w==0?71.f:-50.f))<.01f && std::fabs(across)<.01f);
    assert(state.wheel[w].stopLoad==0);
   }
   const float mass=1.f/rigid.motion.bodyMassInv,weight=mass*9.81f;
   assert(std::fabs(s_hkSuspN[0]+s_hkSuspN[2]-weight)<.01f);
   float moment=s_hkSuspN[0]*(71-comX)-s_hkSuspN[2]*(50+comX);
   assert(std::fabs(moment)<weight*.0001f);
   assert(std::fabs(rigid.motion.angVelocity.x)<.00001f);
   assert(std::fabs(rigid.motion.angVelocity.y)<.0001f);
   assert(std::fabs(rigid.motion.angVelocity.z)<.00001f);
   SuspensionSprings::State springs;SupportRide::PublishEvidence(springs);
   for(float support:springs.fWheelSupport)assert(support==1);
   bool hit[4]={true,true,true,true};float unused[4]={};
   DrivingDynamics::PatchContactSetup setup;setup.bicycle=setup.motorcycle=true;
   setup.measuredSuspensionLoad=setup.measuredLoadAuthority=true;
   DrivingDynamics::FrameInput input;input.dt=dt;
   DrivingDynamics::PreparePatchContacts(input,setup,{hit,springs.fWheelGnd,
    springs.fWheelSupport,s_hkSuspN,unused,unused,unused,unused});
   assert(input.suspensionLoadAuthority && input.supported[0] && input.supported[2]);
   assert(!input.supported[1] && !input.supported[3]);
   assert(std::fabs(input.suspensionLoad[0]+input.suspensionLoad[2]-weight)<.01f);
   ++cases;
  }
 std::printf("PASS: %u motorcycle cases, two tyre contacts, full weight and pitch balance, tyre loads\n",cases);
 for(unsigned motion:{2u,3u}) {
  PrepareMotorcycle(motion,0,1.f/60);MotorcycleStep();const auto clearRoad=events;
  PrepareMotorcycle(motion,0,1.f/60);roadsideHeight=30;MotorcycleStep();
  assert(events==clearRoad);
  for(unsigned missing:{0u,2u}) {
   PrepareMotorcycle(motion,0,1.f/60);MotorcycleStep();
   hitMask&=~(1u<<missing);frame++;impulses=queries=0;MotorcycleStep();
   assert(impulses==1 && queries==1 && s_hkSuspN[missing]==0);
   assert(SupportRide::s_state.frame.mask==(missing==0?4u:1u));
   assert(!SupportRide::s_state.lead[missing].valid);
   SuspensionSprings::State springs;SupportRide::PublishEvidence(springs);
   for(unsigned w=0;w<4;++w)assert(springs.fWheelSupport[w]==((w&~1u)==missing?0:1));
   float support=0;for(float v:springs.fWheelSupport)support+=v*.25f;
   assert(support==.5f);
   hitMask=0;frame++;impulses=queries=0;MotorcycleStep();
   assert(!impulses && !queries && !SupportRide::Engaged());
   SupportRide::PublishEvidence(springs);for(float v:springs.fWheelSupport)assert(v==0);
  }
  PrepareMotorcycle(motion,0,1.f/60);compression[0]=10;compression[2]=7.5f;
  rigid.motion.linVelocity.z=-30;MotorcycleStep();
  assert(impulses>2 && queries==2);
  assert(SupportRide::s_state.wheel[0].stopLoad+SupportRide::s_state.wheel[2].stopLoad>0);
 }
 std::puts("PASS: roadside ridges cannot push nonexistent wheels; single-wheel release and landing stops");
 //a same-body profile edit must discard the old layout's damping and stop history
 Prepare(3,0,30,15);SupportRide::Reset();Step(false);
 s_cfg.bicycle=s_cfg.motorcycle=1;assert(!SupportRide::Engaged());frame++;MotorcycleStep();
 for(const auto& wheel:SupportRide::s_state.wheel)assert(std::isfinite(wheel.rate));
 for(unsigned w:{1u,3u})assert(!SupportRide::s_state.lead[w].valid);
 s_cfg.motorcycle=0;assert(!SupportRide::Engaged());frame++;MotorcycleStep();
 assert(SupportRide::s_state.recovery.remaining==0);
 for(const auto& wheel:SupportRide::s_state.wheel)assert(std::isfinite(wheel.rate));
 s_cfg.deckPropulsion=1;assert(!SupportRide::Engaged());frame++;Step(false);
 for(const auto& wheel:SupportRide::s_state.wheel)assert(std::isfinite(wheel.rate));
 Prepare(3,0,0,15);SupportRide::Reset();s_cfg.motorcycle=s_cfg.hoverBike=1;
 SupportRide::Apply(&vehicle,dt,71,50,35);
 assert(!probes && !impulses && !SupportRide::Enabled());
 std::puts("PASS: layout changes reset contact history; pedal cycles use single-track without motorcycle recovery, deck and hover profiles retain their path");
}
static void CheckRollingWheel() {
 for(unsigned motion:{2u,3u})for(float timestep:{1.f/30,1.f/60,1.f/144}) {
  PrepareMotorcycle(motion,0,timestep);
  stepEdge=80;stepHeight=8;MotorcycleStep();
  const auto& tyre=SupportRide::s_state.wheel[0];
  assert(tyre.valid && tyre.compression>5 && tyre.compression<8);
  assert(tyre.point[0]>rigid.motion.motionState.transform.translation.x*kGameUnitsPerHavok+80);
  assert(tyre.normal[0]<0 && tyre.normal[2]>0);
  assert(SupportRide::s_state.wheel[2].compression<.01f);
  //a ledge outside the tyre radius cannot load the suspension early.
  PrepareMotorcycle(motion,0,timestep);stepEdge=100;stepHeight=8;MotorcycleStep();
  assert(std::fabs(SupportRide::s_state.wheel[0].compression)<.01f);
  //the rear tyre remains supported while its centre passes off the ledge.
  PrepareMotorcycle(motion,0,timestep);stepEdge=-45;stepHeight=8;MotorcycleStep();
  assert(SupportRide::s_state.wheel[2].compression>6);
 }
 std::puts("PASS: production rolling tyre meets a ledge before its axle, radial edge force, no remote reach, trailing support at 30/60/144 fps");
}
static void CheckRollingCar() {
 for(unsigned motion:{2u,3u})for(float timestep:{1.f/30,1.f/60,1.f/144}) {
  auto prepare=[&](){Prepare(motion,0,0,15);SupportRide::Reset();
   s_cfg.rollingTyreSupport=1;s_cfg.travelF=s_cfg.travelR=10;
   s_cfg.wheelRadF=s_cfg.wheelRadR=26.39f;dt=timestep;
   rigid.motion.linVelocity={};rigid.motion.angVelocity={};};
  auto step=[&](){probes=0;SupportRide::Apply(&vehicle,dt,100,90,45);assert(probes==36);};
  prepare();stepEdge=110;stepHeight=8;step();
  assert(queries==4 && impulses==4 && SupportRide::s_state.frame.mask==15);
  for(unsigned w:{0u,1u}) {
   const auto& tyre=SupportRide::s_state.wheel[w];
   assert(tyre.valid && tyre.compression>5 && tyre.compression<8);
   assert(tyre.point[0]>rigid.motion.motionState.transform.translation.x*kGameUnitsPerHavok+110);
   assert(tyre.normal[0]<0 && tyre.normal[2]>0 && tyre.stopLoad==0);
  }
  for(unsigned w:{2u,3u})assert(std::fabs(SupportRide::s_state.wheel[w].compression)<.01f);
  prepare();stepEdge=140;stepHeight=8;step();
  for(const auto& tyre:SupportRide::s_state.wheel)assert(std::fabs(tyre.compression)<.01f);
  prepare();stepEdge=-85;stepHeight=8;step();
  for(unsigned w:{2u,3u})assert(SupportRide::s_state.wheel[w].compression>7);
  auto flat=[&](bool rolling){prepare();s_cfg.rollingTyreSupport=rolling;
   probes=0;SupportRide::Apply(&vehicle,dt,100,90,45);
   assert(probes==(rolling?36u:4u) && queries==4 && impulses==4);
   std::vector<float> forces;
   for(unsigned i=0;i<events.size();) {
    float tag=events[i++];unsigned size=(tag==1 || tag==2 || tag==3 || tag==5)?8:0;
    if(tag==2 || tag==3)forces.insert(forces.end(),events.begin()+i,events.begin()+i+size);
    i+=size;
   }
   return forces;};
  auto point=flat(false);assert(point==flat(true));
  assert(SupportRide::Engaged());s_cfg.rollingTyreSupport=0;
  assert(!SupportRide::Engaged());frame++;probes=0;Step(false);
  assert(!SupportRide::s_state.rollingTyres && SupportRide::Engaged());
  s_cfg.rollingTyreSupport=1;assert(!SupportRide::Engaged());frame++;step();
  for(const auto& tyre:SupportRide::s_state.wheel)assert(std::isfinite(tyre.rate));
 }
 std::puts("PASS: rolling car contact precedes axle arrival, four independent forces, flat-road parity, bounded reach, trailing support and mode reset at 30/60/144 Hz");
}

static void CheckCompliantCar() {
 hkpWorld world;
 for(unsigned motion:{2u,3u})for(float timestep:{1.f/30,1.f/60,1.f/120}) {
  auto prepare=[&](bool corrected,float squash,float speed){
   Prepare(motion,0,squash,15);SupportRide::Reset();dt=timestep;
   s_cfg.rollingTyreSupport=1;s_cfg.compliantSuspension=corrected;surfaceGrade=0;reverseStep=false;
   s_cfg.travelF=s_cfg.travelR=10;s_cfg.wheelRadF=s_cfg.wheelRadR=26.39f;
   s_cfg.springDroopF=s_cfg.springDroopR=s_cfg.wheelTravelDownF=s_cfg.wheelTravelDownR=2.5f;
   s_cfg.springCompressionF=s_cfg.wheelTravelUpF=4.75f;
   s_cfg.springCompressionR=s_cfg.wheelTravelUpR=4;
   s_cfg.wheelBumpStartF=4.25f;s_cfg.wheelBumpStartR=3.5f;
   s_cfg.rideFrequencyHz=2.3f;s_cfg.rideDampingRatio=.6f;
   world.gravity={0,0,-9.81f*HavokBody::kMetresToGame*HavokBody::kVelScale*s_hkImpScale,0};rigid.pWorld=&world;
   rigid.motion.bodyMassInv=1.f/1500;rigid.motion.invInertia=1.f/499697.21875f;
   rigid.motion.motionState.sweptTransform.centerOfMass1=rigid.motion.motionState.transform.translation;
   rigid.motion.motionState.sweptTransform.centerOfMass1.z+=43/kGameUnitsPerHavok;
   rigid.motion.linVelocity={0,0,-speed,0};rigid.motion.angVelocity={};
  };
  auto step=[&](){probes=0;SupportRide::Apply(&vehicle,dt,121.422f,121.422f,66.985f);assert(probes>=36 && probes<=84);};
  prepare(true,0,0);step();
  const float gravity=9.81f*HavokBody::kMetresToGame*HavokBody::kVelScale*s_hkImpScale;
  assert(std::fabs(rigid.motion.linVelocity.z-gravity*dt)<.003f);
  assert(std::fabs(rigid.motion.angVelocity.x)<.001f && std::fabs(rigid.motion.angVelocity.y)<.001f);
  assert(SupportRide::s_state.compliant && queries==4);
  //stored spring energy and native kinetic energy use the same displacement and impulse units.
  for(float speed:{40.f,80.f,120.f}) {
   prepare(true,8.7f,speed);step();float next=SupportEnergyDiagnostics::captured[0].after;
   assert(std::isfinite(next)); //tyre deformation allows body closure while the hub is cushioned
   for(unsigned w=0;w<4;++w)assert(s_hkSuspN[w]>=0 && std::isfinite(s_hkSuspN[w]));
  }

  for(float speed:{0.f,40.f,80.f}) {
   prepare(true,0,speed);
   compression[0]=3;compression[1]=5;compression[2]=8.7f;compression[3]=2;
   rigid.motion.angVelocity={.6f,-.8f,.1f,0};
   auto kinetic=[&](const hkVector4& v,const hkVector4& w){return .5*(v.x*v.x+v.y*v.y+v.z*v.z)/rigid.motion.bodyMassInv
    +.5*(w.x*w.x+w.y*w.y+w.z*w.z)/rigid.motion.invInertia;};
   double before=kinetic(rigid.motion.linVelocity,rigid.motion.angVelocity);step();
   hkVector4 velocity=rigid.motion.linVelocity;velocity.z-=gravity*dt;
   double after=kinetic(velocity,rigid.motion.angVelocity)+1500*gravity*velocity.z*dt;
   float omega=6.2831853f*2.3f;
   for(unsigned w=0;w<4;++w) {
    const auto& wheel=SupportRide::s_state.wheel[w];
    const auto& com=rigid.motion.motionState.sweptTransform.centerOfMass1;
    float rx=wheel.point[0]/kGameUnitsPerHavok-com.x,ry=wheel.point[1]/kGameUnitsPerHavok-com.y;
    float mass=RestingSuspension::CornerMass(1500,121.422f,121.422f,0,s_cfg.hkPitchTrim,w<2);
    float k=mass*omega*omega,bump=(w<2?4.25f:3.5f)/kGameUnitsPerHavok,stroke=.5f/kGameUnitsPerHavok;
    auto tyre=CompliantTyre::Prepare(s_cfg.wheelRadF/kGameUnitsPerHavok,mass*gravity,mass,dt);
    float kb=4*mass*gravity/stroke;
    auto potential=[&](float q,float deformation){
     float x=q+tyre.rest-deformation;
     float spring=std::fmax(0.f,x+gravity/(omega*omega)),buffer=std::fmax(0.f,x-bump);
     return .5*k*spring*spring+.5*kb*buffer*buffer+.5*tyre.stiffness*deformation*deformation;
    };
    float q=wheel.compression/kGameUnitsPerHavok;
    float initial=CompliantTyre::Equilibrium(q,bump,mass*gravity,k,kb,tyre);
    before+=potential(q,initial);
    float pointZ=velocity.z+rigid.motion.angVelocity.x*ry-rigid.motion.angVelocity.y*rx;
    after+=potential(q-pointZ*dt,wheel.tyreDeflection);
   }
   assert(after<=before*1.001+1);
  }
  //analytic circle against a sharp step; contact must not inherit the coarse ray staircase.
  float worstError=0,worstJump=0;
  for(bool reversed:{false,true})for(float height:{3.f,8.f,10.f}) {
   float previous=0;
   for(int tick=0;tick<=1000;++tick) {
    prepare(true,0,0);float radius=s_cfg.wheelRadF;
    float edge=radius*.8f*(1-float(tick)/1000);
    reverseStep=reversed;stepEdge=121.422f+(reversed?-edge:edge);stepHeight=height;step();
    const auto& wheel=SupportRide::s_state.wheel[0];
    float exact=std::fmax(0.f,height-radius+std::sqrt(radius*radius-edge*edge));
    float error=exact-wheel.compression;
    worstError=std::fmax(worstError,error);worstJump=std::fmax(worstJump,wheel.compression-previous);
    assert(error>=-.001f && error<.12f);
    assert(wheel.compression>=previous-.001f && wheel.compression-previous<.15f);
    if(exact>.2f && edge>radius*.01f) {
     assert(std::fabs(wheel.normal[0]+(reversed?-edge:edge)/radius)<.004f);
     assert(std::fabs(wheel.normal[2]-std::sqrt(1-edge*edge/(radius*radius)))<.006f);
    }
    previous=wheel.compression;
   }
  }
  std::printf("refined circle step motion %u dt %.5f: worst depth error %.5f, increment %.5f gu\n",motion,timestep,worstError,worstJump);
  for(float grade:{-.7f,-.4f,-.1f,0.f,.1f,.4f,.7f}) {
   prepare(true,0,0);surfaceGrade=grade;step();
   float length=std::sqrt(1+grade*grade),radius=s_cfg.wheelRadF;
   const auto& wheel=SupportRide::s_state.wheel[0];
   assert(std::fabs(wheel.compression-radius*(length-1))<.003f);
   assert(std::fabs(wheel.normal[0]+grade/length)<.002f && std::fabs(wheel.normal[2]-1/length)<.002f);
   if(grade==0)assert(probes==36);
  }
  if(std::fabs(timestep-1.f/60)<.00001f)for(float height:{3.f,8.f,10.f}) {
   float peakOld=0,peakNew=0;
   for(int tick=0;tick<=1000;++tick)for(bool coarse:{true,false}) {
    prepare(true,0,0);CoarseSupport::Reset();rigid.motion.linVelocity.x=180;
    stepEdge=121.422f+s_cfg.wheelRadF*.8f*(1-float(tick)/1000);stepHeight=height;
    probes=0;
    if(coarse)CoarseSupport::Apply(&vehicle,dt,121.422f,121.422f,66.985f);
    else SupportRide::Apply(&vehicle,dt,121.422f,121.422f,66.985f);
    float& peak=coarse?peakOld:peakNew;peak=std::fmax(peak,rigid.motion.linVelocity.z);
   }
   assert(peakNew<peakOld);
   std::printf("edge impulse replay motion %u height %.1f: peak native vz coarse %.5f refined %.5f\n",motion,height,peakOld,peakNew);
  }
  prepare(true,0,0);stepEdge=180;stepHeight=13;step();
  for(const auto& wheel:SupportRide::s_state.wheel)assert(std::fabs(wheel.compression)<.01f && wheel.stopLoad==0);
  prepare(true,0,40);stepEdge=132;stepHeight=8;step();
  assert(s_hkSuspN[0]>0 && SupportRide::s_state.wheel[0].tyreDeflection>0);
  for(unsigned w=0;w<4;++w) {
   const auto& wheel=SupportRide::s_state.wheel[w];
   float mass=RestingSuspension::CornerMass(1500,121.422f,121.422f,0,s_cfg.hkPitchTrim,w<2);
   float alignment=wheel.normal[2],weight=mass*gravity/alignment;
   auto tyre=CompliantTyre::Prepare(s_cfg.wheelRadF/kGameUnitsPerHavok,weight,mass,dt);
   float omega=6.2831853f*s_cfg.rideFrequencyHz;
   float k=mass*omega*omega/(alignment*alignment),bump=(w<2?4.25f:3.5f)*alignment/kGameUnitsPerHavok;
   float kb=4*mass*gravity/(.5f/kGameUnitsPerHavok)/(alignment*alignment);
   float previous=CompliantTyre::Equilibrium(wheel.compression*alignment/kGameUnitsPerHavok,bump,weight,k,kb,tyre);
   float force=tyre.stiffness*wheel.tyreDeflection+tyre.damping*(wheel.tyreDeflection-previous)/dt;
   assert(std::fabs(force/(gravity/9.81f)-s_hkSuspN[w])<.1f);
  }
  prepare(true,0,0);hitMask=0;step();assert(impulses==0 && queries==0);
  //a damping force cannot act through a tyre whose suspension cannot reach the road
  for(float gap:{2.6f,5.f,10.f,20.f,50.f})for(float velocity:{-80.f,0.f,80.f}) {
   prepare(true,-gap,velocity);step();
   assert(impulses==0 && queries==0 && !SupportRide::Engaged());
   SuspensionSprings::State evidence;SupportRide::PublishEvidence(evidence);
   for(unsigned c=0;c<4;++c) {
    assert(s_hkSuspN[c]==0 && evidence.fWheelSupport[c]==0 && !evidence.fWheelGnd[c]);
    assert(!SupportRide::s_state.wheel[c].previousValid && SupportRide::s_state.wheel[c].tyreDeflection<0);
   }
   assert(rigid.motion.linVelocity.z==-velocity);
  }
  prepare(true,-2.4f,40);step();assert(SupportRide::Engaged());
  for(float load:s_hkSuspN)assert(load>0);
  prepare(true,0,40);compression[1]=compression[2]=compression[3]=-12;step();
  assert(SupportRide::s_state.frame.mask==1 && queries==1);
  for(unsigned c=1;c<4;++c)assert(s_hkSuspN[c]==0);
  frame++;for(auto& q:compression)q=-20;probes=0;SupportRide::Apply(&vehicle,dt,121.422f,121.422f,66.985f);
  assert(!SupportRide::Engaged());for(float load:s_hkSuspN)assert(load==0);
  frame++;for(auto& q:compression)q=0;probes=0;SupportRide::Apply(&vehicle,dt,121.422f,121.422f,66.985f);
  assert(SupportRide::Engaged());for(float load:s_hkSuspN)assert(load>=0 && std::isfinite(load));
  prepare(true,0,0);s_cfg.springDroopF=10;step();assert(!SupportRide::s_state.compliant);
  prepare(true,0,0);s_cfg.springCompressionF=10;step();assert(!SupportRide::s_state.compliant);
  prepare(true,0,0);step();s_cfg.compliantSuspension=0;assert(!SupportRide::Engaged());
  frame++;step();assert(!SupportRide::s_state.compliant && SupportRide::Engaged());
 }
 std::puts("PASS: coupled car static weight, series tyre force balance and energy, refined edge geometry and reduced kick, bounded tyre reach, release, invalid geometry and mode changes at 30/60/120 Hz; sphere/box");
}

static void CheckCompressionBuffer() {
 for(unsigned motion:{2u,3u})for(float timestep:{1.f/30,1.f/60,1.f/144}) {
  PrepareMotorcycle(motion,0,timestep);s_cfg.springCompressionF=s_cfg.springCompressionR=6;
  compression[0]=compression[2]=3;rigid.motion.linVelocity.z=-10;MotorcycleStep();
  assert(SupportRide::s_state.wheel[0].stopLoad==0);
  PrepareMotorcycle(motion,0,timestep);s_cfg.springCompressionF=s_cfg.springCompressionR=6;
  s_cfg.wheelBumpStartF=s_cfg.wheelBumpStartR=2;
  compression[0]=compression[2]=3;rigid.motion.linVelocity.z=-10;MotorcycleStep();
  assert(SupportRide::s_state.wheel[0].stopLoad>0 && SupportRide::s_state.wheel[2].stopLoad>0);
  assert(SupportEnergyDiagnostics::captured[0].stopDamping>0);
  PrepareMotorcycle(motion,0,timestep);s_cfg.springCompressionF=s_cfg.springCompressionR=6;
  s_cfg.wheelBumpStartF=s_cfg.wheelBumpStartR=2;MotorcycleStep();
  assert(SupportRide::s_state.wheel[0].stopLoad==0 && SupportRide::s_state.wheel[2].stopLoad==0);
  PrepareMotorcycle(motion,0,timestep);s_cfg.springCompressionF=s_cfg.springCompressionR=6;
  s_cfg.wheelBumpStartF=s_cfg.wheelBumpStartR=2;
  compression[0]=-15;compression[2]=-12;MotorcycleStep();
  assert(SupportRide::s_state.wheel[0].valid && SupportRide::s_state.wheel[2].valid);
  auto car=[&](bool buffered){Prepare(motion,0,3,15);SupportRide::Reset();
   s_cfg.wheelBumpStartF=s_cfg.wheelBumpStartR=buffered?2:-1;
   Step(false);return events;};
  auto before=car(false);assert(before==car(true));
 }
 std::puts("PASS: opt-in motorcycle buffer absorbs compression before full travel, free at rest, car parity at 30/60/144 Hz");
}
static void CheckRoadHandling() {
 for(unsigned motion:{2u,3u}) {
  auto run=[&](unsigned preset,unsigned gate,float pitch=0.f) {
   Prepare(motion,pitch,32,15);SupportRide::Reset();s_cfg.handlingPreset=preset;
   switch(gate) {
    case 1:s_airborne=true;break;case 2:s_jumpGrace=.1f;break;
    case 3:s_mountPhase=1;break;case 4:s_rollover=true;break;
    case 5:s_hkRollover.active=true;break;case 6:s_cur->passiveMotion=true;break;
    case 7:s_landingGate.flight=s_landingGate.clearAir=true;break;
    case 8:s_cur->motorcyclePitch.raised=true;break;
    case 9:s_cur->motorcyclePitch.stoppie=true;break;
    case 10:s_cur->motorcyclePitch.backHeld=true;break;
   }
   Step(false);return events;
  };
  auto sim=run(DrivingDynamics::kHandlingSim,0);
  assert(setters==0);
  for(unsigned preset:{DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingArcade}) {
   auto road=run(preset,0);assert(road!=sim && setters==1);
   for(unsigned gate=1;gate<=10;++gate) {
    auto disabled=run(preset,gate);assert(disabled==sim && setters==0);
   }
   auto steepSim=run(DrivingDynamics::kHandlingSim,0,.7f);
   auto steep=run(preset,0,.7f);assert(steep==steepSim && setters==0);
   Prepare(motion,0,0,15);SupportRide::Reset();s_cfg.handlingPreset=preset;
   rigid.motion.linVelocity={};rigid.motion.angVelocity={};Step(false);
   auto rest=events;assert(setters==0);
   Prepare(motion,0,0,15);SupportRide::Reset();
   rigid.motion.linVelocity={};rigid.motion.angVelocity={};Step(false);
   assert(events==rest);
   Prepare(motion,0,0,3);SupportRide::Reset();s_cfg.handlingPreset=preset;
   Step(false);assert(setters==0);
  }
 }
 std::puts("PASS: production road assistance, ten lifecycle/stunt exclusions, steep-surface parity, unchanged rest and axle-support gate");
}
static void CheckMotorcycleRoadHandling() {
 for(unsigned motion:{2u,3u})for(unsigned preset:{DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingArcade}) {
  for(unsigned mask:{1u,4u,5u,0u}) {
   PrepareMotorcycle(motion,std::acos(.9f),1.f/60);s_cfg.handlingPreset=preset;hitMask=mask;
   compression[0]=-14;compression[2]=1.1f;rigid.motion.angVelocity={0,2,0,0};
   MotorcycleStep();
   assert(setters==(mask?1u:0u));
   if(mask) {
    assert(SupportRide::s_state.roadBlend>.8f && SupportRide::s_state.roadDamping>.8f);
    assert(SupportRide::s_state.roadPitchDelta<0);
    assert(logs.back().find("pitch-delta")!=std::string::npos);
   } else assert(SupportRide::s_state.roadBlend==0 && SupportRide::s_state.roadPitchDelta==0);
  }
  for(unsigned gate=0;gate<7;++gate) {
   PrepareMotorcycle(motion,0,1.f/60);s_cfg.handlingPreset=preset;hitMask=1;
   compression[0]=-5.9f;rigid.motion.angVelocity={0,2,0,0};
   switch(gate) {
    case 0:s_airborne=true;break;case 1:s_jumpGrace=.1f;break;
    case 2:s_cur->motorcyclePitch.raised=true;break;
    case 3:s_cur->motorcyclePitch.stoppie=true;break;
    case 4:s_cur->motorcyclePitch.backHeld=true;break;
    case 5:s_landingGate.flight=s_landingGate.clearAir=true;break;
    case 6:compression[0]=-21;break;
   }
   MotorcycleStep();assert(setters==0 && SupportRide::s_state.roadPitchDelta==0);
  }
  PrepareMotorcycle(motion,std::acos(.7f),1.f/60);s_cfg.handlingPreset=preset;
  rigid.motion.angVelocity={0,2,0,0};MotorcycleStep();assert(setters==0);
 }
 std::puts("PASS: motorcycle logged road face and single-tyre support engage; stunts, remote probes, air and steep track exclude assistance");
}
static void CheckLoadedRoadRecovery() {
 for(unsigned motion:{2u,3u})for(int fps:{30,60,144}) {
  PrepareMotorcycle(motion,0,1.f/fps);s_cfg.handlingPreset=DrivingDynamics::kHandlingBalanced;
  compression[0]=compression[2]=-1.5f;
  for(int f=0;f<fps;++f) {rigid.motion.linVelocity={};rigid.motion.angVelocity={};hitMask=f%3?5:0;++frame;MotorcycleStep();}
  assert(SupportRide::s_state.recovery.remaining>0);
  hitMask=0;s_airborne=true;rigid.motion.angVelocity={0,-6.02f,.4f,0};
  ++frame;MotorcycleStep();
  assert(SupportRide::s_state.recovery.catching);
  assert(rigid.motion.angVelocity.y>-6.02f && rigid.motion.angVelocity.z==.4f);
  assert(SupportRide::s_state.recoveryDelta>0);
  PrepareMotorcycle(motion,0,1.f/fps);s_cfg.handlingPreset=DrivingDynamics::kHandlingBalanced;
  compression[0]=compression[2]=-30;
  for(int f=0;f<fps;++f) {++frame;MotorcycleStep();}
  assert(SupportRide::s_state.recovery.remaining==0);
 }
 std::puts("PASS: extended loaded tyres and intermittent contact arm production recovery; sharp upright kick corrected, remote probes cannot arm");
}
static void CheckHopRecovery() {
 for(unsigned motion:{2u,3u})for(int fps:{30,60,144})for(unsigned preset:{DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingArcade}) {
  for(int gate=0;gate<10;++gate) {
   PrepareMotorcycle(motion,0,1.f/fps);s_cfg.handlingPreset=preset;
   //the fixture has no native gravity/integration; hold a stationary loaded body while arming
   for(int i=0;i<fps/4;++i) {rigid.motion.linVelocity={};rigid.motion.angVelocity={};++frame;MotorcycleStep();}
   assert(SupportRide::s_state.recovery.remaining>0);
   hitMask=0;s_airborne=true;rigid.motion.angVelocity={0,-2.65f,.4f,0};
   switch(gate) {
    case 1:s_cur->motorcyclePitch.leanBack=true;break;
    case 2:s_cur->motorcyclePitch.gestureArmed=true;break;
    case 3:s_cur->motorcyclePitch.backHeld=true;break;
    case 4:s_mountPhase=1;break;
    case 5:s_hkRollover.active=true;break;
    case 6:frame+=2;break;
    case 7:s_cfg.handlingPreset=DrivingDynamics::kHandlingSim;break;
    case 8:replacement=rigid;s_hkBody=reinterpret_cast<UInt8*>(&replacement);break;
    case 9:RideControls::jump=true;break;
   }
   ++frame;MotorcycleStep();
   if(gate) assert(SupportRide::s_state.recovery.remaining==0);
   else {
    assert(rigid.motion.angVelocity.y>-2.65f && rigid.motion.angVelocity.z==.4f);
    for(int i=0;i<fps/2;++i) {++frame;MotorcycleStep();}
    assert(SupportRide::s_state.recovery.remaining==0);
    assert(std::fabs(rigid.motion.angVelocity.y)<.55f);
   }
  }
  PrepareMotorcycle(motion,0,1.f/fps);s_cfg.handlingPreset=preset;hitMask=0;s_airborne=true;
  rigid.motion.angVelocity={0,-2.65f,0,0};++frame;MotorcycleStep();
  assert(setters==0);
 }
 std::puts("PASS: production hop tail at 30/60/144 fps, expiry, stunt cancellation, frame gaps, body replacement, airborne load and Sim exclusion");
}
static void CheckContactDamper() {
 for(unsigned motion:{2u,3u})for(bool bike:{false,true})for(float fps:{30.f,60.f,144.f}) {
  if(bike)PrepareMotorcycle(motion,0,1/fps);else {Prepare(motion,0,0,15);SupportRide::Reset();dt=1/fps;}
  const float scale=HavokBody::kMetresToGame*HavokBody::kVelScale*s_hkImpScale;
  auto step=[&](float vertical,float height) {
   for(float& value:compression)value=height;
   rigid.motion.linVelocity={80,0,vertical*scale,0};rigid.motion.angVelocity={};
   ++frame;if(bike)MotorcycleStep();else Step(false);
   for(const auto& wheel:SupportRide::s_state.wheel)
    if(wheel.valid)assert(std::fabs(wheel.rate+vertical)<.0001f);
  };
  step(-.3f,0);step(.3f,1); //rebound changes sign immediately, even as the probe compresses
  step(0,2);step(0,-2); //height discontinuities cannot create damper velocity
  hitMask=0;step(.3f,0);hitMask=bike?5:15;step(-.3f,0); //first contact needs no history
  replacement=rigid;s_hkBody=reinterpret_cast<UInt8*>(&replacement);
  replacement.motion.linVelocity={0,0,.3f*scale,0};replacement.motion.angVelocity={};
  ++frame;if(bike)MotorcycleStep();else Step(false);
  for(const auto& wheel:SupportRide::s_state.wheel)
   if(wheel.valid)assert(std::fabs(wheel.rate+.3f)<.0001f);
 }
 //known geometry: rotation about y moves a forward wheel down, independent of the sphere ABI bug
 float v[3]={0,0,0},a[3]={0,2,0},r[3]={3,0,-2},n[3]={0,0,1};
 assert(std::fabs(SupportSuspension::CompressionRate(v,a,r,n,1,10)-.6f)<1e-6f);
 //sloped ground: tangent motion has no damping; normal work equals negative c * rate squared
 n[0]=.6f;n[2]=.8f;a[1]=0;v[0]=8;v[2]=-6;
 assert(std::fabs(SupportSuspension::CompressionRate(v,a,r,n,.8f,10))<1e-6f);
 for(float speed:{-4.f,-.1f,0.f,.1f,4.f}) {
  v[0]=6*speed;v[2]=8*speed;
  float rate=SupportSuspension::CompressionRate(v,a,r,n,.8f,10);
  float normalForce=1200*rate/.8f;
  float power=normalForce*(v[0]*n[0]+v[2]*n[2])/10;
  assert(power<=0 && std::fabs(power+1200*rate*rate)<.02f);
 }
 std::puts("PASS: contact damper rebound, terrain steps, first contact, body replacement, 30/60/144 fps, cars/bikes, sphere/box, slope and dissipative work");
}
static void CheckCompliantStops() {
 for(unsigned motion:{2u,3u})for(bool bike:{false,true})
  for(unsigned preset:{DrivingDynamics::kHandlingSim,DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingArcade}) {
   if(bike)PrepareMotorcycle(motion,0,1.f/75);else {Prepare(motion,0,0,1);SupportRide::Reset();}
   s_cfg.handlingPreset=preset;hitMask=1;
   compression[0]=s_cfg.travelF+1;
   rigid.motion.linVelocity={0,0,-100,0};rigid.motion.angVelocity={};
   if(bike)MotorcycleStep();else Step(false);
   const auto& d=SupportEnergyDiagnostics::captured[0];
   assert(d.softness>0 && d.stiffness>0 && d.stopDamping>0 && d.impulse>0);
   assert(std::fabs(d.after-d.allowed-d.softness*d.impulse)<.002f);
   assert(d.after>d.allowed); //finite tyre deformation, rather than a rigid velocity projection
   assert(std::fabs(SupportRide::s_state.wheel[0].stopLoad-d.impulse/
    (dt*HavokBody::kMetresToGame*HavokBody::kVelScale*s_hkImpScale))<.1f);
   float total=SupportRide::s_state.wheel[0].springLoad+SupportRide::s_state.wheel[0].stopLoad;
   assert(std::fabs(s_hkSuspN[0]-total)<.1f);
  }
 std::puts("PASS: production compliant stop residual, car/bike sphere/box all presets, applied impulse publishes actual tyre load");
}
int main() {
 unsigned cases=0;
 for(unsigned motion:{2u,3u})for(float pitch:{0.f,.7f,1.5707963f,3.14159265f})
  for(float squash:{-75.f,-20.f,0.f})for(unsigned mask:{0u,1u,5u,15u}) {
   auto expected=Replay(true,motion,pitch,squash,mask);
   auto actual=Replay(false,motion,pitch,squash,mask);
   assert(actual==expected);++cases;
  }
 std::printf("PASS: %u five-frame stationary Sim baseline comparisons preserve call order and values\n",cases);
 for(unsigned motion:{2u,3u}) {
  hkpMotion native;native.type=motion;native.angVelocity={0,0,1,0};
  native.motionState.sweptTransform.centerOfMass1={9000,16000,-20,0};
  hkVector4 point(9010,16000,-20,0),normal(0,1,0,0);float speed,inverse;
  native.GetProjectedPointVelocity(&point,&normal,&speed,&inverse);
  assert(speed==(motion==2?-10:10));native.ApplyPointImpulse(&normal,&point);assert(native.angVelocity.z>1);
  Prepare(motion,0,0,15);SupportRide::Reset();rigid.motion.linVelocity={};rigid.motion.angVelocity={};
  rigid.shape=reinterpret_cast<void*>(1);Step(false);
  assert(impulses==4 && queries==4 && s_hkImpulsedThisFrame && SupportRide::Engaged());
  for(unsigned w=0;w<4;++w)assert(SupportRide::s_state.wheel[w].springLoad>0 && !SupportRide::s_state.wheel[w].stopLoad);
  Prepare(motion,0,30,15);SupportRide::Reset();Step(false);
  float stop=0;for(const auto& wheel:SupportRide::s_state.wheel)stop+=wheel.stopLoad;
  assert(stop>0 && impulses>4 && queries==4);
 }
 std::puts("PASS: sphere/box native sign contract, four springs and wheel stops, no hull shape access");
 Prepare(3,0,30,15);SupportRide::Reset();Step(false);
 hitMask=0;frame++;impulses=queries=0;s_hkImpulsedThisFrame=false;Step(false);
 assert(!SupportRide::Engaged() && !impulses && !queries && !s_hkImpulsedThisFrame);
 for(float load:s_hkSuspN)assert(load==0);
 for(const auto& lead:SupportRide::s_state.lead)assert(!lead.valid);
 SuspensionSprings::State springs;SupportRide::PublishEvidence(springs);
 for(float support:springs.fWheelSupport)assert(support==0);
 for(unsigned mode=0;mode<7;++mode) {
  Prepare(3,0,30,15);SupportRide::Reset();Step(false);probes=impulses=queries=0;
  TESObjectREFR* ref=&vehicle;
  switch(mode){case 0:ref=nullptr;break;case 1:active=false;break;case 2:dt=0;break;
   case 3:dt=std::numeric_limits<float>::quiet_NaN();break;case 4:rigid.motion.type=5;break;
   case 5:rigid.motion.bodyMassInv=0;break;case 6:s_cur=&otherSession;break;}
  SupportRide::Apply(ref,dt,100,90,45);
  assert(!probes && !impulses && !queries && !SupportRide::Engaged());
  for(float load:s_hkSuspN)assert(load==0);
  for(const auto& lead:SupportRide::s_state.lead)assert(!lead.valid);
 }
 Prepare(3,0,30,15);SupportRide::Reset();Step(false);
 replacement=rigid;replacement.shape=reinterpret_cast<void*>(1);
 s_hkBody=reinterpret_cast<UInt8*>(&replacement);frame++;Step(false);
 assert(SupportRide::s_state.body==(UInt32)s_hkBody && SupportRide::Engaged());
 for(const auto& wheel:SupportRide::s_state.wheel)assert(std::isfinite(wheel.rate));
 SupportRide::Reset();assert(!SupportRide::Engaged() && !SupportRide::s_state.body);
 for(const auto& wheel:SupportRide::s_state.wheel)assert(!wheel.previousValid);
 std::puts("PASS: misses leave belly support to havok, release gates, body replacement and reset");
 CheckMotorcycle();
 CheckRollingWheel();
 CheckRollingCar();
 CheckCompliantCar();
 CheckCompressionBuffer();
 CheckRoadHandling();
 CheckMotorcycleRoadHandling();
 CheckHopRecovery();
 CheckLoadedRoadRecovery();
 CheckContactDamper();
 CheckCompliantStops();
 {
  Prepare(3,0,30,15);SupportRide::Reset();Step(false);
  assert(SupportRide::Engaged() && SupportRide::EasyLevel(&rigid)==0);
  s_cfgGlobal.easyRoads=true;frame++;Step(false);
  assert(SupportRide::EasyLevel(&rigid)==1 && SupportRide::EasyLevel(&replacement)==0);
  s_airborne=true;frame++;Step(false);assert(SupportRide::EasyLevel(&rigid)==0);
  s_airborne=false;s_cfgGlobal.easyRoads=false;
 }
}
'''

with TemporaryDirectory(prefix="support-ride-handover-") as directory:
    path = Path(directory)
    source = path / "test.cpp"
    source.write_text(fixture + checks)
    executable = path / "test"
    flags = ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else ["-O2"]
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags,
                    "-I", str(root), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)

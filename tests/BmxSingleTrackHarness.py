"""Exercise production single-track BMX support, rolling-tyre contact and guarded balance across skatepark and road scenarios."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]


def without_includes(source):
    return "\n".join(line for line in source.splitlines() if not line.startswith("#include"))


def function_body(source, marker):
    start = source.index(marker)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def load_ini_profiles(ini_path, sections):
    profiles = {s: {} for s in sections}
    current = None
    for raw in ini_path.read_text(errors="replace").splitlines():
        line = raw.strip()
        if not line or line.startswith(";"):
            continue
        m = re.match(r"^\[(Vehicle\d+)\]$", line)
        if m:
            current = m.group(1) if m.group(1) in profiles else None
            continue
        if current and "=" in line:
            k, v = line.split("=", 1)
            profiles[current][k.strip()] = v.strip()
    return profiles


def emit_profile_struct(name, kv):
    def f(key, default=0.0):
        return float(kv.get(key, default))

    def u(key, default=0):
        return int(float(kv.get(key, default)))

    return (
        f'{{"{name}", {u("bSupportRide")}, {u("bBicycle")}, {u("bMotorcycle")}, '
        f'{u("bDeckPropulsion")}, {u("bHoverBike")}, {u("bRollingTyreSupport")}, '
        f'{u("bCompliantSuspension")}, {f("fMass", 30):.4f}f, '
        f'{f("fDynamicsFrontDistance", 37.772):.5f}f, {f("fDynamicsRearDistance", 37.772):.5f}f, '
        f'{f("fProbeHalfWidth", 35):.4f}f, {f("springTravelF", 14):.4f}f, {f("springTravelR", 14):.4f}f, '
        f'{f("wheelRadiusUnitF", 22.51):.5f}f, {f("wheelRadiusUnitR", 22.51):.5f}f, '
        f'{f("springCompressionF", 0):.4f}f, {f("springCompressionR", 0):.4f}f, '
        f'{f("wheelBumpStartF", -1):.4f}f, {f("wheelBumpStartR", -1):.4f}f, '
        f'{f("fRideFrequencyHz", 0):.4f}f, {f("fRideDampingRatio", 0.32):.4f}f}}'
    )


sections = ["Vehicle3", "Vehicle4", "Vehicle6", "Vehicle8", "Vehicle12", "Vehicle52", "Vehicle53", "Vehicle63"]
profiles = load_ini_profiles(root / "config/NewVegasDrivables.ini", sections)
profile_rows = ",\n ".join(emit_profile_struct(s, profiles[s]) for s in sections)

support_src = (root / "drivables/SupportRide.cpp").read_text()
physics_src = (root / "drivables/HavokPhysics.cpp").read_text()
core_src = (root / "Drivables.cpp").read_text()
balance_src = function_body(physics_src, "static void HkBalanceMotorcycle(float dt)")

source = r'''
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
#include "dynamics/DeckSlope.h"
#include <xmmintrin.h>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>
#define __declspec(x)
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiAVObject {};
struct TESObjectREFR {unsigned refID=0x2A030F05;NiVector3 position;};
struct hkVector4 {float x=0,y=0,z=0,w=0;hkVector4()=default;hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}};
struct hkMatrix3x4 {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};};
static unsigned probes=0,impulses=0,setters=0,frame=1;
struct hkpMotion {
 enum {kMotionType_Sphere=2,kMotionType_Box=3};
 unsigned type=kMotionType_Box;
 float bodyMassInv=1.f/110.f,invInertia=.0003f;
 hkVector4 linVelocity,angVelocity;
 struct {struct {hkMatrix3x4 rotation;hkVector4 translation;}transform;
  struct {hkVector4 centerOfMass1;}sweptTransform;}motionState;
 void GetProjectedPointVelocity(hkVector4* p,hkVector4* n,float* speed,float* inverse) {
  const auto& com=motionState.sweptTransform.centerOfMass1;
  __m128 r=_mm_sub_ps(_mm_loadu_ps(&p->x),_mm_loadu_ps(&com.x));
  __m128 normal=_mm_loadu_ps(&n->x);
  __m128 first=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xC9),_mm_shuffle_ps(r,r,0xD2));
  __m128 second=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xD2),_mm_shuffle_ps(r,r,0xC9));
  __m128 lever=type==kMotionType_Sphere?_mm_sub_ps(first,second):_mm_sub_ps(second,first);
  float angular[4],linear[4],squared[4];
  _mm_storeu_ps(angular,_mm_mul_ps(_mm_loadu_ps(&angVelocity.x),lever));
  _mm_storeu_ps(linear,_mm_mul_ps(_mm_loadu_ps(&linVelocity.x),normal));
  _mm_storeu_ps(squared,_mm_mul_ps(lever,lever));
  *speed=(angular[2]+(angular[1]+angular[0]))+(linear[2]+(linear[1]+linear[0]));
  *inverse=bodyMassInv+(squared[2]+(squared[1]+squared[0]))*invInertia;
 }
 void ApplyPointImpulse(hkVector4* impulse,hkVector4* point) {
  ++impulses;
  linVelocity.x+=impulse->x*bodyMassInv;linVelocity.y+=impulse->y*bodyMassInv;linVelocity.z+=impulse->z*bodyMassInv;
  const auto& com=motionState.sweptTransform.centerOfMass1;
  float x=point->x-com.x,y=point->y-com.y,z=point->z-com.z;
  angVelocity.x+=(y*impulse->z-z*impulse->y)*invInertia;
  angVelocity.y+=(z*impulse->x-x*impulse->z)*invInertia;
  angVelocity.z+=(x*impulse->y-y*impulse->x)*invInertia;
 }
 void SetAngularVelocity(hkVector4* v) { ++setters;angVelocity=*v; }
 void GetInertiaInvWorld(hkMatrix3x4* out) {
  for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)out->cr[i][j]=i==j?invInertia:0;
 }
};
struct hkpWorld {hkVector4 gravity{0,0,-98.1f,0};};
struct hkpRigidBody {unsigned char prefix[0x10]{};void* shape=nullptr;hkpMotion motion;hkpWorld* pWorld=nullptr;};
static hkpRigidBody rigid;
static NiAVObject node;
static TESObjectREFR vehicle;
namespace Drivables {
 namespace SupportEnergyDiagnostics { void Observe(Part) {} void TraceWheel(const Wheel&) {} }
 namespace LooseBodies { bool SeeThrough(UInt8*,TESObjectREFR*) { return false; } }
 Config s_cfg,s_cfgGlobal;
 namespace HullStrikes { bool Eligible(const Config& c) {return !c.bicycle&&!c.motorcycle;} }
 namespace EasyBikes { bool hold=false,active=false; bool Hold() {return hold;} bool Active() {return active;} UInt32 Preset(const Config& c) {return c.handlingPreset;} }
 namespace RideControls {enum class Action {Jump}; bool jump=false; bool Held(Action) {return jump;}}
 struct Session {
  bool flightAuthority=false,passiveMotion=false;
  struct {bool raised=false,stoppie=false,backHeld=false,leanBack=false,gestureArmed=false;}motorcyclePitch;struct {bool air=false;float remaining=0;}motorcycleLanding;
  struct {float speed=400;}planarMotion;
  SuspensionSprings::State springs;
 };
 Session s_playerSession;Session* s_cur=&s_playerSession;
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
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8 layer){return layer;}
 namespace DeckSlopeRuntime {
  bool forcedAirHeld=false,useProductionAirHeld=true,turning=false;
  bool AirHeld() {
   if(!useProductionAirHeld) return forcedAirHeld;
   bool turnsRound=s_cfg.deckPropulsion || (s_cfg.supportRide && s_cfg.bicycle && !s_cfg.motorcycle);
   return s_cur==&s_playerSession && turnsRound && !s_cfg.deckPropulsion && SupportRide::Clear();
  }
  bool Turning() { return turning; }
 }
}
#include "drivables/SceneQueries.h"
namespace Drivables::SupportDiagnostics {
 void RecordRay(const SceneQueries::Context&,const SceneQueries::RayRequest&,const RaySample&) {}
}
struct RayHit { bool hit=false; float fraction=1; NiVector3 normal{0,0,1}; };
static std::function<RayHit(const NiVector3&, const NiVector3&)> g_worldRay;
namespace Drivables::SceneQueries {
 bool ProbeSupportRay(const Context&,const RayRequest& request,const RayOutputs& out) {
  ++probes;
  RayHit h=g_worldRay(request.from,request.to);
  *out.actorRefID=0;
  *out.fraction=h.fraction;
  *out.normal=h.normal;
  *out.support=h.hit;
  return h.hit;
 }
}
static void Log(const char*,...) {}
'''
source += "\nnamespace Drivables {\n" + function_body(core_src, "float Remap(") + "\n}\n"
source += "\n" + without_includes(support_src)
source += "\nnamespace Drivables {\n" + balance_src + "\n}\n"

source += f"""
struct ProfileSpec {{
 const char* name;
 unsigned supportRide, bicycle, motorcycle, deckPropulsion, hoverBike, rollingTyreSupport, compliantSuspension;
 float mass, front, rear, half, travelF, travelR, radF, radR, compF, compR, bumpF, bumpR, freq, damp;
}};
static const ProfileSpec kProfiles[] = {{
 {profile_rows}
}};
"""

source += r'''
using namespace Drivables;
static const ProfileSpec& FindProfile(const char* name) {
 for(const auto& p:kProfiles) if(std::strcmp(p.name,name)==0) return p;
 assert(false); return kProfiles[0];
}
static void LoadProfile(const ProfileSpec& p,unsigned preset) {
 s_cfg={};
 s_cfg.handlingPreset=preset;
 s_cfg.supportRide=p.supportRide;
 s_cfg.bicycle=p.bicycle;
 s_cfg.motorcycle=p.motorcycle;
 s_cfg.deckPropulsion=p.deckPropulsion;
 s_cfg.hoverBike=p.hoverBike;
 s_cfg.rollingTyreSupport=p.rollingTyreSupport;
 s_cfg.compliantSuspension=p.compliantSuspension;
 s_cfg.travelF=p.travelF;s_cfg.travelR=p.travelR;
 s_cfg.wheelRadF=p.radF;s_cfg.wheelRadR=p.radR;
 s_cfg.springCompressionF=p.compF;s_cfg.springCompressionR=p.compR;
 s_cfg.wheelBumpStartF=p.bumpF;s_cfg.wheelBumpStartR=p.bumpR;
 s_cfg.rideFrequencyHz=p.freq;s_cfg.rideDampingRatio=p.damp;
 s_cfg.probeHalfWidth=p.half;
}
static void SetRotation(float yaw,float pitch,float roll) {
 //R = Rz(yaw) * Ry(pitch) * Rx(roll)
 float cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch),cr=std::cos(roll),sr=std::sin(roll);
 float r00=cy*cp, r01=cy*sp*sr-sy*cr, r02=cy*sp*cr+sy*sr;
 float r10=sy*cp, r11=sy*sp*sr+cy*cr, r12=sy*sp*cr-cy*sr;
 float r20=-sp,   r21=cp*sr,          r22=cp*cr;
 rigid.motion.motionState.transform.rotation={{{r00,r10,r20,0},{r01,r11,r21,0},{r02,r12,r22,0}}};
}
static void SetWorldPos(float x,float y,float z) {
 rigid.motion.motionState.transform.translation={x/kGameUnitsPerHavok,y/kGameUnitsPerHavok,z/kGameUnitsPerHavok,0};
 const auto& t=rigid.motion.motionState.transform;
 for(unsigned i=0;i<3;++i)
  (&rigid.motion.motionState.sweptTransform.centerOfMass1.x)[i]=
   (&t.translation.x)[i]+t.rotation.cr[2][i]*(36.f/kGameUnitsPerHavok);
}
static void ResetBike(const ProfileSpec& p,unsigned preset,float x,float y,float z,float yaw,float pitch,float roll) {
 LoadProfile(p,preset);
 rigid={};rigid.motion.type=hkpMotion::kMotionType_Box;
 rigid.motion.bodyMassInv=1.f/(p.mass+80.f);rigid.motion.invInertia=.0003f;
 SetRotation(yaw,pitch,roll);SetWorldPos(x,y,z);
 s_hkBody=reinterpret_cast<UInt8*>(&rigid);s_hkRoot=&node;s_cur=&s_playerSession;s_playerSession={};
 s_airborne=s_rollover=s_hkRollover.active=false;s_mountPhase=0;s_jumpGrace=0;s_landingGate={};
 DeckSlopeRuntime::useProductionAirHeld=true;DeckSlopeRuntime::forcedAirHeld=false;DeckSlopeRuntime::turning=false;
 for(float& n:s_hkSuspN) n=0;
 SupportRide::Reset();probes=impulses=setters=0;frame=1;
}
static RayHit IntersectPlane(const NiVector3& from,const NiVector3& to,const float p0[3],const float n[3]) {
 float d[3]={to.x-from.x,to.y-from.y,to.z-from.z};
 float denom=d[0]*n[0]+d[1]*n[1]+d[2]*n[2];
 if(std::fabs(denom)<1e-6f) return {};
 float t=((p0[0]-from.x)*n[0]+(p0[1]-from.y)*n[1]+(p0[2]-from.z)*n[2])/denom;
 if(t<0 || t>1) return {};
 return {true,t,{n[0],n[1],n[2]}};
}
static RayHit Closest(const RayHit& a,const RayHit& b) {
 if(!a.hit) return b;
 if(!b.hit) return a;
 return a.fraction<=b.fraction?a:b;
}

//1. Config gate for all eight cycle and deck profiles
static void CheckEightProfileConfigGate() {
 for(const auto& p:kProfiles) {
  ResetBike(p,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
  bool isMoto=!std::strcmp(p.name,"Vehicle4")||!std::strcmp(p.name,"Vehicle52")||!std::strcmp(p.name,"Vehicle53");
  bool isBmx=!std::strcmp(p.name,"Vehicle63");
  bool isDeck=!std::strcmp(p.name,"Vehicle6");
  assert(SupportRide::Enabled()==(isMoto||isBmx||isDeck));
  assert(SupportRide::SingleTrack()==(isMoto||isBmx));
 }
 //confirm skateboard is specifically excluded by deckPropulsion and runs 4 probes
 const auto& deck=FindProfile("Vehicle6");
 ResetBike(deck,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  const float p0[3]={0,0,0},n[3]={0,0,1}; return IntersectPlane(from,to,p0,n);
 };
 ++frame;SupportRide::Apply(&vehicle,1.f/60,deck.front,deck.rear,deck.half);
 assert(probes==4 && SupportRide::Engaged() && SupportRide::s_state.frame.mask==15u);
 //and BMX takes single-track (18 rolling samples, 2 centre-line tyres) with BMX RoadHandling
 const auto& bmx=FindProfile("Vehicle63");
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(probes==18 && SupportRide::Engaged() && SupportRide::s_state.frame.mask==5u);
 assert(std::fabs(SupportRide::s_state.roadDamping-.85f)<.001f); //the road figure every ride but a motorcycle takes
 ResetBike(bmx,DrivingDynamics::kHandlingArcade,0,0,0,0,0,0);
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(std::fabs(SupportRide::s_state.roadDamping-.85f)<.001f); //BMX figure, not motorcycle 1.0
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(SupportRide::s_state.roadSupport==1.f);
 assert(SupportRide::s_state.recovery.remaining==0.f);
 //steep slope at normalZ=0.89 stays outside BMX RoadHandling (motorcycle blends from 0.75)
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,0,0,-std::acos(.89f),0);
 const float s0[3]={0,0,0},sn[3]={-std::sqrt(1-.89f*.89f),0,.89f};
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){return IntersectPlane(from,to,s0,sn);};
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(SupportRide::s_state.roadBlend==0.f && std::fabs(SupportRide::s_state.roadDamping-.32f)<.001f);
 //wheelie (front tyre past travel, rear touching): BMX keeps roadSupport==0 (no one-wheel pitch damping), balance keeps TouchingSupport==0.5
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){
  float z=from.x>0?-20.f:0.f; const float p0[3]={0,0,z},n[3]={0,0,1};
  return IntersectPlane(from,to,p0,n);
 };
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(SupportRide::s_state.roadSupport==0.f && SupportRide::Touching() && std::fabs(SupportRide::TouchingSupport()-.5f)<.001f);
 std::puts("PASS: 8-profile config gate, skateboard deckPropulsion exclusion, BMX single-track with BMX RoadHandling and wheelie parity");
}

//2. Logged failure 1 (frames 4901-4912): riding along ramp right edge where y < yEdge drops 41 units to floor
static void CheckLoggedRampEdge() {
 const auto& bmx=FindProfile("Vehicle63");
 //ramp normal (-0.6, 0, 0.8), pitch = -asin(0.6) so bike nose climbs +X/+Z along ramp
 const float pitch=-std::asin(.6f);
 const float rampOrigin[3]={0,0,50},rampN[3]={-.6f,0,.8f};
 const float floorOrigin[3]={0,0,3},floorN[3]={0,0,1};
 const float yEdge=-2.f; //only 2 units right of centre line (old outrigger at -35 fell 33 units off edge)
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){
  RayHit r=IntersectPlane(from,to,rampOrigin,rampN);
  if(r.hit) {
   float hy=from.y+(to.y-from.y)*r.fraction;
   if(hy<yEdge) r={};
  }
  RayHit f=IntersectPlane(from,to,floorOrigin,floorN);
  return Closest(r,f);
 };
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,50,0,pitch,0);
 for(int step=0;step<10;++step) {
  ++frame;probes=impulses=0;
  rigid.motion.linVelocity={0,0,0,0};rigid.motion.angVelocity={0,0,0,0};
  SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
  SupportRide::PublishEvidence(s_cur->springs);
  HkBalanceMotorcycle(1.f/60);
  assert(probes==18 && SupportRide::Engaged() && SupportRide::Touching());
  assert(SupportRide::s_state.frame.mask==5u); //both centre-line tyres on ramp
  assert(SupportRide::s_state.frame.up[0]<-.55f && SupportRide::s_state.frame.up[2]>.75f);
  assert(s_hkSuspN[0]>0 && s_hkSuspN[2]>0 && s_hkSuspN[1]==0 && s_hkSuspN[3]==0);
  assert(std::fabs(rigid.motion.angVelocity.x)<1e-4f); //zero roll-off torque
 }
 std::puts("PASS: logged failure 1 (frames 4901-4912 ramp edge 2 gu from tyre) stays on ramp with zero roll-off");
}

//3. Logged failure 2 (frames 4919-4920): rolled bike on ramp beside vertical side wall (n 0/-1/0) at y = -28
static void CheckLoggedSideWall() {
 const auto& bmx=FindProfile("Vehicle63");
 const float pitch=-std::asin(.6f);
 const float rampOrigin[3]={0,0,50},rampN[3]={-.6f,0,.8f};
 const float wallOrigin[3]={0,-28,50},wallN[3]={0,-1,0}; //side wall facing -Y where old outer corner sat
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){
  RayHit r=IntersectPlane(from,to,rampOrigin,rampN);
  RayHit w=IntersectPlane(from,to,wallOrigin,wallN);
  return Closest(r,w);
 };
 for(int fps:{30,60,144}) {
  float roll=.40f,rollRate=0;
  ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,50,0,pitch,roll);
  for(int step=0;step<fps*3;++step) {
   SetRotation(0,pitch,roll);SetWorldPos(0,0,50);
   rigid.motion.linVelocity={};
   //roll axis is body forward = (cos(pitch), 0, -sin(pitch))
   float cp=std::cos(pitch),sp=std::sin(pitch);
   rigid.motion.angVelocity={cp*rollRate,0,-sp*rollRate,0};
   ++frame;SupportRide::Apply(&vehicle,1.f/fps,bmx.front,bmx.rear,bmx.half);
   SupportRide::PublishEvidence(s_cur->springs);
   assert(SupportRide::s_state.frame.valid && std::fabs(SupportRide::s_state.frame.up[1])<.01f); //never latches wall
   HkBalanceMotorcycle(1.f/fps);
   rollRate=rigid.motion.angVelocity.x*cp-rigid.motion.angVelocity.z*sp;
   roll+=rollRate/fps;
  }
  assert(std::fabs(roll)<.005f && std::fabs(rollRate)<.01f);
 }
 std::puts("PASS: logged failure 2 (frames 4919-4920 side wall) never samples wall normal and balance settles roll at 30/60/144 fps");
}

//4. Diagonal crossing of a terrain crease and a faceted ramp seam
static void CheckDiagonalCreaseAndRampSeam() {
 const auto& bmx=FindProfile("Vehicle63");
 //4a: terrain crease along x + y = 0 meeting flat z=0 and 22-deg sloped bank
 const float a=22.f*3.14159265f/180.f,s=std::sin(a),c=std::cos(a);
 const float bankN[3]={-s*.70710678f,-s*.70710678f,c};
 const float flat0[3]={0,0,0},flatN[3]={0,0,1};
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){
  //higher of the two planes forms a concave valley crease along x + y = 0
  RayHit h1=IntersectPlane(from,to,flat0,flatN);
  RayHit h2=IntersectPlane(from,to,flat0,bankN);
  if(h1.hit && h2.hit) {
   float z1=from.z+(to.z-from.z)*h1.fraction,z2=from.z+(to.z-from.z)*h2.fraction;
   return z1>=z2?h1:h2;
  }
  return Closest(h1,h2);
 };
 for(int fps:{30,60,144}) {
  ResetBike(bmx,DrivingDynamics::kHandlingBalanced,-60,-20,0,.61f,0,0);
  for(int step=0;step<40;++step) {
   float t=-60.f+step*3.f;
   float x=t*std::cos(.61f),y=t*std::sin(.61f);
   float bankZ=(x+y)*s*.70710678f/c;
   float z=bankZ>0?bankZ:0;
   SetRotation(.61f,0,0);SetWorldPos(x,y,z);
   rigid.motion.linVelocity={0,0,0,0};rigid.motion.angVelocity={0,0,0,0};
   ++frame;SupportRide::Apply(&vehicle,1.f/fps,bmx.front,bmx.rear,bmx.half);
   SupportRide::PublishEvidence(s_cur->springs);
   HkBalanceMotorcycle(1.f/fps);
   assert(SupportRide::Engaged() && SupportRide::Touching());
   assert(std::isfinite(s_hkSuspN[0]) && std::isfinite(s_hkSuspN[2]) && s_hkSuspN[1]==0 && s_hkSuspN[3]==0);
   assert(std::fabs(rigid.motion.angVelocity.x)<2.f && std::fabs(rigid.motion.angVelocity.y)<2.f);
  }
 }
 //4b: faceted quarter-pipe seam (20 deg facet meeting 45 deg facet at x = 0) crossed diagonally at 25 deg yaw
 const float a1=20.f*3.14159265f/180.f,a2=45.f*3.14159265f/180.f;
 const float n1[3]={-std::sin(a1),0,std::cos(a1)},n2[3]={-std::sin(a2),0,std::cos(a2)};
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){
  RayHit h1=IntersectPlane(from,to,flat0,n1);
  RayHit h2=IntersectPlane(from,to,flat0,n2);
  if(h1.hit && h2.hit) {
   float z1=from.z+(to.z-from.z)*h1.fraction,z2=from.z+(to.z-from.z)*h2.fraction;
   return z1>=z2?h1:h2;
  }
  return Closest(h1,h2);
 };
 const float yaw=.436f;
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,-50,-25,0,yaw,-a1,0);
 for(int step=0;step<40;++step) {
  float x=-50.f+step*2.5f,y=x*std::tan(yaw);
  float z1=x*std::tan(a1),z2=x*std::tan(a2);
  float z=z1>=z2?z1:z2;
  float pitch=x<0?-a1:-a2;
  SetRotation(yaw,pitch,0);SetWorldPos(x,y,z);
  rigid.motion.linVelocity={};rigid.motion.angVelocity={};
  ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
  SupportRide::PublishEvidence(s_cur->springs);
  HkBalanceMotorcycle(1.f/60);
  assert(SupportRide::Engaged() && SupportRide::Touching());
  assert(SupportRide::s_state.frame.up[2]>.65f && SupportRide::s_state.frame.up[0]<-.25f);
  assert(std::isfinite(s_hkSuspN[0]) && std::isfinite(s_hkSuspN[2]));
 }
 std::puts("PASS: diagonal terrain crease and faceted ramp seam stay engaged, finite and roll-stable across 30/60/144 fps");
}

//5. Riding along a kerb edge (beside a raised kerb 5 gu away, and atop a narrow 10 gu kerb)
static void CheckKerbEdge() {
 const auto& bmx=FindProfile("Vehicle63");
 //5a: raised 8 gu kerb starting 5 gu right of tyre (y <= -5)
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  float z=from.y<=-5.f?8.f:0.f; const float p0[3]={0,0,z},n[3]={0,0,1};
  return IntersectPlane(from,to,p0,n);
 };
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(std::fabs(SupportRide::s_state.wheel[0].compression)<.01f && std::fabs(SupportRide::s_state.wheel[2].compression)<.01f);
 assert(std::fabs(rigid.motion.angVelocity.x)<1e-5f);
 //5b: riding directly on top of a narrow 10 gu kerb (|y| <= 5 at z = 8, road z = 0 outside)
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  float z=std::fabs(from.y)<=5.f?8.f:0.f; const float p0[3]={0,0,z},n[3]={0,0,1};
  return IntersectPlane(from,to,p0,n);
 };
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,8,0,0,0);
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(SupportRide::Engaged() && SupportRide::Touching());
 assert(std::fabs(SupportRide::s_state.wheel[0].compression)<.01f && std::fabs(SupportRide::s_state.wheel[2].compression)<.01f);
 assert(std::fabs(rigid.motion.angVelocity.x)<1e-5f);
 //5c: approaching kerb head-on uses rolling-tyre radial contact ahead of hub
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  float z=from.x>=46.f?8.f:0.f; const float p0[3]={0,0,z},n[3]={0,0,1};
  return IntersectPlane(from,to,p0,n);
 };
 ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,0,0,0,0);
 ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
 assert(SupportRide::s_state.wheel[0].compression>4.f && SupportRide::s_state.wheel[0].normal[0]<0);
 std::puts("PASS: kerb edge beside tyre ignored, narrow kerb top stays level, head-on kerb climbs with rolling tyre arc");
}

//6. Tilted hop inside the 84-unit droop zone: balance must stay completely silent
static void CheckTiltedHopInDroopZone() {
 const auto& bmx=FindProfile("Vehicle63");
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  const float p0[3]={0,0,0},n[3]={0,0,1}; return IntersectPlane(from,to,p0,n);
 };
 for(unsigned preset:{DrivingDynamics::kHandlingArcade,DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingSim}) {
  //z = 22 gu above ground: compression ~ -22, past travel 14 but well inside 84-unit droop zone
  ResetBike(bmx,preset,0,0,22,0,0,.43f);
  s_airborne=false; //the droop-zone trap: s_airborne is still false
  rigid.motion.angVelocity={.6f,-.2f,.3f,0};
  ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
  SupportRide::PublishEvidence(s_cur->springs);
  //confirm droop zone actually reports fWheelSupport > 0 while Touching() is false and AirHeld() is true
  assert(s_cur->springs.fWheelSupport[0]>0.9f && !SupportRide::Touching() && SupportRide::Clear());
  assert(SupportRide::TouchingSupport()==0.f && DeckSlopeRuntime::AirHeld());
  unsigned beforeSetters=setters;
  HkBalanceMotorcycle(1.f/60);
  assert(setters==beforeSetters);
  assert(rigid.motion.angVelocity.x==.6f && rigid.motion.angVelocity.y==-.2f && rigid.motion.angVelocity.z==.3f);
  //verify Touching() guard works independently even if AirHeld() is false
  DeckSlopeRuntime::useProductionAirHeld=false;DeckSlopeRuntime::forcedAirHeld=false;
  HkBalanceMotorcycle(1.f/60);
  assert(setters==beforeSetters);
  //verify AirHeld() guard works independently even when Touching() is true
  ResetBike(bmx,preset,0,0,0,0,0,.43f);
  rigid.motion.angVelocity={.6f,-.2f,.3f,0};
  ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
  SupportRide::PublishEvidence(s_cur->springs);
  assert(SupportRide::Touching());
  DeckSlopeRuntime::useProductionAirHeld=false;DeckSlopeRuntime::forcedAirHeld=true;
  beforeSetters=setters;
  HkBalanceMotorcycle(1.f/60);
  assert(setters==beforeSetters);
 }
 std::puts("PASS: tilted hop inside 84-unit droop zone stays silent under both Touching() and AirHeld() guards across all presets");
}

//7. Standstill (0 m/s), stall on a vertical face (< 0.6 m/s) with kickturn yaw preservation, and Sim rule
static void CheckStandstillVerticalStallAndSim() {
 const auto& bmx=FindProfile("Vehicle63");
 //7a: standstill on flat ground across all 3 presets (including Sim) and 30/60/144 fps
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  const float p0[3]={0,0,0},n[3]={0,0,1}; return IntersectPlane(from,to,p0,n);
 };
 for(unsigned preset:{DrivingDynamics::kHandlingArcade,DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingSim})
  for(int fps:{30,60,144}) {
   float roll=.30f,rate=0;
   ResetBike(bmx,preset,0,0,0,0,0,roll);
   s_cur->planarMotion.speed=0;
   for(int step=0;step<fps*3;++step) {
    SetRotation(0,0,roll);SetWorldPos(0,0,0);
    rigid.motion.linVelocity={};rigid.motion.angVelocity={rate,0,0,0};
    ++frame;SupportRide::Apply(&vehicle,1.f/fps,bmx.front,bmx.rear,bmx.half);
    SupportRide::PublishEvidence(s_cur->springs);
    HkBalanceMotorcycle(1.f/fps);
    rate=rigid.motion.angVelocity.x;
    roll+=rate/fps;
   }
   assert(std::fabs(roll)<.002f && std::fabs(rate)<.005f);
  }
 //7b: stall on vertical quarter-pipe wall (normal -1/0/0, nose straight up +Z, pitch = -pi/2) with active kickturn yaw spin
 const float v0[3]={0,0,100},vN[3]={-1,0,0};
 g_worldRay=[&](const NiVector3& from,const NiVector3& to){return IntersectPlane(from,to,v0,vN);};
 const float verticalPitch=-1.5707963f;
 for(unsigned preset:{DrivingDynamics::kHandlingBalanced,DrivingDynamics::kHandlingSim})
  for(int fps:{30,60,144}) {
   float roll=.30f,rollRate=0;
   const float kickturnYaw=3.49f; //rad/s about surface normal (-1, 0, 0)
   ResetBike(bmx,preset,0,0,100,0,verticalPitch,roll);
   s_cur->planarMotion.speed=10; //~0.14 m/s stall
   for(int step=0;step<fps*3;++step) {
    SetRotation(0,verticalPitch,roll);SetWorldPos(0,0,100);
    rigid.motion.linVelocity={0,0,0,0};
    //at pitch=-pi/2: body forward=(0,0,1), body up=(-1,0,0) when roll=0
    rigid.motion.angVelocity={-kickturnYaw,0,rollRate,0};
    ++frame;SupportRide::Apply(&vehicle,1.f/fps,bmx.front,bmx.rear,bmx.half);
    SupportRide::PublishEvidence(s_cur->springs);
    assert(SupportRide::Engaged() && SupportRide::Touching());
    HkBalanceMotorcycle(1.f/fps);
    //yaw spin about surface normal (-1, 0, 0) must remain completely untouched
    assert(std::fabs(rigid.motion.angVelocity.x-(-kickturnYaw))<1e-4f);
    rollRate=rigid.motion.angVelocity.z;
    roll+=rollRate/fps;
   }
   assert(std::fabs(roll)<.002f && std::fabs(rollRate)<.005f);
  }
 //7c: verify all single-track motorcycles settle upright from 10-deg kickstand lean in kHandlingSim
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  const float p0[3]={0,0,0},n[3]={0,0,1}; return IntersectPlane(from,to,p0,n);
 };
 for(const char* name:{"Vehicle4","Vehicle52","Vehicle53"}) {
  const auto& moto=FindProfile(name);
  for(int fps:{30,60,144}) {
   float roll=.174532925f,rollRate=.5f;
   ResetBike(moto,DrivingDynamics::kHandlingSim,0,0,0,0,0,roll);
   s_cur->planarMotion.speed=0;
   for(int step=0;step<fps*3;++step) {
    SetRotation(0,0,roll);SetWorldPos(0,0,0);
    rigid.motion.linVelocity={};rigid.motion.angVelocity={rollRate,0,0,0};
    ++frame;SupportRide::Apply(&vehicle,1.f/fps,moto.front,moto.rear,moto.half);
    SupportRide::PublishEvidence(s_cur->springs);
    HkBalanceMotorcycle(1.f/fps);
    rollRate=rigid.motion.angVelocity.x;
    roll+=rollRate/fps;
   }
   assert(std::fabs(roll)<.01f && std::fabs(rollRate)<.01f);
  }
 }
 //a mount above the road can miss every visual probe while both rolling tyres carry the bike
 for(const char* name:{"Vehicle4","Vehicle52","Vehicle53"}) {
  const auto& moto=FindProfile(name);
  for(int fps:{30,75,144}) for(float initial:{-.025f,.025f}) {
   float roll=initial,rate=0;
   ResetBike(moto,DrivingDynamics::kHandlingSim,0,0,0,0,0,roll);
   s_cur->planarMotion.speed=840.f;
   for(int step=0;step<fps*3;++step) {
    SetRotation(0,0,roll);SetWorldPos(0,0,0);
    rigid.motion.linVelocity={840.f*kHavokPerGameVel*s_hkImpScale,0,0,0};
    rigid.motion.angVelocity={rate,0,0,0};
    for(float& support:s_cur->springs.fWheelSupport) support=0;
    ++frame;SupportRide::Apply(&vehicle,1.f/fps,moto.front,moto.rear,moto.half);
    HkBalanceMotorcycle(1.f/fps);
    SupportRide::PublishEvidence(s_cur->springs);
    rate=rigid.motion.angVelocity.x;
    roll+=rate/fps;
    assert(std::fabs(roll)<.05f);
   }
   assert(std::fabs(roll)<.002f && std::fabs(rate)<.005f);
  }
 }
 //7d: pin Sim motorcycle strength=2.0 (matching Balanced, stronger than 1.0) and verify 20 m/s tipping vs upright hold
 {
  const auto& moto=FindProfile("Vehicle4");
  float simRate=0,balRate=0;
  for(unsigned preset:{DrivingDynamics::kHandlingSim,DrivingDynamics::kHandlingBalanced}) {
   ResetBike(moto,preset,0,0,0,0,0,.174532925f);
   SetRotation(0,0,.174532925f);SetWorldPos(0,0,0);
   rigid.motion.linVelocity={};rigid.motion.angVelocity={.5f,0,0,0};
   ++frame;SupportRide::Apply(&vehicle,1.f/60,moto.front,moto.rear,moto.half);
   SupportRide::PublishEvidence(s_cur->springs);
   rigid.motion.angVelocity={.5f,0,0,0};
   HkBalanceMotorcycle(1.f/60);
   if(preset==DrivingDynamics::kHandlingSim) simRate=rigid.motion.angVelocity.x;
   else balRate=rigid.motion.angVelocity.x;
  }
  assert(std::fabs(simRate-balRate)<1e-6f);
  float weak[3]={},m[9];
  const auto& rot=rigid.motion.motionState.transform.rotation;
  for(unsigned r=0;r<3;++r) for(unsigned c=0;c<3;++c) m[r*3+c]=rot.cr[c][r];
  float ang[3]={.5f,0,0},up[3]={0,0,1};
  assert(HavokBody::MotorcycleBalance(m,ang,1.f,1.f/60,up,weak,1.f));
  assert(simRate<weak[0]-.05f);

  for(bool withBalance:{false,true}) {
   float roll=.05f,rollRate=0;
   ResetBike(moto,DrivingDynamics::kHandlingSim,0,0,0,0,0,roll);
   s_cur->planarMotion.speed=1400.f;
   for(int step=0;step<180;++step) {
    SetRotation(0,0,roll);SetWorldPos(0,0,0);
    rigid.motion.linVelocity={1400.f*kHavokPerGameVel*s_hkImpScale,0,0,0};
    rigid.motion.angVelocity={rollRate,0,0,0};
    ++frame;SupportRide::Apply(&vehicle,1.f/60,moto.front,moto.rear,moto.half);
    SupportRide::PublishEvidence(s_cur->springs);
    if(withBalance) HkBalanceMotorcycle(1.f/60);
    rollRate=rigid.motion.angVelocity.x;
    roll+=rollRate/60.f;
   }
   if(withBalance) assert(std::fabs(roll)<.01f && std::fabs(rollRate)<.01f);
   else assert(std::fabs(roll)>.785f);
  }
 }
 std::puts("PASS: standstill (0 m/s), vertical face stall + kickturn yaw invariance, BMX and motorcycle Sim balance at 30/60/144 fps");
}

//8. Flat-ride pitch-only RoadHandling::Damp (balance owns roll) and Turning() guard on shallow/vertical slopes
static void CheckPitchOnlyRoadDampingAndShallowTurnRound() {
 const auto& bmx=FindProfile("Vehicle63");
 g_worldRay=[](const NiVector3& from,const NiVector3& to){
  const float p0[3]={0,0,0},n[3]={0,0,1}; return IntersectPlane(from,to,p0,n);
 };
 for(unsigned preset:{DrivingDynamics::kHandlingArcade,DrivingDynamics::kHandlingBalanced}) {
  ResetBike(bmx,preset,0,0,0,0,0,0);
  rigid.motion.angVelocity={1.5f,1.8f,.4f,0};
  ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
  SupportRide::PublishEvidence(s_cur->springs);
  //RoadHandling::Damp steadies pitch only on single-track BMX, leaving roll to HkBalanceMotorcycle
  assert(SupportRide::s_state.roadPitchDelta<0);
  assert(std::fabs(rigid.motion.angVelocity.x-1.5f)<1e-5f);
  assert(std::fabs(rigid.motion.angVelocity.z-.4f)<1e-5f);
  float dampedPitch=rigid.motion.angVelocity.y;
  HkBalanceMotorcycle(1.f/60);
  assert(rigid.motion.angVelocity.x<1.5f);
  assert(std::fabs(rigid.motion.angVelocity.y-dampedPitch)<1e-5f);
  assert(std::fabs(rigid.motion.angVelocity.z-.4f)<1e-5f);
 }
 //Turning() suppresses balance during a kickturn on both a shallow 22-deg slope and a vertical wall
 for(float deg:{22.f,90.f}) {
  float rad=deg*3.14159265f/180.f;
  const float s0[3]={0,0,50},sn[3]={-std::sin(rad),0,std::cos(rad)};
  g_worldRay=[&](const NiVector3& from,const NiVector3& to){return IntersectPlane(from,to,s0,sn);};
  ResetBike(bmx,DrivingDynamics::kHandlingBalanced,0,0,50,0,-rad,.25f);
  DeckSlopeRuntime::turning=true;
  rigid.motion.angVelocity={.5f,.2f,.3f,0};
  ++frame;SupportRide::Apply(&vehicle,1.f/60,bmx.front,bmx.rear,bmx.half);
  SupportRide::PublishEvidence(s_cur->springs);
  assert(SupportRide::Touching());
  unsigned beforeSetters=setters;
  hkVector4 beforeAng=rigid.motion.angVelocity;
  HkBalanceMotorcycle(1.f/60);
  assert(setters==beforeSetters);
  assert(rigid.motion.angVelocity.x==beforeAng.x && rigid.motion.angVelocity.y==beforeAng.y && rigid.motion.angVelocity.z==beforeAng.z);
  DeckSlopeRuntime::turning=false;
  HkBalanceMotorcycle(1.f/60);
  assert(setters==beforeSetters+1);
 }
 std::puts("PASS: BMX flat RoadHandling::Damp is pitch-only (balance owns roll) and Turning() yields on shallow 22-deg and vertical slopes");
}

int main() {
 CheckEightProfileConfigGate();
 CheckLoggedRampEdge();
 CheckLoggedSideWall();
 CheckDiagonalCreaseAndRampSeam();
 CheckKerbEdge();
 CheckTiltedHopInDroopZone();
 CheckStandstillVerticalStallAndSim();
 CheckPitchOnlyRoadDampingAndShallowTurnRound();
 std::puts("PASS: all Build B BMX single-track scenarios verified");
 return 0;
}
'''

with TemporaryDirectory(prefix="drivables-bmx-singletrack-") as folder:
    cpp = Path(folder) / "test.cpp"
    cpp.write_text(source)
    for name, flags in [
        ("release", ["-O2", "-Wall", "-Wextra"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        binary = Path(folder) / name
        subprocess.run(
            ["g++", "-std=c++17", *flags, "-I", str(root), "-include", str(root / "tests/msvc_compat.h"), str(cpp), "-o", str(binary)],
            check=True,
        )
        subprocess.run([str(binary)], check=True)

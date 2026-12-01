"""Run the production mounting runtime with explicit physics/query contracts."""
from pathlib import Path
import subprocess
import json
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = "\n".join(line for line in (root / "drivables/CarCrushClimb.cpp").read_text().splitlines()
                   if not line.startswith("#include"))
capture = "\n".join(line for line in (root / "drivables/CarCrushContact.cpp").read_text().splitlines()
                    if not line.startswith("#include"))
capture = capture.replace('namespace Drivables::CarCrushContact','namespace Drivables::NativeContactFixture')

fixture = r'''
#include "dynamics/TrackClimb.h"
#include "dynamics/CarCrushField.h"
#include "dynamics/CarCrushMount.h"
#include "dynamics/HavokUnits.h"
#include "dynamics/SuspensionContactShadow.h"
#include <immintrin.h>
#include <cassert>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
using UInt32=unsigned;
using UInt8=unsigned char;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;
 NiVector3(float a,float b,float c):x(a),y(b),z(c){}
 explicit NiVector3(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
};
struct Matrix { float pitch=0; __m128 MultiplyVector(__m128 v)const{float a[4];_mm_storeu_ps(a,v);return _mm_set_ps(0,std::sin(pitch)*a[0]+std::cos(pitch)*a[2],a[1],std::cos(pitch)*a[0]-std::sin(pitch)*a[2]);} };
struct NiTransform { Matrix rotate;NiVector3 translate;float scale=1; };
struct NiAVObject { NiTransform m_transformWorld; };
struct TESForm { UInt32 refID=0; bool GetIsReference()const{return true;} };
struct TESObjectREFR:TESForm { NiVector3 position; NiAVObject* root=nullptr;NiAVObject* GetRefNiNode(){return root;} };
struct hkVector4 { float x=0,y=0,z=0,w=0;hkVector4()=default;hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
struct hkMatrix3x4 { float cr[3][4]{}; };
struct hkpMotion { enum { kMotionType_Box=1,kMotionType_Sphere=2 }; };
std::vector<std::string> events;
unsigned motionQueries=0,mountLogs=0;
struct Motion {
 unsigned type=hkpMotion::kMotionType_Box,points=0,pushes=0;
 float bodyMassInv=1.f/42000;
 hkVector4 linVelocity,angVelocity;
 struct { struct {hkVector4 translation;} transform;struct {hkVector4 centerOfMass1;} sweptTransform; } motionState;
 void GetProjectedPointVelocity(hkVector4* p,hkVector4*,float* projected,float* inverse) {
  ++motionQueries;
  *projected=linVelocity.z+angVelocity.x*p->y-angVelocity.y*p->x;
  *inverse=bodyMassInv+1e-7f*(p->x*p->x+p->y*p->y);
 }
 void GetInertiaInvWorld(hkMatrix3x4* matrix){++motionQueries;for(unsigned i=0;i<3;++i)matrix->cr[i][i]=1e-7f;}
 void ApplyPointImpulse(hkVector4* impulse,hkVector4* point) {
  assert(impulse->x==0 && impulse->y==0 && impulse->z>0);
  linVelocity.z+=impulse->z*bodyMassInv;
  angVelocity.x+=point->y*impulse->z*1e-7f;angVelocity.y-=point->x*impulse->z*1e-7f;
  ++points;events.push_back("lift");
 }
 void ApplyLinearImpulse(hkVector4* impulse) {
  assert(impulse->z==0);linVelocity.x+=impulse->x*bodyMassInv;linVelocity.y+=impulse->y*bodyMassInv;
  ++pushes;events.push_back("forward");
 }
};
struct hkpRigidBody { Motion motion; };
namespace Drivables {
 struct Config {
  bool carCrush=true,carCrushCollision=true,carCrushDebugNudge=false,tracked=true;
  bool monsterTruck=false,nativeTyreCollision=false,industrialMachine=false;
  float climbLift=0,climbEntrySpeed=0,climbForwardSpeed=0,climbPitch=0,climbRoll=0,climbRate=0,climbGrip=0,crushPress=1,gripMetal=2;
  float wheelRadF=69.38115f,wheelRadR=69.38115f,wheelHalfWidthF=38.8006f,wheelHalfWidthR=38.8006f;
  float suspensionHalfTrackF=93.59f,suspensionHalfTrackR=102.9f;
  float carCrushRate=30,carCrushContactSlack=4;
  float mass=42000,carCrushMinMass=10000,carCrushClimbLift=2,carCrushClimbSpeed=3;
  float carCrushEntrySpeed=1,carCrushEntryResponse=.25f,carCrushEntryPitch=25,carCrushEntryRoll=15,carCrushEntryAngularRate=20,carCrushTrackHalfWidth=50;
 } s_cfgGlobal;
 struct GroundProbePolicy {bool parkedSupport=false;float above=0,below=0,axleZ=0;};
 struct GroundContactTrace {bool valid=false;UInt32 ownerRefID=0;float rayX=0,rayY=0;};
 struct SuspensionContactFrame {bool hit[4]{};GroundContactTrace groundTrace[4];float ground[4]{};};
 float kHavokPerGameVel=1.f/70,s_hkImpScale=1;
 float EffectiveDynamicsFrontDistance(const Config& c){return c.monsterTruck ? 123.2f : 150;}
 float EffectiveDynamicsRearDistance(const Config& c){return c.monsterTruck ? 123.2f : 120;}
 float EffectiveDynamicsHalfTrack(const Config&){return 98;}
 void Log(const char*,...){++mountLogs;}
 namespace CarCrushClimb { void Reset(); }
 namespace SuspensionRuntime {
  bool Ready(TESObjectREFR*,const Config&){return false;}
  struct WheelState {struct {NiVector3 hitPoint;}contact;};
  WheelState state;const WheelState& Wheel(unsigned){return state;}
 }
}
#include "drivables/CarCrushClimb.h"
namespace Mock {
 TESObjectREFR tank,target,foreign;
 hkpRigidBody body,otherBody;NiAVObject root,otherRoot;
 hkpRigidBody* liveBody=&body;NiAVObject* liveRoot=&root;
 bool ready=true,bound=true,crushed=false,writable=true,claimSuccess=true,ground=true,edge=true,belly=false,blocker=false;
 unsigned leadingMask=1,claims=0,casts=0,beltCount=0,bellyBelts=0,exactCasts=0,clearanceMode=0;
 bool startSupport=false;float startSupportNormal=1;unsigned startSupportOwner=7;
 bool hullContact=false,assetArc=false;unsigned hullOwner=7;float hullGap=2;
 bool nativeTyres=false;int nativeDirection=1;

 float top=70,distance=2;
 std::function<void()> claimCallback,castCallback,supportCallback,hullCallback,exactCallback;
}
TESForm* LookupForm(UInt32 id) {
 if(id==1)return &Mock::tank;
 if(id==7)return &Mock::target;
 if(id==9)return &Mock::foreign;
 return nullptr;
}
UInt8* HkResolveBody(TESObjectREFR* ref,UInt8** wrapper,NiAVObject** root) {
 *wrapper=nullptr;*root=Mock::liveRoot;return ref==&Mock::tank ? (UInt8*)Mock::liveBody : nullptr;
}
UInt8* HkResolveBodyByID(UInt32 id,UInt8** wrapper,NiAVObject** root,TESObjectREFR** owner) {
 *owner=id==1 ? &Mock::tank : nullptr;return HkResolveBody(*owner,wrapper,root);
}
namespace RagdollSpring {
 bool WritableWorld(hkpRigidBody*){return Mock::writable;}
 void PointVelocity(hkVector4& result,hkpRigidBody* body,const hkVector4& point) {
  result=body->motion.linVelocity;
  result.z+=body->motion.angVelocity.x*point.y-body->motion.angVelocity.y*point.x;
 }
}
namespace Drivables::CarCrush {
 unsigned preparationRequests=0;
 void RequirePreparation(UInt32 id,const NiVector3&) { assert(id);++preparationRequests; }
 bool IsReady(UInt32 id){return id==7 && Mock::ready;}
 bool IsBound(UInt32 id){return id==7 && Mock::bound && Mock::crushed;}
 bool IsCrushed(UInt32 id){return id==7 && Mock::crushed;}
 bool NearBound(NiVector3,float){return Mock::bound;}
 bool TryClaim(UInt32 id) {
  assert(id==7);++Mock::claims;events.push_back("claim");
  if(Mock::claimSuccess)Mock::crushed=true;
  if(Mock::claimCallback)Mock::claimCallback();
  return Mock::claimSuccess;
 }
}
namespace Drivables::Tracks {
const TrackClimb::Vector assetLoop[]={ASSET_LOOP};
 unsigned ClimbArc(TESObjectREFR*,NiAVObject*,unsigned side,int direction,TrackClimb::Sample (&arc)[TrackClimb::kSamples],TrackClimb::Vector& forward) {
  forward={float(direction),0,0};
  if(Mock::assetArc) {
   unsigned count=TrackClimb::Arc(assetLoop,_countof(assetLoop),direction,arc);
   for(unsigned i=0;i<count;++i)arc[i].point.y=side ? 97.f : -97.f;
   return count;
  }
  arc[0].point={100.f*direction,side ? 40.f : -40.f,0};return 1;
 }
}
namespace Drivables::CarCrushContact {
 void CaptureContact(const CarCrushField::Belt& belt) {
  assert(belt.vehicle==1 && belt.owner[0]==7 && belt.contactOnly && belt.load>0);++Mock::beltCount;
  if(belt.side==4){++Mock::bellyBelts;assert(belt.load<=42000*9.81f && belt.rear.z==60);}
 }
}
namespace FlightShell {
 struct Vec3 {float x=0,y=0,z=0;};
 enum {kShapeExactLive=0,kShapeDriveEnvelope=1,kCastSupport=2,kReject_NonFinite=1,kReject_OutOfRange=2,kReject_ClutterRoot=4};
 struct CastRequest {unsigned shape=0,kind=0;Vec3 startPos,endPos;};
 struct CastResult {bool hasSupport=false;UInt32 supportRefID=0;bool valid=true,trafficVeto=false,startOverlap=false,hasObstruction=false;UInt32 trafficRefID=0,startRefID=0,obstructionRefID=0,rejectMask=0,stage=0;Vec3 startPoint,obstructionPoint,startNormal,obstructionNormal,supportPoint;};
}
namespace FlightQuery {
 struct Params {float supportMinNormalZ=.55f;bool strictRecovery=false,driveSurface=false;FlightShell::Vec3 driveDirection,driveOrigin,driveMin,driveMax;float driveYaw=0,driveMargin=0;UInt32 excludeRefID[20]{};};
 bool ReadShapeAabb(TESObjectREFR* ref,FlightShell::Vec3& low,FlightShell::Vec3& high,bool=true,int child=-1) {
  if(ref==&Mock::tank && child==0){if(!Mock::nativeTyres)return false;low={-180,-76,126};high={153,76,237};return true;}
  if(ref==&Mock::tank){low=Mock::nativeTyres ? FlightShell::Vec3{-193,-145,-10} : FlightShell::Vec3{-150,-60,-10};high=Mock::nativeTyres ? FlightShell::Vec3{193,145,258} : FlightShell::Vec3{150,60,120};return true;}
  if(ref==&Mock::target){
   low={80,-60,-10};high={160,60,70};
   if(Mock::nativeTyres){float edge=123.2f+69.38115f-3;low={Mock::nativeDirection>0 ? edge : -330.f,-70,-10};high={Mock::nativeDirection>0 ? 330.f : -edge,70,70};}
   return true;
  }
  return false;
 }
 bool Execute(TESObjectREFR*,const FlightShell::CastRequest& request,FlightShell::CastResult& result,const Params& params) {
  if(request.kind==FlightShell::kCastSupport) {
   assert(params.strictRecovery);result.hasSupport=Mock::belly;result.supportRefID=Mock::belly ? 7 : 0;result.supportPoint={100,0,60};
   if(Mock::startSupport){result.startOverlap=true;result.startRefID=Mock::startSupportOwner;result.startNormal={0,0,Mock::startSupportNormal};result.startPoint={100,0,60};}
   if(Mock::supportCallback)Mock::supportCallback();
   return true;
  }
  if(request.shape==FlightShell::kShapeExactLive && params.excludeRefID[0]) {
   assert(params.excludeRefID[0]==7 && params.driveSurface && params.driveMargin==0);
   ++Mock::exactCasts;result={};
   result.hasObstruction=Mock::blocker && Mock::clearanceMode==0;
   result.obstructionRefID=result.hasObstruction ? 9 : 0;
   result.startOverlap=Mock::clearanceMode==4;
   result.trafficVeto=Mock::clearanceMode==5;result.trafficRefID=result.trafficVeto ? 9 : 0;
   result.rejectMask=Mock::clearanceMode==3 ? FlightShell::kReject_ClutterRoot : 0;
   result.valid=Mock::clearanceMode!=6;
   if(Mock::exactCallback)Mock::exactCallback();
   return Mock::clearanceMode!=2;
  }
  if(request.shape==FlightShell::kShapeExactLive) {
   assert(params.driveSurface);
   float dx=request.endPos.x-request.startPos.x;
   assert(std::fabs(dx)==4);
   result.hasObstruction=Mock::hullContact && Mock::hullGap<=std::fabs(dx);
   result.obstructionRefID=result.hasObstruction ? Mock::hullOwner : 0;
   result.obstructionPoint={dx>0 ? 227.2264f+Mock::hullGap : -226.0423f-Mock::hullGap,0,50};
   result.obstructionNormal={dx>0 ? -1.f : 1.f,0,0};
   if(Mock::hullCallback)Mock::hullCallback();
   return true;
  }
  assert(request.shape==FlightShell::kShapeDriveEnvelope && params.driveSurface);
  assert(params.excludeRefID[0]==7);
  ++Mock::casts;result.startOverlap=Mock::clearanceMode!=0;result.hasObstruction=Mock::blocker;result.obstructionRefID=Mock::blocker ? 9 : 0;
  if(Mock::castCallback)Mock::castCallback();
  return true;
 }
}
namespace Drivables::SceneQueries {
 struct Context {UInt8* driveBody=nullptr;};
 struct RayRequest {NiVector3 from,to;UInt32 filterInfo;bool skipDriveBody;};
 struct RayOutputs {float* fraction;UInt32* actorRefID=nullptr;TESObjectREFR** owner=nullptr;int* material=nullptr;UInt8** body=nullptr;NiVector3* normal=nullptr;};
 struct GroundRequest {NiVector3 position;UInt32 filterInfo;TESObjectREFR* ignoreA;TESObjectREFR* ignoreB;const GroundProbePolicy* policy;};
 struct GroundOutputs {float* height;int* material=nullptr;TESForm** baseForm=nullptr;UInt32* ownerRefID=nullptr;UInt8** body=nullptr;NiVector3* normal=nullptr;GroundContactTrace* trace=nullptr;};
 bool ProbeGroundSelected(const Context&,const GroundRequest& request,const GroundOutputs& output) {
  assert(request.ignoreA==&Mock::target && request.ignoreB==&Mock::tank && request.policy->parkedSupport);
  *output.height=-10;return Mock::ground;
 }
 bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& output) {
  assert(context.driveBody && request.skipDriveBody && request.filterInfo==4);
  float dz=request.from.z-request.to.z;
  if(dz==0) {
   unsigned side=request.from.y>0 ? 1 : 0;
   if(!(Mock::leadingMask&(1u<<side)))return false;
   if(Mock::nativeTyres) {
    if(std::fabs(request.from.y)>70 || request.from.z>Mock::top)return false;
    float dx=request.to.x-request.from.x;
    float wall=(dx>0 ? 1.f : -1.f)*(123.2f+69.38115f-3);
    *output.fraction=(wall-request.from.x)/dx;
    if(*output.fraction<0)return false;
   } else if(Mock::assetArc) {
    float dx=request.to.x-request.from.x;
    float wall=dx>0 ? 227.2264f+Mock::hullGap : -226.0423f-Mock::hullGap;
    *output.fraction=(wall-request.from.x)/dx;
   } else *output.fraction=(12+Mock::distance)/std::fabs(request.to.x-request.from.x);
   if(*output.fraction>1)return false;
   if(output.normal)*output.normal={-1,0,0};
  } else if(dz>8) {
   if(!Mock::edge)return false;
   if(Mock::nativeTyres && (std::fabs(request.from.y)>70 || request.from.x*Mock::nativeDirection<123.2f+69.38115f-3))return false;
   *output.fraction=(request.from.z-Mock::top)/dz;
   if(output.normal)*output.normal={0,0,1};
  } else {
   if(!Mock::belly)return false;
   *output.fraction=.5f;if(output.normal)*output.normal={0,0,1};
  }
  *output.owner=&Mock::target;return true;
 }
}
'''

checks = r'''
using namespace Drivables;
static void Clean()
{
 CarCrushClimb::Reset();Mock::body={};Mock::otherBody={};Mock::root={};Mock::otherRoot={};
 Mock::liveBody=&Mock::body;Mock::liveRoot=&Mock::root;
 Mock::tank.refID=1;Mock::target.refID=7;Mock::foreign.refID=9;
 Mock::ready=Mock::bound=Mock::writable=Mock::claimSuccess=Mock::ground=Mock::edge=true;
 Mock::crushed=Mock::belly=Mock::blocker=false;Mock::leadingMask=1;Mock::top=70;Mock::distance=2;
 Mock::hullContact=Mock::assetArc=false;Mock::hullOwner=7;Mock::hullGap=2;Mock::hullCallback={};Mock::exactCallback={};Mock::exactCasts=Mock::clearanceMode=0;
 Mock::claims=Mock::casts=Mock::beltCount=Mock::bellyBelts=0;Mock::claimCallback={};Mock::castCallback={};Mock::supportCallback={};events.clear();motionQueries=mountLogs=0;
}
int main()
{
 Config config;CarCrushClimb::Input input{1.f/60,1,0,4,true};
 DrivingDynamics::State dynamics;SuspensionContactFrame contacts;
 auto rear=[&]{contacts={};dynamics={};contacts.hit[2]=true;contacts.groundTrace[2]={true,0};dynamics.patch[2].supported=true;dynamics.patch[2].normalLoad=100000;};
 auto begin=[&]{return CarCrushClimb::Begin(&Mock::tank,config,input);};
 auto step=[&]{CarCrushClimb::Step(&Mock::tank,config,dynamics,contacts,input);};
 {
  Clean();Mock::bound=false;CarCrush::preparationRequests=0;
  auto idle=input;idle.throttle=0;idle.brake=1;idle.powered=false;
  assert(CarCrushClimb::Begin(&Mock::tank,config,idle));
  assert(CarCrush::preparationRequests==1 && !Mock::claims && !Mock::casts);
  Config ordinary=config;ordinary.tracked=false;ordinary.monsterTruck=false;
  assert(CarCrushClimb::Begin(&Mock::tank,ordinary,input));
  assert(CarCrush::preparationRequests==1);
  ordinary.monsterTruck=true;
  assert(CarCrushClimb::Begin(&Mock::tank,ordinary,idle));
  assert(CarCrush::preparationRequests==2);
 }
 for(bool monster:{false,true}) {
  Clean();rear();Config loader=config;loader.industrialMachine=true;loader.mass=26000;loader.monsterTruck=monster;
  CarCrush::preparationRequests=0;
  assert(!CarCrushClimb::Supports(loader));
  assert(CarCrushClimb::Begin(&Mock::tank,loader,input));
  assert(CarCrush::preparationRequests==0);
  assert(CarCrushClimb::Contact(&Mock::tank,7,loader,input));
  CarCrushClimb::Step(&Mock::tank,loader,dynamics,contacts,input);
  assert(CarCrushClimb::DriveScale(&Mock::tank,loader)==1);
  assert(!Mock::claims && !Mock::casts && !Mock::crushed && !Mock::body.motion.points && !Mock::body.motion.pushes);
  assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));
  for(unsigned w=0;w<4;++w){contacts.hit[w]=true;contacts.groundTrace[w]={true,7,100,50};dynamics.patch[w].supported=true;dynamics.patch[w].normalLoad=63765;}
  NativeContactFixture::Reset();NativeContactFixture::Capture(&Mock::tank,loader,contacts,dynamics,input.dt);
  CarCrushField::Belt belts[CarCrushField::kMaxBelts];assert(NativeContactFixture::Take(belts,_countof(belts))==0);
 }
 std::puts("PASS: industrial loader never claims/freezes loads, assists tank climbs or emits crush pressure");
 Clean();rear();assert(begin());
 assert(Mock::claims==1 && Mock::crushed && events.size()==1 && events[0]=="claim");
 assert(CarCrushClimb::OwnsResponse(1,7,{100,0,0}));
 assert(!CarCrushClimb::OwnsResponse(1,9,{100,0,0}) && !CarCrushClimb::OwnsResponse(1,7,{10000,0,0}));
 step();assert(Mock::body.motion.points==1 && Mock::body.motion.pushes==0);
 assert(Mock::body.motion.linVelocity.z>0 && Mock::body.motion.linVelocity.z<=1);
 assert(Mock::claims==1 && Mock::beltCount==1 && events[1]=="lift");
 auto oneLift=Mock::body.motion.linVelocity.z;
 Clean();rear();Mock::leadingMask=3;assert(begin());step();
 assert(Mock::body.motion.points==2 && Mock::body.motion.linVelocity.z<=oneLift*2.001f);

 for(unsigned failure=0;failure<4;++failure) {
  Clean();rear();
  if(failure==0)Mock::distance=5;
  if(failure==1)Mock::ready=false;
  if(failure==2)Mock::ground=false;
  if(failure==3)Mock::claimSuccess=false;
  assert(begin());step();
  assert(!Mock::crushed && !Mock::body.motion.points && !Mock::body.motion.pushes);
  assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));
 }
 Clean();rear();Mock::edge=false;assert(begin());step();
 assert(Mock::crushed && !Mock::body.motion.points && !Mock::body.motion.pushes);
 Clean();rear();Mock::blocker=true;assert(begin());step();
 assert(Mock::crushed && !Mock::body.motion.points && !Mock::body.motion.pushes);
 assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));

 for(unsigned wheel=0;wheel<4;++wheel) {
  Clean();rear();assert(begin());Mock::leadingMask=0;contacts={};dynamics={};
  contacts.hit[wheel]=true;contacts.groundTrace[wheel]={true,7};dynamics.patch[wheel].supported=true;dynamics.patch[wheel].normalLoad=100000;
  step();assert(Mock::body.motion.pushes==1 && !Mock::body.motion.points && Mock::body.motion.linVelocity.x>0);
 }
 Clean();rear();assert(begin());Mock::leadingMask=0;Mock::belly=true;contacts={};dynamics={};
 step();assert(Mock::body.motion.pushes==1 && !Mock::body.motion.points && Mock::bellyBelts==1);
 Mock::belly=false;step();assert(Mock::body.motion.pushes==1);
 for(unsigned held=0;held<4;++held) {
  Clean();rear();assert(begin());
  auto saved=input;
  if(held==0)input.brake=1;
  if(held==1)input.throttle=0;
  if(held==2)input.powered=false;
  if(held==3)input.dt=0;
  assert(begin());step();assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
  assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));input=saved;
 }
 for(unsigned callback=0;callback<3;++callback) {
  Clean();rear();
  Mock::claimCallback=[&]{
   if(callback==0)CarCrushClimb::Reset();
   if(callback==1)Mock::liveRoot=&Mock::otherRoot;
   if(callback==2)Mock::liveBody=&Mock::otherBody;
  };
  assert(!begin());step();
  assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
  assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));
 }
 for(unsigned callback=0;callback<2;++callback) {
  Clean();rear();Mock::castCallback=[&] {
   if(callback==0)CarCrushClimb::Reset();else Mock::liveRoot=&Mock::otherRoot;
  };
  assert(!begin());step();
  assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
  assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));
 }
 for(unsigned callback=0;callback<2;++callback) {
  Clean();rear();Mock::supportCallback=[&] {
   if(callback==0)CarCrushClimb::Reset();else Mock::liveRoot=&Mock::otherRoot;
  };
  assert(!begin());assert(Mock::casts==0);
  Clean();rear();assert(begin());Mock::supportCallback=[&] {
   if(callback==0)CarCrushClimb::Reset();else Mock::liveRoot=&Mock::otherRoot;
  };
  step();assert(motionQueries==0 && !Mock::body.motion.points && !Mock::body.motion.pushes);
 }
 Clean();rear();assert(begin());Mock::castCallback=[] {Mock::liveRoot=&Mock::otherRoot;};step();
 assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
 Clean();rear();assert(begin());Mock::castCallback=[] {CarCrushClimb::Reset();};step();
 assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
 Clean();rear();assert(begin());CarCrushClimb::Reset();step();
 assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
 Clean();rear();assert(begin());Mock::leadingMask=0;Mock::belly=true;contacts={};dynamics={};
 input.driveImpulse=config.mass*9.81f*2*input.dt;
 step();assert(!Mock::body.motion.points && !Mock::body.motion.pushes);input.driveImpulse=0;
 Clean();rear();input.throttle=-1;contacts={};dynamics={};
 contacts.hit[0]=true;contacts.groundTrace[0]={true,0};dynamics.patch[0].supported=true;dynamics.patch[0].normalLoad=100000;
 assert(begin());step();assert(Mock::body.motion.points==1);input.throttle=1;
 Clean();rear();Mock::leadingMask=0;
 for(unsigned frame=0;frame<60;++frame){assert(begin());step();}
 assert(!Mock::claims && mountLogs<=5);
 for(int direction:{1,-1}) {
  Clean();rear();Mock::assetArc=true;Mock::leadingMask=3;input.throttle=float(direction);
  if(direction<0){contacts={};dynamics={};contacts.hit[0]=true;contacts.groundTrace[0]={true,0};dynamics.patch[0].supported=true;dynamics.patch[0].normalLoad=100000;}
  assert(begin());step();assert(!Mock::crushed && !Mock::claims);
  Mock::hullContact=true;
  assert(begin());step();assert(Mock::crushed && Mock::claims==1 && Mock::body.motion.points==2);
 }
 input.throttle=1;
 for(unsigned failure=0;failure<4;++failure) {
  Clean();rear();Mock::assetArc=Mock::hullContact=true;Mock::leadingMask=3;
  if(failure==0)Mock::hullGap=5;
  if(failure==1)Mock::hullOwner=9;
  if(failure==2)Mock::ground=false;
  if(failure==3)Mock::ready=false;
  assert(begin());step();assert(!Mock::crushed && !Mock::body.motion.points);
 }
 for(unsigned callback=0;callback<3;++callback) {
  Clean();rear();Mock::hullContact=true;Mock::hullCallback=[&]{
   if(callback==0)CarCrushClimb::Reset();
   if(callback==1)Mock::liveRoot=&Mock::otherRoot;
   if(callback==2)Mock::liveBody=&Mock::otherBody;
  };
  assert(!begin());step();assert(!Mock::claims && !Mock::body.motion.points);
 }
 Clean();rear();Mock::clearanceMode=1;assert(begin());
 assert(CarCrushClimb::OwnsResponse(1,7,{100,0,0}));step();
 assert(Mock::exactCasts==2 && Mock::body.motion.points==1);
 Mock::leadingMask=0;Mock::belly=true;Mock::root.m_transformWorld.rotate.pitch=.586f;
 step();assert(Mock::body.motion.pushes==0);
 Mock::root.m_transformWorld.rotate.pitch=0;Mock::body.motion.angVelocity={};
 step();assert(Mock::body.motion.pushes==1);
 for(unsigned mode:{0u,2u,3u,4u,5u,6u}) {
  Clean();rear();Mock::clearanceMode=mode;Mock::blocker=true;
  assert(begin());step();assert(Mock::exactCasts==2 && !Mock::body.motion.points && !Mock::body.motion.pushes);
  assert(!CarCrushClimb::OwnsResponse(1,7,{100,0,0}));
 }
 Clean();rear();Mock::clearanceMode=1;Mock::body.motion.angVelocity.z=1;
 assert(begin());step();assert(!Mock::exactCasts && !Mock::body.motion.points && !Mock::body.motion.pushes);
 for(unsigned callback=0;callback<4;++callback) {
  Clean();rear();Mock::clearanceMode=1;Mock::exactCallback=[&]{
   if(callback==0)CarCrushClimb::Reset();
   if(callback==1)Mock::liveRoot=&Mock::otherRoot;
   if(callback==2)Mock::liveBody=&Mock::otherBody;
   if(callback==3)Mock::bound=false;
  };
  bool valid=begin();assert(callback==3 || !valid);step();
  assert(!Mock::body.motion.points && !Mock::body.motion.pushes);
 }
 Clean();rear();assert(begin());Mock::clearanceMode=1;
 Mock::castCallback=[]{Mock::liveBody=&Mock::otherBody;};step();
 assert(!Mock::exactCasts && !Mock::body.motion.points);
 Clean();rear();Mock::leadingMask=0;assert(begin());assert(!Mock::claims);
 assert(CarCrushClimb::Contact(&Mock::tank,7,config,input));assert(Mock::crushed && Mock::claims==1);
 Clean();rear();Mock::leadingMask=0;assert(begin());Mock::claimCallback=[]{CarCrushClimb::Reset();};
 assert(!CarCrushClimb::Contact(&Mock::tank,7,config,input));
 Clean();rear();Mock::leadingMask=0;assert(begin());Mock::ground=false;
 assert(CarCrushClimb::Contact(&Mock::tank,7,config,input));assert(!Mock::claims);
 Clean();rear();assert(CarCrushClimb::DriveScale(&Mock::tank,config)==1);assert(begin());
 assert(CarCrushClimb::DriveScale(&Mock::tank,config)==1);
 Mock::root.m_transformWorld.rotate.pitch=.42f;
 float driveScale=CarCrushClimb::DriveScale(&Mock::tank,config);assert(driveScale>0 && driveScale<1);
 Mock::root.m_transformWorld.rotate.pitch=.6f;
 assert(CarCrushClimb::DriveScale(&Mock::tank,config)==0);
 Mock::bound=false;assert(CarCrushClimb::DriveScale(&Mock::tank,config)==1);
 Clean();rear();assert(begin());Mock::body.motion.angVelocity.x=1;
 assert(CarCrushClimb::DriveScale(&Mock::tank,config)==0);
 Mock::liveBody=&Mock::otherBody;assert(CarCrushClimb::DriveScale(&Mock::tank,config)==1);
 Clean();rear();Mock::leadingMask=0;Mock::startSupport=true;Mock::crushed=true;
 assert(begin());step();assert(Mock::bellyBelts>0 && Mock::body.motion.pushes>0);
 Mock::startSupport=false;
 for(unsigned mode=0;mode<3;++mode){
  Clean();rear();Mock::leadingMask=0;Mock::startSupport=true;Mock::crushed=true;
  Mock::startSupportNormal=mode==0 ? .1f : 1;Mock::startSupportOwner=mode==1 ? 9 : 7;
  if(mode==2)Mock::bound=false;
  assert(begin());step();assert(!Mock::bellyBelts && !Mock::body.motion.pushes);
  Mock::startSupport=false;
 }
 Mock::startSupportNormal=1;Mock::startSupportOwner=7;
 std::puts("PASS: existing belly contact supplies pressure, steep/foreign/unbound contacts refused");
 std::puts("PASS: ordinary drive tilt/rate limit, unowned/replaced bodies retain normal drive");
 std::puts("PASS: native contact priority, contact callback reset, supported target gate, loaded belly pressure");
 std::puts("PASS: box-only overlap confirmation, nose-up propulsion guard and recovered belly grip, real obstacles/unknown/refused queries, swept-turn retention, callback lifetimes");
 std::puts("PASS: actual Pershing track arcs behind collision hull, forward/reverse admission, distant/foreign refusal, hull-query lifetime");
 std::puts("PASS: production Begin/Step claim, standstill/one-track lift, track/belly continuity, input gates, missing surface/blocker, callback replacement/reset");
 config.tracked=false;config.monsterTruck=true;config.nativeTyreCollision=false;config.mass=5500;config.climbEntrySpeed=2.5f;
 assert(CarCrushClimb::Supports(config));
 const float tyreGrip=2*5500*9.81f*.25f;
 //a face that took half a metre per second off the hull in one step, averaged over a tenth of a second, split over two tyres
 const float pressGrip=2*5500*.5f*60*(1.f/6)/2;
 for(int direction:{-1,1}) for(float face:{0.f,tyreGrip}) {
  Clean();rear();Mock::nativeTyres=true;Mock::nativeDirection=direction;Mock::leadingMask=3;Mock::body.motion.bodyMassInv=1.f/config.mass;
  input.throttle=float(direction);input.driveImpulse=0;
  if(direction<0){contacts={};dynamics={};contacts.hit[0]=true;contacts.groundTrace[0]={true,0};dynamics.patch[0].supported=true;dynamics.patch[0].normalLoad=config.mass*9.81f/4;}
  unsigned leading=direction>0 ? 0 : 2;
  dynamics.climbForce[leading]=dynamics.climbForce[leading+1]=face*direction;
  Mock::body.motion.linVelocity.x=float(direction);
  assert(begin());step();
  float capacity[4];CarCrushClimb::TyreClimb(Mock::tank.refID,capacity);
  for(float value:capacity) assert(value==0);
  //speed the drive added this frame is not a press
  Mock::body.motion.linVelocity=hkVector4(1.25f*direction,0,0,0);input.driveImpulse=config.mass*.25f*direction;step();
  CarCrushClimb::TyreClimb(Mock::tank.refID,capacity);
  for(float value:capacity) assert(value==0);
  Mock::body.motion.linVelocity=hkVector4(.75f*direction,0,0,0);Mock::body.motion.angVelocity=hkVector4(0,0,0,0);Mock::body.motion.points=0;
  input.driveImpulse=0;step();
  CarCrushClimb::TyreClimb(Mock::tank.refID,capacity);
  for(unsigned w=0;w<4;++w) assert(w/2==leading/2 ? std::fabs(capacity[w]-pressGrip)<1 : capacity[w]==0);
  CarCrushClimb::TyreClimb(Mock::tank.refID,capacity);
  for(float value:capacity) assert(value==0);
  Mock::root.m_transformWorld.rotate.pitch=.6f;assert(CarCrushClimb::DriveScale(&Mock::tank,config)==1);Mock::root.m_transformWorld.rotate.pitch=0;
  assert(Mock::claims==1);
  if(!face) { assert(!Mock::body.motion.points && Mock::body.motion.linVelocity.z==0); continue; }
  assert(Mock::body.motion.points==2 && Mock::body.motion.linVelocity.z>0 && !Mock::body.motion.pushes);
  assert(Mock::body.motion.linVelocity.z<=config.climbEntrySpeed);
  assert(Mock::body.motion.linVelocity.z*config.mass<=2*face/60+1);
  assert(std::fabs(Mock::body.motion.angVelocity.x)<1e-6f && std::fabs(Mock::body.motion.angVelocity.y)<=s_cfgGlobal.carCrushEntryAngularRate*.0174532925f);
 }
 for(unsigned disabled:{0u,2u}){
  Clean();rear();Mock::nativeTyres=true;
  Config invalid=config;
  if(disabled==0)invalid.monsterTruck=false;
  if(disabled==1)invalid.nativeTyreCollision=false;
  if(disabled==2)invalid.mass=NAN;
  assert(!CarCrushClimb::Supports(invalid));
  assert(CarCrushClimb::Begin(&Mock::tank,invalid,input));
  CarCrushClimb::Step(&Mock::tank,invalid,dynamics,contacts,input);
  assert(!Mock::claims && !Mock::body.motion.points);
 }
 std::puts("PASS: H1 leading tyres lift only with the drive their face reacts, grip only as hard as the hull presses the face, tilt never cuts their drive, in both directions, capacity is taken once; ordinary cars stay excluded");
 Clean();Mock::tank.root=&Mock::root;contacts={};dynamics={};
 for(unsigned w=0;w<4;++w){
  contacts.hit[w]=true;contacts.groundTrace[w]={true,7,w<2 ? 123.2f : -123.2f,(w&1 ? -1.f : 1.f)*(w<2 ? 93.59f : 102.9f)};
  contacts.ground[w]=50;dynamics.patch[w].supported=true;dynamics.patch[w].normalLoad=config.mass*9.81f/4;
 }
 NativeContactFixture::Reset();NativeContactFixture::Capture(&Mock::tank,config,contacts,dynamics,1.f/60);
 CarCrushField::Belt belts[CarCrushField::kMaxBelts];
 assert(NativeContactFixture::Take(belts,_countof(belts))==4);
 for(unsigned w=0;w<4;++w){
  const auto& belt=belts[w];
  assert(belt.owner[0]==7 && belt.contactOnly && belt.side==(w<2 ? w : w+3));
  assert(std::fabs(belt.halfWidth-38.8006f)<.001f && belt.front.z==50 && belt.rear.z==50);
  assert(CarCrushField::Weight(belt,{0,0,50},0,35)==0);
 }
 contacts.hit[0]=false;contacts.groundTrace[1].ownerRefID=0;dynamics.patch[2].supported=false;dynamics.patch[3].normalLoad=NAN;
 NativeContactFixture::Capture(&Mock::tank,config,contacts,dynamics,1.f/60);
 assert(NativeContactFixture::Take(belts,_countof(belts))==0);
 std::puts("PASS: four separate tyre pressure patches preserve underbody clearance; missing, unowned and unloaded contacts apply no pressure");
}
'''

report=json.loads((root/'assets/work/pershing/build_report.json').read_text())
points=[(frame[3],frame[7],frame[11]) for frame in report['belts']['TrackL']['frames']]
fixture=fixture.replace('ASSET_LOOP', ','.join('{'+','.join(f'{v:.8f}f' for v in point)+'}' for point in points))

with TemporaryDirectory(prefix="car-crush-traverse-") as directory:
    path = Path(directory)
    test = path / "test.cpp"
    test.write_text(fixture + source + capture + checks)
    executable = path / "test"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-I", str(root), str(test), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)

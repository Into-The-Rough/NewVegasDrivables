"""Run the patrol lanes' sweep for a living mount and a wheeled hull against a scene of boxes and tilted slabs: a barrier 58 tall sunk to
stand 35 over the road stops both, rubble under their step and a face on a slab within it stop neither, nor does a crest of ground they
walk or roll up and over, and every query is followed by the sweep's own liveness check. Swept as the pilot rides them, the mount is cast
as a box of its own body and the hull as its own, each contact judged by the production classifier: a wall stops the mount, a walkable
10 degree slab and a 23 unit lip do not, the slab does not stop the hull, and an unpadded retry keeps the mount's body-sized box. A living
animal is pressed past and named, its carcass stops the hull."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/LaneSweep.cpp").read_text(encoding="utf-8")
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
navigation = (root / "drivables/JourneyNavigation.cpp").read_text(encoding="utf-8")
mount = navigation[navigation.index("\tconstexpr float kFlankSkin"):navigation.index("\n\t}\n", navigation.index("\tbool SweepMount(")) + 4]
climb = navigation[navigation.index("\tfloat ClimbAllowance("):navigation.index("\n\t}\n", navigation.index("\tfloat ClimbAllowance(")) + 4]
query = (root / "drivables/FlightQuery.h").read_text(encoding="utf-8")
params = query[query.index("\tstruct Params"):query.index("\n\t//pipeline hkpCdPoint")]
flight = (root / "drivables/FlightQuery.cpp").read_text(encoding="utf-8")
def block(text, marker):
    start = text.index(marker)
    brace, depth = text.index("{", start), 1
    end = brace + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]
collector = "".join(block(query, marker) + ";\n" for marker in ["\tstruct HkCdPointView", "\tstruct FixedCollector"])
classify = block(flight, "\tvoid FixedCollector::Prepare") + "\n" + block(flight, "\tvoid FixedCollector::Classify")
fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
#include "drivables/Config.h"
namespace Drivables{Config s_cfgGlobal;}
#include "dynamics/TravelStopCore.h"
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm{unsigned refID=0;unsigned char typeID=0;bool actor=false,dead=false;bool GetIsReference(){return true;}bool IsActor(){return actor;}};
struct TESObjectCELL{};
struct TESObjectREFR:TESForm{TESForm*baseForm=nullptr;TESObjectCELL*parentCell=nullptr;NiVector3 position;};
struct Actor:TESObjectREFR{bool GetDead()const{return dead;}};
struct hkMatrix3x4{float cr[3][4];};
constexpr unsigned char kFormType_Creature=43;
using UInt8=std::uint8_t;using SInt8=std::int8_t;using UInt16=std::uint16_t;
#define _finite std::isfinite
struct hkpMotion{enum{kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};};
constexpr unsigned LAYER_CHARCONTROLLER=30,LAYER_DEADBIP=29,LAYER_DOORDETECTION=34,LAYER_PROPS=5;
template<class T>T ThisCall(unsigned,void*value){return static_cast<T>(value);}
static bool AnomalyWindow(){return false;}
static void Log(const char*,...){}
static bool IsParkedHullRefID(unsigned){return false;}
#include "dynamics/FlightShellTypes.h"
#include "dynamics/LooseBody.h"
#include "drivables/SceneQueries.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/RoadsideGround.h"
#include "drivables/RideContinuation.h"
#include "drivables/JourneyPair.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/LaneSweep.h"
#include "dynamics/RecoveryPlacement.h"
//boxes standing on a flat ground at 0 by reference, a graded one's top rising this much a unit along y from z1 at y0
//a phantom is a trigger's box on layer 12, rays and ground probes pass through it
struct Solid{float x0,y0,z0,x1,y1,z1;unsigned ref;float grade=0;bool phantom=false;bool dynamic=false;float mass=0;float Top(float y)const{return z1+grade*(std::clamp(y,y0,y1)-y0);}};
std::vector<Solid> solids,holes;
std::vector<TESForm> forms;
std::vector<unsigned> hulls,hostiles;
TESForm*LookupForm(unsigned id){for(auto&f:forms)if(f.refID==id)return &f;return nullptr;}
unsigned epoch=1,queries=0;
std::function<void()> onQuery;
static void Asked(){++queries;if(onQuery){auto copy=onQuery;onQuery={};copy();}}
TESObjectREFR*ride=nullptr;
//each solid's world object as havok lays it out: owner motion at +0xE8, its collidable at +0x10 with the owner offset, entity type and filter
struct Body{alignas(16) unsigned char bytes[512]{};TESObjectREFR ref;};
std::vector<Body> bodies;
namespace Drivables{
 namespace TyreContactPartners{bool Ignores(const void*,const void*,const void*){return false;}}
 namespace RaceActorCollision{bool Ignores(unsigned,TESObjectREFR*){return false;}}
 namespace SeatOccupancy{bool IsSeatedOccupant(unsigned){return false;}}
 namespace OneBody{constexpr float kRestClearance=3.0f;bool IsHull(UInt32 id){return std::find(hulls.begin(),hulls.end(),id)!=hulls.end();}}
 bool IsRegisteredVehicleActor(TESObjectREFR*){return false;}
 constexpr unsigned kFunc_CdBodyRoot=0;
 TESObjectREFR*HkWorldObjGetParentRef(UInt8*owner){for(Body&b:bodies)if(owner==b.bytes)return &b.ref;return nullptr;}
}
namespace FlightQuery{
using UInt32=std::uint32_t;
''' + params + r''';
''' + collector + r'''
 static const void* s_collectorVtbl[3]{};
''' + classify + r'''
 FlightShell::Vec3 shapeMin{-45,-12,5},shapeMax{45,12,45};
 bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3&min,FlightShell::Vec3&max,bool=false,int=-1){Asked();min=shapeMin;max=shapeMax;return true;}
 //what each cast asked for
 struct Call{FlightShell::QueryShape shape;float margin;bool controller,posed;FlightShell::Vec3 min,max;};
 std::vector<Call> calls;
 //the body's box from its origin swept from start to end against each solid, its first meeting with each judged by the production classifier
 //with the normal of the face it entered by, a solid it starts inside met on the start track at the face it least overlaps
 bool Execute(TESObjectREFR*,const FlightShell::CastRequest&r,FlightShell::CastResult&out,const Params&p){Asked();out={};
  calls.push_back({r.shape,p.driveMargin,p.characterController,p.rotation!=nullptr,p.driveMin,p.driveMax});
  //a controller's phantom has no live shape and no pose of its own
  if(p.characterController&&(r.shape!=FlightShell::kShapeDriveEnvelope||!p.rotation||r.useLiveOrientation))return false;
  const float m=r.shape==FlightShell::kShapeDriveEnvelope?p.driveMargin:0.0f,half=std::fmax(std::fabs(p.driveMin.y),std::fabs(p.driveMax.y))+m;
  const float lo[3]={-half,p.driveMin.x-m,p.driveMin.z},hi[3]={half,p.driveMax.x+m,p.driveMax.z};
  const float a[3]={r.startPos.x,r.startPos.y,r.startPos.z},d[3]={r.endPos.x-r.startPos.x,r.endPos.y-r.startPos.y,r.endPos.z-r.startPos.z};
  alignas(16) unsigned char self[80]{};
  FixedCollector cast,start;cast.Prepare(r.kind,false,&p,self,7,1);start.Prepare(r.kind,true,&p,self,7,1);
  bodies.clear();bodies.reserve(solids.size());
  for(const Solid&s:solids){bodies.emplace_back();Body&b=bodies.back();b.ref.refID=s.ref;UInt8*other=b.bytes+16;
   b.bytes[0xE8]=hkpMotion::kMotionType_FixedRigid;*(SInt8*)(other+0x10)=-16;other[0x18]=1;*(UInt32*)(other+0x1C)=0x00010001;
   if(s.dynamic){b.bytes[0xE8]=1;*(UInt32*)(other+0x1C)=LAYER_PROPS;*(float*)(b.bytes+0x1AC)=s.mass>0?1.0f/s.mass:0.0f;}
   //an animal's body is a dynamic one, its carcass a ragdoll on the dead biped layer
   if(TESForm*f=LookupForm(s.ref);f&&f->actor){b.ref.actor=true;b.ref.typeID=f->typeID;b.ref.dead=f->dead;b.bytes[0xE8]=1;*(UInt32*)(other+0x1C)=f->dead?LAYER_DEADBIP:8;}
   if(s.phantom){other[0x18]=2;*(UInt32*)(other+0x1C)=12;}}
  for(size_t i=0;i<solids.size();++i){const Solid&s=solids[i];
   auto box=[&](float t,float*b0,float*b1){for(int k=0;k<3;++k){b0[k]=a[k]+d[k]*t+lo[k];b1[k]=a[k]+d[k]*t+hi[k];}};
   auto xs=[&](const float*b0,const float*b1){return b0[0]<s.x1&&b1[0]>s.x0;};
   auto ys=[&](const float*b0,const float*b1){return b0[1]<s.y1&&b1[1]>s.y0;};
   auto under=[&](const float*b0,const float*b1){return b0[2]<s.Top(b1[1])&&b1[2]>s.z0;};
   const float g=1/std::sqrt(1+s.grade*s.grade);
   HkCdPointView pt{};pt.cdBodyA=self;pt.cdBodyB=bodies[i].bytes+16;
   for(int n=0;n<=1200;++n){const float t=n/1200.0f;float b0[3],b1[3];box(t,b0,b1);
    if(!(xs(b0,b1)&&ys(b0,b1)&&under(b0,b1)))continue;
    float nx=0,ny=0,nz=0;
    if(!n){const float depth[4]={s.Top(b1[1])-b0[2],b1[1]-s.y0,b1[0]-s.x0,s.x1-b0[0]};int k=int(std::min_element(depth,depth+4)-depth);
     if(!k){ny=-s.grade*g;nz=g;}else if(k==1)ny=-1;else nx=k==2?-1:1;pt.fraction=-1;}
    else{float p0[3],p1[3];box((n-1)/1200.0f,p0,p1);
     if(!under(p0,p1)&&xs(p0,p1)&&ys(p0,p1)){ny=-s.grade*g;nz=g;}else if(!ys(p0,p1))ny=d[1]>0?-1:1;else nx=d[0]>0?-1:1;pt.fraction=t;}
    pt.normal[0]=nx;pt.normal[1]=ny;pt.normal[2]=nz;
    const float y=std::clamp(d[1]>=0?b1[1]:b0[1],s.y0,s.y1);
    pt.pos[0]=std::clamp(a[0]+d[0]*t,s.x0,s.x1)/FlightShell::kGameUnitsPerHavokPos;pt.pos[1]=y/FlightShell::kGameUnitsPerHavokPos;
    pt.pos[2]=std::clamp(b0[2],s.z0,s.Top(y))/FlightShell::kGameUnitsPerHavokPos;
    (n?cast:start).Classify(pt);break;}}
  out.valid=true;out.hasObstruction=cast.hasObstruction;out.obstructionRefID=cast.obstructionRefID;out.obstructionPoint=cast.obstructionPoint;
  out.obstructionFraction=cast.hasObstruction?cast.obstructionFrac:1;
  out.startOverlap=start.startOverlap;out.startRefID=start.startRefID;out.startPoint=start.startPoint;
  out.startNormal={start.supportNormal[0],start.supportNormal[1],start.supportNormal[2]};
  out.trafficVeto=start.trafficVeto||cast.trafficVeto;
  out.trafficRefID=start.trafficVeto?start.trafficRefID:cast.trafficRefID;
  out.trafficFraction=start.trafficVeto?start.trafficFrac:(cast.trafficVeto?cast.trafficFrac:1);
  out.rejectMask=cast.rejectMask|start.rejectMask;
  return true;}
}
namespace Drivables{
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8){return 37;}
 UInt32 GetPlayerVehicle(){return 0;}UInt32 RideVehicleForDriver(UInt32){return 0;}bool IsDrivableRef(UInt32){return false;}
 namespace Traffic{UInt32 RideOfRider(UInt32){return 0;}}
 namespace Hostility{bool RunDown(unsigned,unsigned target){return std::find(hostiles.begin(),hostiles.end(),target)!=hostiles.end();}}
 namespace JourneyPair{
  Identity Capture(unsigned id,unsigned base){return {id,base,epoch,ride};}
  TESObjectREFR*Resolve(const Identity&i){return i.world==epoch&&i.pointer==ride?ride:nullptr;}}
 namespace RideContinuation{Token Capture(Actor*,AnimData*,bool){Token t;t.generation=epoch;return t;}bool Current(const Token&t){return t.generation==epoch;}}
 namespace RideNavigationAccess{SceneQueries::Context RayContext(){return {};}SceneQueries::Context GroundContext(){return {};}}
 namespace SceneQueries{
  bool ProbeRay(const Context&,const RayRequest&r,const RayOutputs&out){Asked();
   const float a[3]={r.from.x,r.from.y,r.from.z},d[3]={r.to.x-r.from.x,r.to.y-r.from.y,r.to.z-r.from.z};
   float best=2;unsigned owner=0;
   for(const Solid&s:solids){if(s.phantom)continue;const float lo[3]={s.x0,s.y0,s.z0},hi[3]={s.x1,s.y1,s.z1};float t0=0,t1=1;bool through=true;
    for(int k=0;k<3&&through;++k){if(std::fabs(d[k])<1e-6f){through=a[k]>=lo[k]&&a[k]<=hi[k];continue;}
     float u=(lo[k]-a[k])/d[k],v=(hi[k]-a[k])/d[k];if(u>v)std::swap(u,v);t0=std::max(t0,u);t1=std::min(t1,v);through=t0<=t1;}
    if(through&&t0<best){best=t0;owner=s.ref;}}
   //the ground under everything
   if(d[2]<0&&a[2]>0&&-a[2]/d[2]<best){best=-a[2]/d[2];owner=0;}
   *out.fraction=best<=1?best:1;if(out.complete)*out.complete=true;if(out.ownerRefID)*out.ownerRefID=best<=1?owner:0;if(out.normal)*out.normal=NiVector3(0,-1,0);return best<=1;}
  bool ProbeNavmesh(const NiVector3&p,TESObjectCELL*){for(const Solid&s:holes)if(p.x>=s.x0&&p.x<=s.x1&&p.y>=s.y0&&p.y<=s.y1)return false;return true;}
  bool ProbeGroundSelected(const Context&,const GroundRequest&r,const GroundOutputs&out){Asked();
   const float x=r.position.x,y=r.position.y,top=r.position.z+r.policy->above;float best=0;
   float grade=0;for(const Solid&s:solids)if(!s.phantom&&x>=s.x0&&x<=s.x1&&y>=s.y0&&y<=s.y1&&s.Top(y)<=top&&s.Top(y)>best){best=s.Top(y);grade=s.grade;}
   *out.height=best;if(out.normal)*out.normal=NiVector3(0,-grade/std::sqrt(1+grade*grade),1/std::sqrt(1+grade*grade));return true;}
 }
}
namespace Drivables::JourneyNavigation {
''' + mount + "\n" + climb + r'''
}
'''
checks = r'''
using namespace Drivables;
static void Place(unsigned ref,float x0,float y0,float z0,float x1,float y1,float z1){solids.push_back({x0,y0,z0,x1,y1,z1,ref});TESForm f;f.refID=ref;forms.push_back(f);}
int main(){
 TESForm base;base.refID=2;TESObjectREFR bike;bike.refID=1;bike.baseForm=&base;bike.position={0,0,3};ride=&bike;
 Config horse;horse.livingMount=1;
 Config wheels;wheels.wheelRadF=wheels.wheelRadR=24.5f;wheels.travelF=wheels.travelR=14;
 assert(JourneyNavigation::ClimbAllowance(wheels)>JourneyNavigation::kMountClimb-10&&JourneyNavigation::ClimbAllowance(wheels)<35);
 const Lanes::Point target{0,600,0};
 auto cast=[&](const Config&config){LaneSweep::Hit hit;queries=0;assert(LaneSweep::Cast(&bike,3,config,35,nullptr,0,nullptr,target,false,hit)&&hit.complete);return hit;};
 for(const Config*config:{&horse,&wheels}){
  const char*name=config->livingMount?"mount":"hull";
  //open road
  solids.clear();forms.clear();assert(cast(*config).swept>=Lanes::kFar);
  //a barrier 58 tall sunk to stand 35 over the road
  Place(0x5000,-200,300,-23,200,340,35);
  {auto hit=cast(*config);assert(hit.ref==0x5000&&hit.swept<300&&hit.swept>300-EffectiveDynamicsFrontDistance(*config)-1);std::printf("%s: sunk barrier at %.0f, %u queries\n",name,hit.swept,queries);}
  //rubble under its step
  solids.clear();forms.clear();Place(0x5100,-200,300,-5,200,340,22);assert(cast(*config).swept>=Lanes::kFar);
  //the barrier's face on a slab that stands within its step of the face's top
  solids.clear();forms.clear();Place(0x5200,-200,260,-5,200,420,10);Place(0x5201,-200,300,-23,200,340,35);assert(cast(*config).swept>=Lanes::kFar);
  //a crest of ground it walks or rolls up and over
  solids.clear();forms.clear();
  for(int k=1;k<=20;++k){const float top=6.0f*(k<=10?k:21-k);Place(0x5300+k,-200,190+10.0f*k,-5,200,200+10.0f*k,top);}
  assert(cast(*config).swept>=Lanes::kFar);
  //the ride gone under any query ends the cast with nothing to use
  solids.clear();forms.clear();Place(0x5000,-200,300,-23,200,340,35);
  for(unsigned k=1;;++k){LaneSweep::Hit hit;unsigned at=0;queries=0;onQuery=[&](){if(++at==k)++epoch;};
   const bool done=LaneSweep::Cast(&bike,3,*config,35,nullptr,0,nullptr,target,false,hit);onQuery={};
   if(at<k){assert(done&&hit.ref==0x5000);break;}
   assert(!done);}
  std::printf("%s: rubble, a face on a slab and a crest stop nothing\n",name);}
 std::puts("lane sweep: a sunk barrier stops a mount and a hull alike, what they step or roll over does not");
 //swept as the pilot rides them, the shared test: the mount as a box of its own body cast as its controller would carry it, the hull as its own
 auto piloted=[&](const Config&config){LaneSweep::Hit hit;queries=0;FlightQuery::calls.clear();assert(LaneSweep::Cast(&bike,3,config,35,nullptr,0,nullptr,target,false,hit,true)&&hit.complete);return hit;};
 const float front=EffectiveDynamicsFrontDistance(horse);
 //a wall stops the mount's body where its muzzle meets it, the unpadded retry is its own body's slice, flank to flank and no longer than that, as a piloted hull's is
 solids.clear();forms.clear();Place(0x7000,-200,300,-23,200,340,120);
 {auto hit=piloted(horse);
  assert(hit.ref==0x7000&&hit.swept>300-front-1&&hit.swept<300-front+1);
  assert(FlightQuery::calls.size()==2&&FlightQuery::calls[0].controller&&FlightQuery::calls[0].posed&&FlightQuery::calls[0].margin>0);
  const auto&retry=FlightQuery::calls[1];
  assert(retry.shape==FlightShell::kShapeDriveEnvelope&&retry.margin==0&&retry.controller);
  assert(retry.min.x==-35&&retry.max.x==35&&retry.min.y==-35&&retry.max.y==35&&front>35&&EffectiveDynamicsRearDistance(horse)>35);
  assert(retry.max.z-retry.min.z==JourneyNavigation::kMountTop-JourneyNavigation::kMountClimb);
  std::printf("mount body: wall at %.0f, %u queries\n",hit.swept,queries);
  hit=piloted(wheels);assert(hit.ref==0x7000&&FlightQuery::calls.size()==2&&FlightQuery::calls[1].shape==FlightShell::kShapeDriveEnvelope&&FlightQuery::calls[1].margin==0&&!FlightQuery::calls[1].controller);
  assert(FlightQuery::calls[1].max.x==-FlightQuery::calls[1].min.x&&FlightQuery::calls[1].max.x<=35&&FlightQuery::calls[1].min.z>=0);}
 //a post only the padding reaches stops neither, the mount's retry clears it with its own box
 for(const Config*config:{&horse,&wheels}){const float flank=config->livingMount?35:12;
  solids.clear();forms.clear();Place(0x7100,flank+2,300,-23,flank+30,340,120);auto hit=piloted(*config);assert(hit.swept>=Lanes::kFar&&FlightQuery::calls.size()==2);}
 //a slab of road lying tilted 10 degrees, its far end standing 44 over the road: walkable, so ground for both, whatever height they meet it at
 solids.clear();forms.clear();Place(0x7200,-200,250,-20,200,500,0);solids.back().grade=std::tan(10*3.14159265f/180);
 for(const Config*config:{&horse,&wheels}){auto hit=piloted(*config);assert(hit.swept>=Lanes::kFar);
  assert(FlightQuery::calls.size()==1);}
 //the same slab with a 60 tall face standing on it stops both at the face
 Place(0x7201,-200,400,-20,200,420,60);
 for(const Config*config:{&horse,&wheels}){auto hit=piloted(*config);assert(hit.ref==0x7201);}
 //a road lip of 23 the mount walks up onto, from the road and from standing at it; one of 37 it does not
 solids.clear();forms.clear();Place(0x7300,-200,300,-5,200,900,23);
 assert(piloted(horse).swept>=Lanes::kFar);
 bike.position.y=250;assert(piloted(horse).swept>=Lanes::kFar);bike.position.y=0;
 solids.clear();forms.clear();Place(0x7301,-200,300,-5,200,400,37);
 {auto hit=piloted(horse);assert(hit.ref==0x7301&&hit.swept<300-front+1);}
 //a chord whose end stands on top of a ledge is swept rising onto it, so the ledge reads lower than it stands
 solids.clear();forms.clear();Place(0x7302,-200,300,-5,200,900,37);
 std::printf("mount body: a 37 ledge the chord ends on top of, %s\n",piloted(horse).swept<Lanes::kFar?"stopped":"passed");
 //the lanes' scene swept as the pilot rides: each steps or rolls what the lanes let it, rubble under that and a face within it of the slab it stands on stop neither
 for(const Config*config:{&horse,&wheels}){const bool mount=config->livingMount;
  solids.clear();forms.clear();Place(0x5000,-200,300,-23,200,340,35);assert(piloted(*config).ref==0x5000);
  solids.clear();forms.clear();Place(0x5100,-200,300,-5,200,340,22);assert(piloted(*config).swept>=Lanes::kFar);
  solids.clear();forms.clear();Place(0x5200,-200,260,-5,200,420,10);Place(0x5201,-200,300,-23,200,340,35);assert(piloted(*config).swept>=Lanes::kFar);
  solids.clear();forms.clear();for(int k=1;k<=20;++k){const float top=6.0f*(k<=10?k:21-k);Place(0x5300+k,-200,190+10.0f*k,-5,200,200+10.0f*k,top);}
  assert(piloted(*config).swept>=Lanes::kFar);
  //a fence thinner than the reach of any probe past it, and a barrier whose low skirt it meets first: each taller than its step from the ground it stands on, each in its way
  solids.clear();forms.clear();Place(0x5400,-200,300,-5,200,304,80);
  {auto hit=piloted(*config);assert(hit.ref==0x5400&&hit.swept<300);}
  solids.clear();forms.clear();Place(0x5500,-200,300,-5,200,360,mount?25.0f:6.0f);Place(0x5500,-200,320,-5,200,340,mount?57.0f:40.0f);
  {auto hit=piloted(*config);assert(hit.ref==0x5500&&hit.swept<320);}
  //a road that has climbed as far over the cast's own line as the body lets ground pass under it, then a slab's lip of 6: the ground short of the lip is read from where the lip was met, a step for both
  const float risen=2*(mount?JourneyNavigation::kMountClimb:JourneyNavigation::ClimbAllowance(*config))+1.5f;
  solids.clear();forms.clear();Place(0x5600,-200,60,-20,200,200,0);solids.back().grade=risen/140;Place(0x5601,-200,200,-20,200,300,risen);Place(0x5602,-200,300,-20,200,420,risen+6);
  {auto hit=piloted(*config);std::printf("%s: a lip of 6 on a road %.0f over the cast's line, %s\n",mount?"mount":"hull",risen,hit.swept<Lanes::kFar?"stopped":"stepped");assert(hit.swept>=Lanes::kFar);}
  //a slab's edge bevelled too steep to stand on: the ground before the bevel is what it stands on, a top within its step of that is stepped and a taller one stands in its way
  const float reach=mount?JourneyNavigation::kMountClimb:JourneyNavigation::ClimbAllowance(*config);
  for(const float top:{reach-4,reach+12}){solids.clear();forms.clear();Place(0x5700,-200,300,-20,200,300+top/2,0);solids.back().grade=2;Place(0x5701,-200,300+top/2,-20,200,520,top);
   auto hit=piloted(*config);std::printf("%s: a bevelled edge %.0f tall, %s\n",mount?"mount":"hull",top,hit.swept<Lanes::kFar?"stopped":"stepped");assert((hit.swept<Lanes::kFar)==(top>reach));}
  //a heap whose faces leave no ground to stand on for a tread and more before its top: judged from the ground the cast rode in on
  for(const float top:{reach-4,reach+12}){solids.clear();forms.clear();Place(0x5800,-200,300,-20,200,300+top/2+30,0);solids.back().grade=top/(top/2+30)<1.3f?1.3f:top/(top/2+30);Place(0x5801,-200,300+top/2+30,-20,200,560,top);
   solids[0].y1=300+top/1.3f;solids[1].y0=solids[0].y1;
   auto hit=piloted(*config);std::printf("%s: a heap %.0f tall with no ground before its top, %s\n",mount?"mount":"hull",top,hit.swept<Lanes::kFar?"stopped":"stepped");assert((hit.swept<Lanes::kFar)==(top>reach));}}
 std::puts("lane sweep: a piloted body takes its ground afresh at a step and never passes a thin fence or a barrier by its skirt");
 std::puts("lane sweep: the mount's body box stops at a wall and keeps its size unpadded, walks a 10 degree slab and a 23 lip, the hull rolls the slab");
 //the logged brahmin: alive it is pressed past and named, its carcass lying in the road stops the hull and is no person to wait for
 solids.clear();forms.clear();Place(0x7400,-60,300,-5,60,400,60);forms.back().actor=true;forms.back().typeID=kFormType_Creature;
 {auto hit=piloted(wheels);assert(hit.swept>=Lanes::kFar&&hit.passed==0x7400&&hit.passedBy==3);}
 forms.back().dead=true;
 {auto hit=piloted(wheels);assert(hit.ref==0x7400&&!hit.person&&hit.swept<300);}
 std::puts("lane sweep: a living animal is pressed past and named, its carcass stops the hull");
 //in the lanes a carcass is an animal pressed past, as it was before the pilot's sweep
 {LaneSweep::Hit hit;assert(LaneSweep::Cast(&bike,3,wheels,35,nullptr,0,nullptr,target,false,hit)&&hit.complete&&hit.swept>=Lanes::kFar&&hit.passed==0x7400&&hit.passedBy==3);}
 std::puts("lane sweep: the lanes press past a carcass as before");
 //the logged trigger box across the road: a sensor the classifier lets a piloted mount and hull through, met by the lanes' hull and passed only as ground it rolls over
 solids.clear();forms.clear();Place(0x4B001DD9,-200,300,-50,200,500,150);solids.back().phantom=true;
 for(const Config*config:{&horse,&wheels}){auto hit=piloted(*config);assert(hit.swept>=Lanes::kFar&&!hit.passed);}
 {LaneSweep::Hit hit;assert(LaneSweep::Cast(&bike,3,wheels,35,nullptr,0,nullptr,target,false,hit)&&hit.complete&&hit.swept>=Lanes::kFar&&hit.passed==0x4B001DD9&&hit.passedBy==1);}
 //what stops a piloted ride carries where it was met
 Place(0x7000,-200,300,-23,200,340,120);
 for(const Config*config:{&horse,&wheels}){auto hit=piloted(*config);assert(hit.ref==0x7000&&std::fabs(hit.point.y-300)<1&&hit.point.z>0);}
 std::puts("lane sweep: a trigger is a sensor to a piloted ride, the lanes' hull meets it as before, a wall's hit carries its place");
 //a level table top the box's upper half starts in: the ground a mount stands on is looked for under it and never on the top over its back, the top stands in its way
 for(const Config*config:{&horse,&wheels}){const float top=config->livingMount?80:40;solids.clear();forms.clear();Place(0xFFE1D,-200,-200,top-10,200,200,top);auto hit=piloted(*config);
  std::printf("%s body starting under a table top: %s, passed %08X by %u\n",config->livingMount?"mount":"hull",hit.swept<Lanes::kFar?"stopped":"let by",hit.passed,hit.passedBy);
  assert(!config->livingMount||(hit.ref==0xFFE1D&&hit.swept<1&&!hit.passed));}
 //a line of points against the navmesh: the first off it after one on it
 TESObjectCELL cell;Lanes::Point line[8];for(int k=0;k<8;++k)line[k]={0,50.0f*k,0};
 assert(LaneSweep::Floor(&bike,line,8)==8);
 bike.parentCell=&cell;holes.clear();assert(LaneSweep::Floor(&bike,line,8)==8);
 holes.push_back({-40,140,0,40,260,0,0});assert(LaneSweep::Floor(&bike,line,8)==3);
 //a line that starts in a hole runs out of it, and stops at the next
 holes.clear();holes.push_back({-40,-10,0,40,110,0,0});assert(LaneSweep::Floor(&bike,line,8)==8);
 holes.push_back({-40,290,0,40,400,0,0});assert(LaneSweep::Floor(&bike,line,8)==6);
 std::puts("lane sweep: a line is carried as far as it leaves the navmesh, one that starts off it once it has come onto it");
 //a lighter vehicle hull is never batted aside as a loose body in a piloted sweep
 s_cfgGlobal.looseBodyMassRatio=0.5f;
 Config heavyHorse=horse;heavyHorse.mass=1000.0f;
 solids.clear();forms.clear();hulls={0x8100};hostiles.clear();
 Place(0x8100,-60,300,-5,60,380,60);solids.back().dynamic=true;solids.back().mass=100.0f;
 {auto hit=piloted(heavyHorse);assert(hit.ref==0x8100&&hit.swept<300);}
 //a non-vehicle dynamic prop of the same light mass is still batted aside
 hulls.clear();
 {auto hit=piloted(heavyHorse);assert(hit.swept>=Lanes::kFar&&hit.ref==0);}
 //a hostile actor cleared by Hostility::RunDown clears both obstruction and start overlap so the sweep does not brake
 solids.clear();forms.clear();hulls.clear();hostiles={0x8200};
 Place(0x8200,-60,300,-5,60,380,80);forms.back().actor=true;forms.back().typeID=42;
 {auto hit=piloted(wheels);assert(hit.swept>=Lanes::kFar&&hit.ref==0);}
 solids.clear();forms.clear();
 Place(0x8200,-60,-10,-5,60,60,80);forms.back().actor=true;forms.back().typeID=42;
 {auto hit=piloted(wheels);assert(hit.swept>=Lanes::kFar&&hit.ref==0);}
 hostiles.clear();
 std::puts("lane sweep: piloted sweeps stop for lighter vehicle hulls and run down hostile actors");
}
'''
if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
        cpp.write_text(fixture + source + checks, encoding="utf-8")
        for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar", "-Wno-changes-meaning", *flags, "-I", str(root), str(cpp), "-o", str(exe)],
                           check=True)
            subprocess.run([str(exe)], check=True)

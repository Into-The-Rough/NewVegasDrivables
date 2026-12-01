"""Run journey controls and the production contact classifier on generated roads."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/JourneyNavigation.cpp").read_text()
source = source[source.index("\tbool GroundedPosition("):source.index("\tstatic bool ClearTo(")] + source[source.index("\tfloat ClimbAllowance("):]
query = (root / "drivables/FlightQuery.h").read_text()
params = query[query.index("\tstruct Params"):query.index("\n\t//pipeline hkpCdPoint")]
collector_source = (root / "drivables/FlightQuery.cpp").read_text()


def block(text, marker):
    start = text.index(marker)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


collector = "\n".join(block(query, marker) + ";" for marker in
                      ["\tstruct HkCdPointView", "\tstruct FixedCollector"])
collector += "\nstatic const void* s_collectorVtbl[3]{};\n"
collector += block(collector_source, "\tvoid FixedCollector::Prepare") + "\n"
collector += block(collector_source, "\tvoid FixedCollector::Classify") + "\n"
result_copy = collector_source[collector_source.index("\t\tout.valid = true;", collector_source.index("bool Execute(")):
                               collector_source.index("\n\t\tLARGE_INTEGER t1;", collector_source.index("bool Execute("))]
ini = configparser.ConfigParser(interpolation=None)
ini.read(root / "config/NewVegasDrivables.ini")
bike = ini["Vehicle3"]
assert bike["sForm"] == "New Vegas Drivables.esm|000AE6"
settings = {
    "bicycle": bike.getint("bBicycle"),
    "motorcycle": bike.getint("bMotorcycle", fallback=0),
    "dynamicsHalfTrack": bike.getfloat("fDynamicsHalfTrack"),
    "wheelRadF": bike.getfloat("wheelRadiusUnitF"),
    "wheelRadR": bike.getfloat("wheelRadiusUnitR"),
    "travelF": bike.getfloat("springTravelF"),
    "travelR": bike.getfloat("springTravelR"),
    "dynamicsFrontDistance": bike.getfloat("fDynamicsFrontDistance"),
    "dynamicsRearDistance": bike.getfloat("fDynamicsRearDistance"),
}
fixture = r'''
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <cstdint>
#include <vector>
#include "drivables/Config.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TravelStopCore.h"
#include "drivables/RideBraking.h"
#include "drivables/UnderFire.h"
#include "drivables/HorseGaitPolicy.h"
#include "drivables/LivingMount.h"
#include "dynamics/FormationPeople.h"
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm{unsigned refID=0;bool GetIsReference(){return true;}};
struct TESObjectCELL{};
unsigned actorRef=0;
struct TESObjectREFR:TESForm{TESForm*baseForm=nullptr;TESObjectCELL*parentCell=nullptr;NiVector3 position,rotation;bool IsActor(){return refID&&refID==actorRef;}};
struct Actor:TESObjectREFR{};
struct hkMatrix3x4{float cr[3][4];};
using SInt8=std::int8_t;
#define _finite std::isfinite
struct hkpMotion{enum{kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};};
constexpr unsigned LAYER_CHARCONTROLLER=30,LAYER_DEADBIP=29,LAYER_DOORDETECTION=34;
TESObjectREFR*contactRef=nullptr;
namespace Drivables{
 namespace Traffic { UnderFire::Response response=UnderFire::kUnrolled; UnderFire::Response UnderFireResponse(unsigned){return response;} unsigned trafficRider=0,trafficRide=0; UInt32 RideOfRider(UInt32 r){return r&&r==trafficRider?trafficRide:0;} }
 constexpr unsigned kFunc_CdBodyRoot=0;
 namespace TyreContactPartners{bool Ignores(const void*,const void*,const void*){return false;}}
 namespace RaceActorCollision{bool Ignores(unsigned,TESObjectREFR*){return false;}}
 TESObjectREFR*HkWorldObjGetParentRef(UInt8*){return contactRef;}
 namespace SeatOccupancy {bool IsSeatedOccupant(unsigned){return false;}}
 bool IsRegisteredVehicleActor(TESObjectREFR*){return false;}
}
bool IsParkedHullRefID(unsigned){return false;}
template<class T>T ThisCall(unsigned,void*value){return static_cast<T>(value);}
bool AnomalyWindow(){return false;}
void Log(const char*,...){}
#include "dynamics/FlightShellTypes.h"
#include "dynamics/LooseBody.h"
#include "drivables/JourneyPair.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/RoadsideGround.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/WanderPeople.h"
#include "drivables/RideApi.h"
#include "drivables/OneBody.h"
#include "dynamics/RecoveryPlacement.h"
#include "dynamics/MineKeepOut.h"
unsigned hullObstacle=0,wreck=0,groundOwner=0;float groundRoof=0;
unsigned occupiedVehicle=0,pendingVehicle=0;
namespace Drivables::OneBody{bool IsHull(UInt32 id){return id&&id==hullObstacle;}}
namespace FlightQuery{
using UInt32=std::uint32_t;
''' + params + collector + r'''
void CollectedEdge(const FlightShell::CastRequest&r,const Params&params,float z,float normalZ,bool blocked,
 FlightShell::CastResult&out){
 alignas(16) UInt8 self[80]{},body[512]{};UInt8*other=body+16;
 *reinterpret_cast<SInt8*>(other+0x10)=-16;other[0x18]=1;body[0xE8]=hkpMotion::kMotionType_FixedRigid;
 *reinterpret_cast<UInt32*>(other+0x1C)=0x12340001;
 TESObjectREFR edge;edge.refID=0x864BF;contactRef=&edge;
 FixedCollector castCol,startCol;auto*startPtr=&startCol;
 castCol.Prepare(r.kind,false,&params,self,7,1);startCol.Prepare(r.kind,true,&params,self,7,1);
 HkCdPointView pt{};pt.cdBodyA=self;pt.cdBodyB=other;pt.fraction=.1f;
 float dx=r.endPos.x-r.startPos.x,dy=r.endPos.y-r.startPos.y,length=std::hypot(dx,dy);
 pt.normal[0]=-dx/length;pt.normal[1]=-dy/length;pt.normal[2]=normalZ;
 pt.pos[0]=(r.startPos.x+dx*.1f)/FlightShell::kGameUnitsPerHavokPos;
 pt.pos[1]=(r.startPos.y+dy*.1f)/FlightShell::kGameUnitsPerHavokPos;
 pt.pos[2]=z/FlightShell::kGameUnitsPerHavokPos;
 if(blocked){castCol.Classify(pt);assert(castCol.hasObstruction);}
 *reinterpret_cast<UInt32*>(other+0x1C)=0x00070001;castCol.Classify(pt);
''' + result_copy + r'''
 contactRef=nullptr;
}
bool GroundAtStart(bool predicted,bool placed,float w){
 alignas(16) UInt8 self[80]{},body[512]{};UInt8*other=body+16;
 *reinterpret_cast<SInt8*>(other+0x10)=-16;other[0x18]=1;body[0xE8]=hkpMotion::kMotionType_FixedRigid;
 *reinterpret_cast<UInt32*>(other+0x1C)=0x00010011;
 TESObjectREFR piece;piece.refID=0x864BF;contactRef=placed?&piece:nullptr;
 Params params;params.driveSurface=true;params.predictedAttitude=predicted;params.supportMinNormalZ=.7f;
 params.driveDirection={1,0,0};
 FixedCollector castCol;castCol.Prepare(FlightShell::kCastRouteSegment,false,&params,self,7,1);
 HkCdPointView pt{};pt.cdBodyA=self;pt.cdBodyB=other;pt.fraction=w;pt.normal[2]=-1;
 castCol.Classify(pt);contactRef=nullptr;
 return castCol.hasObstruction;
}
}
TESObjectREFR*bicycle=nullptr;
Actor*actor=nullptr;
unsigned epoch=1,casts=0,probes=0,exactCasts=0;
bool supported=true,shapeReady=true,queryReady=true,falsePositive=false,refinementReady=true;
bool groundMissingLeft=false;
//the ground this far from the ride lies that much lower, water stands at that level
float pitNear=0,pitFar=0,pitDrop=0,waterLevel=-1e9f;
float roadZ=0,normalZ=1,groundRange=1e9f,stepHeight=0,edgeNormalZ=.49f,expectedLift=0,midRise=0,obstacleTop=1000;
unsigned topProbes=0,rays=0;
bool rayReady=true,rayObstacle=false,overrideRay=false;
float rayFraction=1,rayDistance=30,rayAcross=0,rayHalfWidth=200,rayHeight=300,groundSlope=0;
FlightShell::CastResult castResult;
std::function<void(const FlightShell::CastRequest&,FlightShell::CastResult&)> sceneCast;
std::function<float(float)> terrainHeight;
bool terrainGroundMissing=false, terrainQueryMissing=false;
unsigned terrainWall=0, stopAfterGround=0;

std::function<void()> onShape,onGround,onCast,onExact,onRay,onHostility,onCentre;
//a scene answering body rays: the struck owner and its fraction, or no hit
std::function<bool(const NiVector3&,const NiVector3&,float&,unsigned&)> rayScene;
//world bounds of the bodies the scene holds, by reference
std::function<bool(unsigned,FlightShell::Vec3&,FlightShell::Vec3&)> bodyBounds;
TESObjectREFR lookedUp;
TESForm*LookupForm(unsigned id){lookedUp.refID=id;return &lookedUp;}
void Run(std::function<void()>&f){if(f){auto c=f;f={};c();}}
float FloorAt(const NiVector3& p){return roadZ+groundSlope*((p.x-bicycle->position.x)*std::sin(bicycle->rotation.z)
 +(p.y-bicycle->position.y)*std::cos(bicycle->rotation.z));}
namespace FlightQuery{
 bool ReadShapeAabb(TESObjectREFR*ref,FlightShell::Vec3&min,FlightShell::Vec3&max,bool world=false,int=-1){
  if(world)return bodyBounds&&bodyBounds(ref->refID,min,max);
  min=terrainHeight?FlightShell::Vec3{-220,-80,21}:FlightShell::Vec3{-45,-12,5};max=terrainHeight?FlightShell::Vec3{186,80,133}:FlightShell::Vec3{45,12,45};Run(onShape);return shapeReady;}
 bool ReadShapeCorners(TESObjectREFR*ref,FlightShell::Vec3*out){FlightShell::Vec3 low,high;
  if(!bodyBounds||!bodyBounds(ref->refID,low,high))return false;
  for(unsigned c=0;c<8;++c){out[c]={c&1?high.x:low.x,c&2?high.y:low.y,c&4?high.z:low.z};}
  return true;}
 bool Execute(TESObjectREFR*,const FlightShell::CastRequest&r,FlightShell::CastResult&out,const Params&p){
  ++casts;assert(p.driveSurface&&p.excludeRefID[0]==2&&p.excludeRefID[1]==0&&p.excludeRefID[2]==0);
  if(terrainHeight){
   bool exact=r.shape==FlightShell::kShapeExactLive;if(exact)++exactCasts;
   assert(r.kind==FlightShell::kCastRouteSegment&&p.rotation&&p.predictedAttitude);
   out={};out.valid=true;
   float run=r.endPos.y-r.startPos.y;
   for(float distance=0;distance<=run;distance+=4){
    float t=distance/run, y=r.startPos.y+distance+186;
    float floor=r.startPos.z+(r.endPos.z-r.startPos.z)*t+21+186*p.rotation->cr[0][2];
    if(terrainHeight(y)>floor){out.hasObstruction=true;out.obstructionFraction=t;
     out.obstructionPoint={0,y,terrainHeight(y)};out.obstructionNormal={0,-.94f,.34f};
     out.obstructionRefID=terrainWall;break;}
   }
   if(exact)Run(onExact);
   Run(onCast);return !terrainQueryMissing;
  }
  //the swept hull starts above the wheels' climb allowance, measured from the probed ground
  float base=roadZ+Drivables::OneBody::kRestClearance+expectedLift;
  assert(std::fabs(r.endPos.z-base)<.5f||std::fabs(r.endPos.z-(base+midRise))<.5f);
  assert(std::fabs(r.startPos.z-(bicycle->position.z+expectedLift))<.5f||std::fabs(r.startPos.z-base)<.5f||std::fabs(r.startPos.z-(base+midRise))<.5f);
  assert(r.kind==FlightShell::kCastRouteSegment&&!r.useLiveOrientation&&p.rotation);
  //the swept hull faces along its part and pitches with the ground beneath it
  {float dx=r.endPos.x-r.startPos.x,dy=r.endPos.y-r.startPos.y,run=std::hypot(dx,dy);const float*f=p.rotation->cr[0];
   assert(std::fabs(f[0]*dy-f[1]*dx)<.01f*run&&f[0]*dx+f[1]*dy>0);
   float rise=r.endPos.z-r.startPos.z;if(std::fabs(r.startPos.z-(bicycle->position.z+expectedLift))>.5f)
    assert(std::fabs(f[2]/std::hypot(f[0],f[1])-rise/run)<.01f);}
  bool exact=r.shape==FlightShell::kShapeExactLive;
  if(exact){++exactCasts;assert(p.driveMargin==0);}
  else assert(r.shape==FlightShell::kShapeDriveEnvelope&&p.driveMargin>0&&p.driveMin.y==-12&&p.driveMax.y==12);
  out=castResult;if(exact&&falsePositive){out={};out.valid=true;}
  if(sceneCast)sceneCast(r,out);
  //a kerb face is only a contact when its top rises above the swept hull's bottom
  if(stepHeight>0&&roadZ+stepHeight>std::fmin(r.startPos.z,r.endPos.z)+p.driveMin.z){
   CollectedEdge(r,p,roadZ+stepHeight,edgeNormalZ,true,out);
   out.rejectMask|=castResult.rejectMask;out.trafficVeto|=castResult.trafficVeto;out.trafficFraction=castResult.trafficFraction;}
  out.rejectMask|=FlightShell::kReject_SourceGroup;
  if(exact)Run(onExact);
  Run(onCast);return queryReady&&(!exact||refinementReady);}
}
namespace Drivables{
 namespace PatrolRoads{unsigned generation=1;unsigned Generation(){return generation;}}
 namespace LaneRuntime{
  unsigned ridden=0,stuck=0;
  bool Located(unsigned id){return id&&id==ridden;}bool Standing(unsigned id){return id&&id==stuck;}
 }
 namespace RiderJourneys{unsigned stood=0;bool Stood(unsigned id){return id&&id==stood;}}
 namespace PatrolDetour{unsigned stood=0;bool Stood(unsigned id){return id&&id==stood;}}
 unsigned VehicleFilterInfo(TESObjectREFR*,unsigned){return 37;}
 namespace JourneyPair{
 Identity Capture(unsigned id,unsigned base){return {id,base,epoch,id==1?bicycle:actor};}
 TESObjectREFR*Resolve(const Identity&i){TESObjectREFR*now=i.id==1?bicycle:actor;return i.world==epoch&&now==i.pointer?now:nullptr;}
 }
 namespace RideContinuation{
 Token Capture(Actor*,AnimData*,bool){Token t;t.generation=epoch;return t;}
 bool Current(const Token&t){return t.generation==epoch;}
 }
 namespace SceneQueries{
 bool ProbeRay(const Context&,const RayRequest&r,const RayOutputs&out){
  ++rays;assert(r.filterInfo==37&&r.ignoreA==1&&r.ignoreB==2&&r.ignoreActors);
  //a mount's rays run on its low line, at what it steps up over the floor, or on its top line
  auto line=[](const NiVector3&p){const float over=p.z-FloorAt(p)-OneBody::kRestClearance;
   return std::fabs(over-JourneyNavigation::kMountSweepLift)<.5f||std::fabs(over-JourneyNavigation::kMountSweepTop)<.5f;};
  assert(line(r.from)&&line(r.to));
  if(rayScene){float f=1;unsigned owner=0;bool hit=rayScene(r.from,r.to,f,owner);
   *out.fraction=hit?f:1;*out.complete=rayReady;*out.ownerRefID=hit?owner:0;*out.normal={0,-1,0};Run(onRay);return hit;}
  float s=std::sin(bicycle->rotation.z),c=std::cos(bicycle->rotation.z);
  float fromAlong=(r.from.x-bicycle->position.x)*s+(r.from.y-bicycle->position.y)*c;
  float toAlong=(r.to.x-bicycle->position.x)*s+(r.to.y-bicycle->position.y)*c;
  float f=(rayDistance-fromAlong)/(toAlong-fromAlong);
  float x=r.from.x+(r.to.x-r.from.x)*f-bicycle->position.x;
  float y=r.from.y+(r.to.y-r.from.y)*f-bicycle->position.y;
  float z=r.from.z+(r.to.z-r.from.z)*f-roadZ;
  bool hit=rayObstacle&&f>=0&&f<=1&&std::fabs(x*c-y*s-rayAcross)<=rayHalfWidth&&z<rayHeight;
  *out.fraction=overrideRay?rayFraction:(hit?f:1);*out.complete=rayReady;
  *out.ownerRefID=hit?0x12345:0;*out.normal={-s,-c,0};Run(onRay);return hit;}
 bool ProbeGroundSelected(const Context&,const GroundRequest&r,const GroundOutputs&out){
  if(terrainHeight){
   ++probes;*out.height=terrainHeight(r.position.y);*out.normal={0,0,1};
   if(out.ownerRefID)*out.ownerRefID=terrainWall;
   Run(onGround);if(stopAfterGround&&!--stopAfterGround)++epoch;return !terrainGroundMissing;
  }
  //an obstruction's top read from above: a kerb's own height, anything else stands as tall as the test says
  if(r.policy&&r.policy->above>300){++topProbes;assert(r.ignoreA==bicycle);
   *out.height=roadZ+(stepHeight>0?stepHeight:obstacleTop);*out.normal={0,0,1};return queryReady;}
  ++probes;assert(r.ignoreA==bicycle&&r.policy->ignoreWater);
  assert(!r.ignoreB||r.ignoreB==actor||(groundOwner&&r.ignoreB->refID==groundOwner));
  bool beneath=groundOwner&&r.ignoreB&&r.ignoreB->refID==groundOwner;
  bool mid=(probes-1)%3==0;
  float away=std::hypot(r.position.x-bicycle->position.x,r.position.y-bicycle->position.y);
  *out.height=FloorAt(r.position)+(mid?midRise:0)+(beneath?0:groundRoof)-(pitFar>pitNear&&away>=pitNear&&away<=pitFar?pitDrop:0);*out.normal={0,0,normalZ};Run(onGround);
  if(out.ownerRefID)*out.ownerRefID=beneath?0:groundOwner;
  return supported&&!(groundMissingLeft&&r.position.x<0)
   &&std::hypot(r.position.x-bicycle->position.x,r.position.y-bicycle->position.y)<=groundRange;}
 }
 namespace SceneQueries{bool ProbeWaterHeight(const NiVector3&,TESObjectCELL*,float&height){height=waterLevel;return waterLevel>-1e8f;}}
 namespace RideNavigationAccess{SceneQueries::Context GroundContext(){return {};}SceneQueries::Context RayContext(){return {};}}
 unsigned RideDriverForVehicle(unsigned){return 0;}
 bool RideVehicleRidden(UInt32 id){return id&&id==occupiedVehicle;}
 unsigned saddleRider=0,saddleRide=0;UInt32 RideVehicleForDriver(UInt32 r){return r&&r==saddleRider?saddleRide:0;}
 unsigned RideStateForVehicle(unsigned id){return id&&id==pendingVehicle?kState_Pending:kState_None;}
 unsigned hostileTraffic=0;
 namespace Hostility{bool RunDown(unsigned,unsigned actor){Run(onHostility);return actor&&actor==hostileTraffic;}}
 namespace TrafficLeftovers{unsigned onFoot=0;bool Tracks(unsigned id){return id&&id==onFoot;}}
 namespace RiderStepsAside{unsigned asked=0;NiVector3 vergeAsked;void Ask(UInt32 id,const NiVector3& verge){asked=id;vergeAsked=verge;}}
 //the bodies a read of the people about the ride finds, where each case puts them
 namespace WanderPeople{std::vector<Body> bodies;unsigned reads=0;float reached=0;std::function<void()> onRead;
  unsigned Bodies(Body*out,unsigned capacity,TESObjectREFR*ride,unsigned rider,float reach){
   ++reads;reached=reach;assert(ride==bicycle&&rider==2&&capacity>=bodies.size());
   unsigned n=0;for(const auto&b:bodies)out[n++]=b;Run(onRead);return n;}}
 //the live mines a gather would have read, put where each case wants them
 namespace MineHazards{MineKeepOut::Mine mines[MineKeepOut::kMaxMines];unsigned count=0;
  MineKeepOut::Cut Nearest(TESObjectREFR*,const RoadSectionFollow::Point&from,const RoadSectionFollow::Point&mid,const RoadSectionFollow::Point&target,float halfWidth){
   return MineKeepOut::Nearest(from,mid,target,halfWidth,0,mines,count);}}
}
namespace Drivables::JourneyNavigation{
'''
checks = r'''
int main(int argc,char**argv){assert(argc==2);using namespace Drivables;using namespace RoadSectionFollow;
 //the verge a rider on foot is sent to lies a body's room past the strip's edge, on the side he stands nearer, at his own height
 {Route north;for(unsigned i=0;i<8;++i)north.nodes.push_back({{0,i*150.0f,0},180,35,5,true});assert(!Prepare(north));
  NiVector3 right=JourneyNavigation::Verge(north,0,NiVector3(50,300,7)),left=JourneyNavigation::Verge(north,0,NiVector3(-50,300,7));
  assert(std::fabs(right.x-240)<.5f&&std::fabs(right.y-300)<.5f&&right.z==7&&std::fabs(left.x+240)<.5f&&std::fabs(left.y-300)<.5f);}
 TESForm base;TESObjectREFR bike;Actor rider;bike.refID=1;rider.refID=2;bike.baseForm=rider.baseForm=&base;bicycle=&bike;actor=&rider;
 Config config;
''' + "\n".join(f" config.{key}={value};" for key, value in settings.items()) + r'''
 assert(config.bicycle&&!config.motorcycle&&config.dynamicsHalfTrack==0);
 auto reset=[](){++epoch;casts=probes=exactCasts=topProbes=rays=hullObstacle=0;rayObstacle=overrideRay=false;rayReady=true;
  rayFraction=1;rayDistance=30;rayAcross=0;rayHalfWidth=200;rayHeight=300;groundSlope=0;
  obstacleTop=1000;normalZ=1;groundRange=1e9f;shapeReady=queryReady=supported=refinementReady=true;
  falsePositive=false;stepHeight=0;midRise=0;edgeNormalZ=.49f;castResult={};castResult.valid=true;groundOwner=0;groundRoof=0;
  pitNear=pitFar=pitDrop=0;waterLevel=-1e9f;MineHazards::count=0;WanderPeople::bodies.clear();WanderPeople::reads=0;};
 //a road-posed hull reported inside the slope it stands on at the cast's start is the pose's error, a placed piece or a later hit still stops
 assert(!FlightQuery::GroundAtStart(true,false,0)&&FlightQuery::GroundAtStart(true,true,0));
 assert(FlightQuery::GroundAtStart(true,false,.2f)&&FlightQuery::GroundAtStart(false,false,0));
 float climb=JourneyNavigation::ClimbAllowance(config);
 assert(std::fabs(climb-(config.travelF+.5f*config.wheelRadF))<.01f&&climb>20);
 expectedLift=climb-5;
 auto ground=[&](NiVector3&at){return JourneyNavigation::GroundedPosition(&bike,&rider,config,0,at);};
 reset();NiVector3 at(24665,-33497,6954.8f);roadZ=6968.3f;
 assert(ground(at)&&probes==3&&std::fabs(at.z-6971.3f)<.01f);
 reset();at.z=6954.8f;supported=false;assert(!ground(at)&&at.z==6954.8f&&probes==1);
 reset();normalZ=.5f;assert(!ground(at)&&at.z==6954.8f);
 reset();roadZ=7200;assert(!ground(at)&&at.z==6954.8f);
 reset();roadZ=NAN;assert(!ground(at)&&at.z==6954.8f);
 reset();roadZ=6968.3f;onGround=[](){++epoch;};assert(!ground(at)&&at.z==6954.8f&&probes==1);
 reset();onGround=[](){roadZ+=60;};assert(!ground(at)&&at.z==6954.8f&&probes==3);
 for(unsigned d=0;d<2;++d){Route road;
  std::ifstream file(std::string(argv[1])+"/config/drivables/journeys/novac188-auto-"+std::to_string(d)+".txt");
  assert(file);std::string line;while(std::getline(file,line)){if(line.empty()||line[0]=='#')continue;
   Node n;unsigned passing;std::istringstream row(line);
   assert(row>>n.point.x>>n.point.y>>n.point.z>>n.halfWidth>>n.heightTolerance>>n.speedLimit>>passing);
   n.passing=passing!=0;road.nodes.push_back(n);}
  assert(!Prepare(road));
  const float along=d?2600:2709;auto p=At(road,along);unsigned i=Segment(road,along);
  auto a=road.nodes[i].point,b=road.nodes[i+1].point;
  float heading=std::atan2(b.x-a.x,b.y-a.y);bike.rotation.z=heading;bike.position={p.x,p.y,p.z+17};roadZ=p.z+14;
  auto state=[&](){State s;s.progress=s.progressAnchor=along;return s;};
  JourneyNavigation::Trace trace;
  auto run=[&](State&s,bool held=false){
   auto command=JourneyNavigation::Controls(road,s,&bike,2,config,heading,0,1.0f/60,held,&trace);
   unsigned count=0,exact=0;float micros=0;
   for(const auto&part:trace.queries.sweeps)for(const auto&shape:part){count+=shape.calls;micros+=shape.micros;}
   for(const auto&part:trace.queries.sweeps)exact+=part[1].calls;
   unsigned refinements=0;for(auto n:trace.queries.refinement)refinements+=n;
   assert(count==trace.sweeps&&refinements==exact&&std::fabs(micros-trace.sweepMicros)<.5f);
   return command;};
  reset();State s=state();auto command=run(s);
  if(command.throttle<=0||command.brake!=0||!casts||!probes){
   std::printf("road %u never starts: throttle %.2f brake %.2f casts %u probes %u reason %s\n",d,command.throttle,command.brake,casts,probes,command.reason);return 1;}
  reset();Traffic::response=UnderFire::kFlee;s=state();command=run(s);
  assert(command.throttle>0&&command.brake==0);
  reset();Traffic::response=UnderFire::kFlee;s=state();command=run(s,true);
  assert(command.brake==1&&!command.throttle&&!casts&&!probes);
  reset();Traffic::response=UnderFire::kFlee;supported=false;s=state();command=run(s);
  assert(command.brake==1&&!command.throttle);
  Traffic::response=UnderFire::kUnrolled;
  reset();groundRange=240;s=state();command=run(s);
  assert(command.throttle>0&&command.brake==0&&trace.lanes[1].groundRetries>0&&trace.lanes[1].room<=240);
  assert(trace.queries.groundRetries>0);
  reset();groundRange=40;s=state();command=run(s);assert(command.brake==1&&!command.throttle&&!casts);
  reset();s=state();command=run(s,true);assert(command.brake==1&&!command.throttle&&!casts&&!probes);
  reset();supported=false;s=state();command=run(s);assert(command.brake==1&&!command.throttle);
  reset();shapeReady=false;s=state();command=run(s);assert(command.brake==1&&!command.throttle&&!casts);
  //a course beyond the road's edge runs over ground no road vouches for: both its flanks are read all the way along it,
  //and a break in the ground, water over it or a slope no wheel rolls up is no ground, though the road's own lane stands on the like
  auto beside=[&](){State b=state();b.side=-1;b.searched=true;b.beyond=160;return b;};
  reset();s=beside();command=run(s);
  assert(trace.lanes[0].supported&&trace.lanes[0].swept&&probes>12&&command.throttle>0&&!command.brake);
  unsigned read=probes;
  reset();s=state();s.side=-1;s.searched=true;s.shift=-40;command=run(s);assert(probes<read);
  reset();pitNear=60;pitFar=140;pitDrop=80;s=beside();command=run(s);assert(!trace.lanes[0].supported);
  reset();waterLevel=roadZ+5;s=beside();command=run(s);assert(!trace.lanes[0].supported&&trace.lanes[1].supported);
  reset();waterLevel=roadZ-5;s=beside();command=run(s);assert(trace.lanes[0].supported);
  reset();normalZ=.7f;s=beside();command=run(s);assert(!trace.lanes[0].supported&&trace.lanes[1].supported);
  //a parked car roof under a ground sample is the car standing there, not missing ground
  reset();hullObstacle=groundOwner=0xFF002180;groundRoof=180;s=state();command=run(s);
  assert(trace.lanes[1].supported&&trace.lanes[1].hit==0xFF002180&&trace.lanes[1].room<trace.lanes[1].range);
  //a horse checks the road and scenery without borrowing a rigid body's shape
  Config wheeled=config;config=Config{};config.livingMount=1;reset();shapeReady=false;s=state();command=run(s);
  assert(command.throttle>0&&command.brake==0&&!casts&&rays==20&&probes==3);
  rays=0;command=run(s);assert(command.throttle>0&&rays==10);
  reset();shapeReady=false;rayObstacle=true;s=state();command=run(s);
  assert(command.brake==1&&!command.throttle&&!casts&&trace.lanes[1].hit==0x12345&&!topProbes);
  Route straight=road;
  for(unsigned j=0;j<straight.nodes.size();++j){float offset=straight.distance[j]-along;
   straight.nodes[j].point={bike.position.x+std::sin(heading)*offset,bike.position.y+std::cos(heading)*offset,roadZ};
   straight.nodes[j].passing=false;}
  assert(!Prepare(straight));
  auto runHorse=[&](State& h){return JourneyNavigation::Controls(straight,h,&bike,2,config,heading,0,1.0f/60,false,&trace);};
  //a horse off its course is reined for a rate of turn at once, by its own turn rate, where a wheel is wound on from straight
  {reset();State h=state();auto reined=JourneyNavigation::Controls(straight,h,&bike,2,config,heading+.3f,0,1.0f/60,false,&trace);
   assert(config.livingMount&&reined.steer<-.15f&&reined.steer>-.3f);
   reset();h=state();auto wound=JourneyNavigation::Controls(straight,h,&bike,2,wheeled,heading+.3f,0,1.0f/60,false,&trace);
   assert(wound.steer<0&&wound.steer>-.05f);}
  //shoulder checks catch a narrow obstruction that misses the centre ray
  for(float side:{-config.dynamicsHalfTrack,config.dynamicsHalfTrack}){reset();rayObstacle=true;rayAcross=side;rayHalfWidth=3;s=state();command=runHorse(s);
   assert(command.brake==1&&!command.throttle&&trace.lanes[1].hit==0x12345);}
  reset();rayObstacle=true;rayAcross=500;rayHalfWidth=20;s=state();command=runHorse(s);assert(command.throttle>0&&!command.brake);
  //a thin fence beside a horse, between its centre and a flank and running away from its course, is beside it and not in its way,
  //the flank ray starts on its near side. the same fence across the course, or reaching into the flank's path from beyond its side, stops it
  {const float half=JourneyNavigation::RideHalfWidth(config),hs=std::sin(heading),hc=std::cos(heading);
   auto fence=[&](float across0,float along0,float across1,float along1){
    NiVector3 p(bike.position.x+hc*across0+hs*along0,bike.position.y-hs*across0+hc*along0,0),q(bike.position.x+hc*across1+hs*along1,bike.position.y-hs*across1+hc*along1,0);
    rayScene=[=](const NiVector3&a,const NiVector3&b,float&f,unsigned&owner){
     float rx=b.x-a.x,ry=b.y-a.y,sx=q.x-p.x,sy=q.y-p.y,d=rx*sy-ry*sx;
     if(std::fabs(d)<1e-6f)return false;
     float t=((p.x-a.x)*sy-(p.y-a.y)*sx)/d,u=((p.x-a.x)*ry-(p.y-a.y)*rx)/d;
     if(t<0||t>1||u<0||u>1)return false;
     f=t;owner=0x777;return true;};};
   for(float side:{-1.0f,1.0f}){
    reset();fence(side*(half-30),-40,side*(half+70),160);s=state();command=runHorse(s);
    assert(command.throttle>0&&!command.brake&&trace.lanes[1].hit!=0x777);
    reset();fence(-side*(half+50),100,side*(half+50),100);s=state();command=runHorse(s);
    assert(trace.lanes[1].hit==0x777&&trace.lanes[1].room<trace.lanes[1].range);
    reset();fence(side*(half+80),100,side*(half-10),100);s=state();command=runHorse(s);
    assert(trace.lanes[1].hit==0x777&&trace.lanes[1].room<trace.lanes[1].range);}
   rayScene={};}
  //the low line runs at what it steps up
  static_assert(JourneyNavigation::kMountSweepLift==JourneyNavigation::kMountClimb);
  //low rubble never reaches it and costs it no probe
  reset();rayObstacle=true;rayHeight=20;s=state();command=runHorse(s);assert(command.throttle>0&&!command.brake&&!topProbes);
  //nor do a kerb or rubble as high as a horse steps up
  reset();rayObstacle=true;rayHeight=JourneyNavigation::kMountClimb;s=state();command=runHorse(s);assert(command.throttle>0&&!command.brake&&!topProbes);
  //a face taller than its step stops it, a barrier 58 tall sunk to stand 35 over the road among them, judged by its top read past the strike
  reset();rayObstacle=true;rayHeight=35;obstacleTop=35;s=state();command=runHorse(s);
  assert(command.brake==1&&!command.throttle&&trace.lanes[1].hit==0x12345&&trace.lanes[1].room<trace.lanes[1].range&&trace.sensed.stands&&topProbes);
  //the same strike on ground rising to it, its top within a step of the ground just before it, is ground it walks up as on a crest
  reset();rayObstacle=true;rayHeight=45;obstacleTop=45;pitNear=10;pitFar=100;pitDrop=-25;s=state();command=runHorse(s);
  assert(command.throttle>0&&!command.brake&&!trace.lanes[1].hit&&trace.lanes[1].steps&&topProbes);
  //what hangs over the road between the body's low and top lines stops it as a wall would: a chassis on a rock, a low beam. one over its top does not
  for(float under:{(JourneyNavigation::kMountSweepLift+JourneyNavigation::kMountSweepTop)*.5f,JourneyNavigation::kMountSweepTop+10}){
   const float hs=std::sin(heading),hc=std::cos(heading),base=roadZ+Drivables::OneBody::kRestClearance;
   rayScene=[=](const NiVector3&a,const NiVector3&b,float&f,unsigned&owner){
    float fromAlong=(a.x-bicycle->position.x)*hs+(a.y-bicycle->position.y)*hc,toAlong=(b.x-bicycle->position.x)*hs+(b.y-bicycle->position.y)*hc;
    if(toAlong==fromAlong)return false;
    float t=(300-fromAlong)/(toAlong-fromAlong);
    if(t<0||t>1||a.z+(b.z-a.z)*t<base+under)return false;
    f=t;owner=0x778;return true;};
   reset();s=state();command=runHorse(s);
   if(under<JourneyNavigation::kMountSweepTop)assert(trace.lanes[1].hit==0x778&&trace.lanes[1].room<trace.lanes[1].range&&trace.sensed.stands);
   else assert(command.throttle>0&&!command.brake&&trace.lanes[1].hit!=0x778);}
  rayScene={};
  //a horse's rays pass through people, the people about it are read where they stand: one stood in its lane holds it short of them
  //as a hull's sweep would, one beside the lane, one on another level and one the rider may run down do not
  {const float half=JourneyNavigation::RideHalfWidth(config),nose=EffectiveDynamicsFrontDistance(config),hs=std::sin(heading),hc=std::cos(heading);
   auto body=[&](unsigned id,float across,float along,float radius=35,float rise=0){
    WanderPeople::bodies.push_back({id,bike.position.x+hc*across+hs*along,bike.position.y-hs*across+hc*along,bike.position.z+rise,radius});};
   reset();s=state();State openState=s;auto open=runHorse(openState);const float range=trace.lanes[1].range;
   assert(open.throttle>0&&!open.brake&&trace.lanes[1].person==range&&WanderPeople::reads==1&&WanderPeople::reached>=range+nose);
   reset();body(0x7A,0,600);s=state();command=runHorse(s);
   if(!(std::fabs(trace.lanes[1].person-(600-35-nose))<1&&trace.lanes[1].hit==0x7A&&trace.lanes[1].room==range&&command.roomLimit<open.roomLimit))
    std::fprintf(stderr,"horse person: person %.1f range %.1f hit %08X room %.1f limit %.2f/%.2f\n",trace.lanes[1].person,range,trace.lanes[1].hit,trace.lanes[1].room,command.roomLimit,open.roomLimit);
   assert(std::fabs(trace.lanes[1].person-(600-35-nose))<1&&trace.lanes[1].hit==0x7A&&trace.lanes[1].room==range&&command.roomLimit<open.roomLimit);
   assert(WanderPeople::reads==1&&!trace.sensed.stands);
   //close up it waits for them, through its patience it asks them to the verge
   reset();body(0x7A,10,200);s=state();command=runHorse(s);
   assert(command.brake==1&&!command.throttle&&!std::strcmp(command.reason,"waiting for person")&&trace.lanes[1].person<range&&!RiderStepsAside::asked);
   reset();body(0x7A,10,200);s=state();s.personWait=kPersonPatience;command=runHorse(s);assert(RiderStepsAside::asked==0x7A);RiderStepsAside::asked=0;
   //a person in the far half is kept with it between refreshes
   reset();body(0x7A,0,range-50);s=state();runHorse(s);float far=trace.lanes[1].person;assert(far<range&&trace.lanes[1].parts[1].veto&&!trace.lanes[1].parts[0].veto);
   runHorse(s);assert(trace.lanes[1].parts[1].cast==3&&std::fabs(trace.lanes[1].person-far)<1&&trace.lanes[1].hit==0x7A);
   for(auto beside:{half+35+20,-(half+35+20)}){reset();body(0x7A,beside,300);s=state();command=runHorse(s);
    assert(command.throttle>0&&!command.brake&&trace.lanes[1].person==range&&!trace.lanes[1].hit);}
   reset();body(0x7A,0,300,35,400);s=state();command=runHorse(s);assert(command.throttle>0&&trace.lanes[1].person==range);
   reset();body(0x7A,0,-200);s=state();command=runHorse(s);assert(command.throttle>0&&trace.lanes[1].person==range);
   reset();hostileTraffic=0x77;body(0x77,0,300);s=state();command=runHorse(s);
   assert(command.throttle>0&&!command.brake&&trace.lanes[1].person==range);hostileTraffic=0;
   //a rider on a traffic ride and the ride itself, and a mount ridden off the lanes, are a ride in the way, never a person to wait on
   for(unsigned hit:{0x78u,0x79u,0x7Cu}){reset();LaneRuntime::ridden=0x79;Traffic::trafficRider=0x78;Traffic::trafficRide=0x79;occupiedVehicle=0x7C;
    body(hit,0,500,60);s=state();command=runHorse(s);
    assert(trace.lanes[1].person==range&&trace.lanes[1].room<range&&trace.lanes[1].hit==(hit==0x7C?0x7Cu:0x79u)&&!RiderStepsAside::asked);}
   LaneRuntime::ridden=0;Traffic::trafficRider=Traffic::trafficRide=0;occupiedVehicle=0;
   //a ridden mount under way is a ride to wait behind, one its trip, its lanes or its patrol's way round have seen stand still stands there,
   //a ride and no thing, measured by its bounds and named for a way round
   for(unsigned stood:{0u,1u,2u,3u}){reset();occupiedVehicle=actorRef=0x7C;RiderJourneys::stood=stood==1?0x7C:0;LaneRuntime::stuck=stood==2?0x7C:0;PatrolDetour::stood=stood==3?0x7C:0;
    body(0x7C,0,500,60);const auto met=WanderPeople::bodies[0];s=state();command=runHorse(s);
    assert(trace.lanes[1].hit==0x7C&&trace.lanes[1].room<range&&trace.sensed.stands==(stood>0)&&!s.solidAhead);
    if(stood)assert(trace.standingRadius==60&&trace.standing.x==met.x&&trace.standing.y==met.y&&(trace.sensed.sideGap[0]||trace.sensed.sideGap[2]));
    else assert(trace.standingRadius==0&&!trace.sensed.sideGap[0]&&!trace.sensed.sideGap[2]);}
   occupiedVehicle=actorRef=RiderJourneys::stood=LaneRuntime::stuck=PatrolDetour::stood=0;
   //nearer than a fence the person is who the lane names, a fence nearer than them holds it
   reset();rayObstacle=true;rayDistance=500;body(0x7A,0,300);s=state();command=runHorse(s);
   assert(trace.lanes[1].person<trace.lanes[1].room&&trace.lanes[1].hit==0x7A);
   reset();rayObstacle=true;rayDistance=200;body(0x7A,0,600);s=state();command=runHorse(s);
   assert(trace.lanes[1].room<trace.lanes[1].person&&trace.lanes[1].hit==0x12345);
   //backing off, a person behind it is room it does not have
   reset();body(0x7A,0,-120);s=state();s.backOff=1;command=runHorse(s);assert(std::fabs(trace.sensed.behind-(120-35))<1);
   reset();s=state();s.backOff=1;command=runHorse(s);assert(trace.sensed.behind==150);
   //a read that ends the pair leaves nothing to act on
   reset();body(0x7A,0,300);WanderPeople::onRead=[](){++epoch;};s=state();command=runHorse(s);assert(command.brake==1&&!command.throttle&&!RiderStepsAside::asked);
   //collision no reference owns across the horse's lane stands there
   reset();rayScene=[](const NiVector3&,const NiVector3&,float&f,unsigned&owner){f=.4f;owner=0;return true;};s=state();command=runHorse(s);
   assert(trace.lanes[1].room<range&&!trace.lanes[1].hit&&trace.sensed.stands&&s.solidAhead);rayScene={};}
  reset();rayReady=false;s=state();command=runHorse(s);assert(command.brake==1&&!command.throttle);
  for(float f:{-.1f,1.1f,INFINITY,NAN}){reset();overrideRay=true;rayFraction=f;s=state();command=runHorse(s);assert(command.brake==1&&!command.throttle);}
  reset();onRay=[](){++epoch;};s=state();command=runHorse(s);assert(command.brake==1&&!command.throttle&&rays==1);
  reset();{TESObjectREFR replacement=bike;onRay=[&](){bicycle=&replacement;};s=state();command=runHorse(s);
   assert(command.brake==1&&!command.throttle&&rays==1);bicycle=&bike;}
  reset();supported=false;s=state();command=runHorse(s);assert(command.brake==1&&!command.throttle&&!rays);
  //clear uphill and downhill road stays open, body rays follow its height
  for(float grade:{-.15f,.15f}){reset();groundSlope=grade;normalZ=.98f;
   for(auto&n:straight.nodes)n.point.z=FloorAt({n.point.x,n.point.y,n.point.z});
   s=state();command=runHorse(s);assert(command.throttle>0&&!command.brake&&rays==20);}
  config=wheeled;reset();s=state();command=run(s);
  for(unsigned tick=0;tick<1900;++tick)command=run(s);
  assert(s.phase==Phase::Blocked&&*command.reason);
  reset();queryReady=false;s=state();command=run(s);assert(command.brake==1&&!command.throttle);
  reset();castResult.startOverlap=true;s=state();command=run(s);assert(command.brake==1&&!command.throttle);
  reset();castResult.startOverlap=true;castResult.startRefID=0x151AB8;castResult.startNormal.z=.98f;
  falsePositive=true;s=state();command=run(s);
  if(command.throttle<=0||command.brake!=0||!exactCasts){
   std::printf("padded road/rock hit stops a clear bicycle: throttle %.2f brake %.2f refinements %u\n",command.throttle,command.brake,exactCasts);return 2;}
  assert(trace.lanes[1].refined&&trace.lanes[1].broadHit==0x151AB8&&!trace.lanes[1].hit&&trace.lanes[1].supported);
  assert(trace.queries.refinement[NavigationQueryMetrics::Cleared]==exactCasts);
  reset();castResult.hasObstruction=true;castResult.obstructionFraction=.01f;falsePositive=true;
  s=state();command=run(s);assert(command.throttle>0&&command.brake==0&&exactCasts);
  reset();castResult.hasObstruction=true;castResult.obstructionFraction=.01f;
  s=state();command=run(s);assert(command.throttle==0&&command.brake==1&&exactCasts&&topProbes);
  assert(trace.queries.refinement[NavigationQueryMetrics::Confirmed]==exactCasts);
  //a road piece poking into the swept hull whose top the wheels climb is no wall
  reset();castResult.hasObstruction=true;castResult.obstructionFraction=.01f;obstacleTop=climb-4;
  s=state();command=run(s);assert(command.throttle>0&&command.brake==0&&!trace.lanes[1].hit&&trace.lanes[1].steps
   &&trace.lanes[1].room==trace.lanes[1].range);
  assert(!trace.sensed.stands&&!s.solidAhead);
  //collision no reference owns that the wheels do not climb stands in the lane like a wreck, a thing to find a way round
  reset();castResult.hasObstruction=true;castResult.obstructionFraction=.3f;castResult.obstructionRefID=0;
  s=state();command=run(s);
  assert(trace.lanes[1].room<trace.lanes[1].range&&!trace.lanes[1].hit&&trace.sensed.stands&&s.solidAhead&&!trace.sensed.parked);
  //a wheeled ride takes nothing from the people read, its hull meets them
  assert(!WanderPeople::reads);
  //a motorcycle stays an obstruction even if the top probe would find low road behind it
  for(bool overlap:{false,true}){reset();hullObstacle=0xFF002167;obstacleTop=climb-4;
   castResult.startOverlap=overlap;castResult.startRefID=hullObstacle;
   castResult.hasObstruction=!overlap;castResult.obstructionRefID=hullObstacle;castResult.obstructionFraction=.01f;
   s=state();command=run(s);assert(command.throttle==0&&command.brake==1&&trace.lanes[1].hit==hullObstacle
    &&!trace.lanes[1].steps&&!topProbes);}
  for(float normal:{.49f,0.0f,-.004f,.002f}){
   for(float step:{6.0f,14.0f,climb}){
    reset();stepHeight=step;edgeNormalZ=normal;s=state();command=run(s);
    if(!(command.throttle>0&&command.brake==0&&!trace.lanes[1].hit&&!trace.lanes[1].refined)){
     std::printf("road edge of %.1f with normal %.3f stops the bicycle: throttle %.2f brake %.2f hit %08X\n",step,normal,command.throttle,command.brake,trace.lanes[1].hit);return 3;}
    assert(std::fabs(trace.lanes[1].lift-expectedLift)<.01f);
   }
   reset();stepHeight=climb+6;edgeNormalZ=normal;s=state();command=run(s);
   assert(command.brake==1&&!command.throttle&&trace.lanes[1].hit==0x864BF&&trace.lanes[1].refined);
   assert(trace.lanes[1].rejectMask&FlightShell::kReject_SourceGroup);
  }
  //a barrier 58 tall sunk to stand 35 over the road is a face over what the wheels climb, the hull's sweep stops at it
  assert(climb<35);reset();stepHeight=35;s=state();command=run(s);
  assert(command.brake==1&&!command.throttle&&trace.lanes[1].hit==0x864BF&&trace.lanes[1].refined&&!trace.lanes[1].steps);
  reset();s=state();command=run(s);float room=trace.lanes[1].room;assert(room>100&&!trace.lanes[1].rough);
  reset();midRise=std::fmin(60.0f,.3f*room);s=state();command=run(s);
  if(!(command.throttle>0&&command.brake==0&&trace.lanes[1].rough&&trace.lanes[1].grade>.25f&&command.pace<=1.5f)){
   std::fprintf(stderr,"rough ground not eased: throttle %.2f brake %.2f rough %u grade %.2f pace %.2f room %.1f reason %s rise %.1f\n",
    command.throttle,command.brake,unsigned(trace.lanes[1].rough),trace.lanes[1].grade,command.pace,trace.lanes[1].room,command.reason,midRise);return 5;}
  reset();midRise=.05f*room;s=state();command=run(s);
  assert(command.throttle>0&&!trace.lanes[1].rough);
  //on a road wide enough to pass, an open centre lane is all the follower sweeps, the side lanes only decide a pass
  //round a blocked centre or carry one under way
  {Route wide=road;for(auto&n:wide.nodes){n.passing=true;n.halfWidth=400;}assert(!Prepare(wide));
   auto widen=[&](State&w){return JourneyNavigation::Controls(wide,w,&bike,2,config,heading,0,1.0f/60,false,&trace);};
   reset();State w=state();widen(w);auto straightTarget=trace.target;
   assert(trace.lanes[0].allowed&&trace.lanes[2].allowed&&!trace.lanes[0].swept&&!trace.lanes[2].swept&&casts==2&&trace.sweeps==2);
   assert(trace.queries.skippedSides==2&&trace.queries.sweeps[0][0].calls==1&&trace.queries.sweeps[1][0].calls==1);
   reset();castResult.hasObstruction=true;castResult.obstructionFraction=.5f;w=state();widen(w);
   assert(trace.lanes[0].swept&&trace.lanes[2].swept&&trace.sweeps==casts);
   reset();w=state();w.side=1;w.passTime=2;w.passUntil=along+600;widen(w);
   assert(w.side==1&&trace.lanes[2].swept&&!trace.lanes[0].swept);
   reset();w=state();w.side=1;w.centreClearTime=1;widen(w);
   assert(w.side==0&&trace.selectedLane==1&&Distance(trace.target,straightTarget)<.01f);}
  //the far half of the lane is kept between refreshes, the near half is swept every update
  {reset();State k=state();run(k);unsigned first=casts;assert(first==2);
   assert(trace.queries.cache[NavigationQueryMetrics::Expired]==1);
   casts=0;run(k);assert(casts==1&&trace.lanes[1].parts[1].cast==3&&trace.lanes[1].room==trace.lanes[1].range);
   assert(trace.queries.cache[NavigationQueryMetrics::Kept]==1&&trace.queries.sweeps[1][0].calls==0);
   //a far obstruction kept from the last sweep still stands, measured from where the ride is now
   reset();k=state();onCast=[](){castResult.hasObstruction=true;castResult.obstructionFraction=.5f;};
   run(k);float blocked=trace.lanes[1].room;assert(blocked<trace.lanes[1].range&&trace.lanes[1].hitPart==1);
   castResult={};castResult.valid=true;casts=0;run(k);
   assert(trace.lanes[1].parts[0].cast&&trace.lanes[1].parts[0].cast!=3&&trace.lanes[1].parts[1].cast==3
    &&std::fabs(trace.lanes[1].room-blocked)<1);
   //a stale far half, a lane change or a jump along the road sweeps it again
   reset();k=state();run(k);for(unsigned t=0;t<5;++t)run(k);casts=0;run(k);assert(casts==2);
   reset();k=state();run(k);k.side=1;casts=0;run(k);assert(trace.lanes[1].parts[1].cast!=3);
   reset();k=state();run(k);k.progress+=400;k.progressAnchor=k.progress;casts=0;run(k);assert(trace.lanes[1].parts[1].cast!=3);}
  {reset();Route lanes=road;lanes.keepRight=true;
   for(auto&n:lanes.nodes)n.halfWidth=240;
   State k=state();
   auto drive=[&](){return JourneyNavigation::Controls(lanes,k,&bike,2,config,heading,0,1.0f/60,false,&trace);};
   drive();assert(casts==2&&k.distant[1].offset>0);
   casts=0;drive();assert(casts==1&&trace.queries.cache[NavigationQueryMetrics::Kept]==1);
   for(auto&n:lanes.nodes)n.halfWidth=100;
   k.distant[1].age=0;
   casts=0;drive();assert(casts==2&&trace.queries.cache[NavigationQueryMetrics::Side]==1);
   k.distant[1].midOffset+=1;casts=0;drive();assert(casts==2&&trace.queries.cache[NavigationQueryMetrics::Side]==1);
   onCast=[](){++epoch;};casts=0;command=drive();assert(command.brake==1&&!command.throttle&&casts==1);}
  reset();castResult.trafficVeto=true;castResult.trafficFraction=0;
  s=state();command=run(s);assert(command.throttle==0&&command.brake==1&&exactCasts);
  //someone the driver would fight is driven at, the same contact from anyone else is waited for
  reset();castResult.trafficVeto=true;castResult.trafficFraction=0;castResult.trafficRefID=0x77;hostileTraffic=0x77;
  s=state();command=run(s);assert(command.throttle>0&&command.brake==0&&trace.lanes[1].person==trace.lanes[1].range);
  hostileTraffic=0;
  //a rider on a traffic ride and the ride itself are a body in the way, never a person to wait on
  for(unsigned hit:{0x78u,0x79u}){
   reset();castResult.trafficVeto=true;castResult.trafficFraction=0;castResult.trafficRefID=hit;
   LaneRuntime::ridden=0x79;Traffic::trafficRider=0x78;Traffic::trafficRide=0x79;
   s=state();command=run(s);
   assert(trace.lanes[1].person==trace.lanes[1].range&&trace.lanes[1].room<trace.lanes[1].range&&trace.lanes[1].hit==0x79);
  }
  LaneRuntime::ridden=0;Traffic::trafficRider=Traffic::trafficRide=0;
  //a rider in the saddle of a ride the lanes do not place is that ride too, on foot beside it a person
  reset();castResult.trafficVeto=true;castResult.trafficFraction=0;castResult.trafficRefID=0x7A;saddleRider=0x7A;saddleRide=0x7B;
  s=state();command=run(s);
  assert(trace.lanes[1].person==trace.lanes[1].range&&trace.lanes[1].room<trace.lanes[1].range&&trace.lanes[1].hit==0x7B);
  saddleRider=saddleRide=0;reset();castResult.trafficVeto=true;castResult.trafficFraction=0;castResult.trafficRefID=0x7A;
  s=state();command=run(s);assert(trace.lanes[1].person<trace.lanes[1].range&&trace.lanes[1].hit==0x7A);
  //anyone standing in the lane through the ride's patience is asked to the verge, one of traffic's own on foot at once
  assert(!RiderStepsAside::asked);
  reset();castResult.trafficVeto=true;castResult.trafficFraction=0;castResult.trafficRefID=0x7A;
  s=state();s.personWait=kPersonPatience;command=run(s);assert(RiderStepsAside::asked==0x7A);
  RiderStepsAside::asked=0;TrafficLeftovers::onFoot=0x7A;reset();castResult.trafficVeto=true;castResult.trafficFraction=0;castResult.trafficRefID=0x7A;
  s=state();command=run(s);assert(RiderStepsAside::asked==0x7A);RiderStepsAside::asked=0;TrafficLeftovers::onFoot=0;
  reset();castResult.trafficVeto=true;castResult.trafficRefID=0x77;onHostility=[](){++epoch;};
  s=state();command=run(s);assert(command.brake==1&&!command.throttle&&casts==2);
  reset();castResult.startOverlap=true;falsePositive=true;refinementReady=false;
  s=state();command=run(s);assert(command.throttle==0&&command.brake==1&&exactCasts);
  assert(trace.queries.refinement[NavigationQueryMetrics::Invalid]==exactCasts);
  reset();castResult.startOverlap=true;falsePositive=true;supported=false;
  s=state();command=run(s);assert(command.throttle==0&&command.brake==1&&!casts);
  reset();castResult.rejectMask=FlightShell::kReject_NonFinite;
  s=state();command=run(s);assert(command.throttle==0&&command.brake==1);
  reset();castResult.startOverlap=true;falsePositive=true;onExact=[](){++epoch;};
  s=state();command=run(s);assert(command.throttle==0&&command.brake==1&&casts==2&&probes==3);
  reset();onShape=[](){++epoch;};s=state();command=run(s);assert(command.brake==1&&!command.throttle&&!casts);
  reset();onShape=[&](){++PatrolRoads::generation;road.nodes.clear();road.distance.clear();};s=state();Route savedRoad=road;command=run(s);assert(command.brake==1&&!command.throttle&&!casts);road=savedRoad;
  reset();onCast=[](){++epoch;};s=state();command=run(s);assert(command.brake==1&&!command.throttle&&casts==1&&probes==3);
  reset();onGround=[](){++epoch;};s=state();command=run(s);assert(command.brake==1&&!command.throttle&&!casts&&probes==1);
 }
{
	reset();
	Route road;
	road.keepRight = true;
	for (int y = -1000; y <= 5000; y += 200) road.nodes.push_back({{0, float(y), 0}, 240, 80, 10, true});
	assert(!Prepare(road));
	roadZ = 0;
	bike.position = {100, 0, 3};
	bike.rotation.z = 0;
	hullObstacle = 0x225;
	bodyBounds = [&](unsigned id, FlightShell::Vec3& low, FlightShell::Vec3& high) {
		low = {-25, 575, 0};
		high = {225, 1025, 200};
		return id == (hullObstacle ? hullObstacle : wreck);
	};
	sceneCast = [&](const FlightShell::CastRequest& r, FlightShell::CastResult& out) {
		out = {};
		out.valid = true;
		auto box = [&](float x, float y, unsigned id, bool person) {
			float lo = 0, hi = 1;
			float from[2] = {r.startPos.x, r.startPos.y}, to[2] = {r.endPos.x, r.endPos.y};
			float low[2] = {x - 125, y - 225}, high[2] = {x + 125, y + 225};
			for (unsigned axis = 0; axis < 2; ++axis) {
				float d = to[axis] - from[axis];
				if (std::fabs(d) < .001f) {
					if (from[axis] < low[axis] || from[axis] > high[axis]) return;
				} else {
					float a = (low[axis] - from[axis]) / d, b = (high[axis] - from[axis]) / d;
					if (a > b) std::swap(a, b);
					lo = std::max(lo, a);
					hi = std::min(hi, b);
					if (lo > hi) return;
				}
			}
			if (person) {
				out.trafficVeto = true;
				out.trafficFraction = lo;
				out.trafficRefID = id;
			} else {
				out.hasObstruction = true;
				out.obstructionFraction = lo;
				out.obstructionRefID = id;
				out.obstructionNormal = {0, -1, 0};
			}
		};
		box(100, 800, hullObstacle ? hullObstacle : wreck, false);
	};
	auto fresh = []() {
		State s;
		s.progress = s.progressAnchor = 1000;
		return s;
	};
	JourneyNavigation::Trace trace;
	auto drive = [&](State& s, float speed = 0) {
		return JourneyNavigation::Controls(road, s, &bike, 2, config, bike.rotation.z, speed, 1.f / 60, false, &trace, 12);
	};
	//a ride parked in the lane is gone round through the oncoming lane when that lane is clear
	State s = fresh();
	auto cmd = drive(s);
	for (unsigned i = 0; i < 30 && !s.parkedPass; ++i) cmd = drive(s);
	if (!(s.side == -1 && s.parkedPass)) std::fprintf(stderr, "parked pass: side %d parked %d reason %s blocker %u\n", s.side, int(s.parkedPass), cmd.reason, trace.parkedBlocker);
	assert(s.side == -1 && s.parkedPass);
	//a wreck standing in the lane is no ride, it is gone round the same way
	hullObstacle = 0;
	wreck = 0x10A151;
	s = fresh();
	cmd = drive(s);
	for (unsigned i = 0; i < 30 && !s.parkedPass; ++i) cmd = drive(s);
	assert(s.side == -1 && s.parkedPass && trace.parkedBlocker == wreck);
	//stopped too near it to swing out, the ride rolls straight back for the room and then goes round
	bike.position = {100, 450, 3};
	s = fresh();
	s.progress = s.progressAnchor = 1450;
	cmd = drive(s);
	for (unsigned i = 0; i < 10 && !cmd.reverse; ++i) cmd = drive(s);
	if (!(cmd.reverse > 0)) std::fprintf(stderr, "backing: reverse %.2f reason %s side %d behind?\n", cmd.reverse, cmd.reason, s.side);
	assert(cmd.reverse > 0 && cmd.brake == 0 && cmd.throttle == 0 && s.backing && s.side == 0);
	bike.position = {100, 0, 3};
	s.progress = s.progressAnchor = 1000;
	for (unsigned i = 0; i < 30 && !s.parkedPass; ++i) cmd = drive(s);
	assert(!cmd.reverse && !s.backing && s.side == -1 && s.parkedPass);
	bike.position = {100, 0, 3};
	//on a stretch with no passing a wreck is still gone round, a parked ride is not
	for (auto& node : road.nodes) node.passing = false;
	s = fresh();
	for (unsigned i = 0; i < 40 && !s.parkedPass; ++i) cmd = drive(s);
	assert(s.side == -1 && s.parkedPass && s.solidAhead);
	hullObstacle = 0x225;
	s = fresh();
	for (unsigned i = 0; i < 40; ++i) cmd = drive(s);
	assert(s.side == 0 && !s.parkedPass && !s.solidAhead);
	hullObstacle = 0;
	wreck = 0;
	sceneCast = {};
	bodyBounds = {};
	hullObstacle = 0;
}
{
	//a live mine in a lane is a thing standing in the road, its keep-out measured like a wreck's body
	reset();
	JourneyNavigation::Trace trace;
	auto place = [](unsigned id, float x, float y, float radius) { MineHazards::mines[MineHazards::count++] = {id, 0, x, y, 0, radius}; };
	auto fresh = []() {
		State s;
		s.progress = s.progressAnchor = 1000;
		return s;
	};
	auto drive = [&](const Route& road, State& s, const Config& with) {
		return JourneyNavigation::Controls(road, s, &bike, 2, with, 0, 0, 1.f / 60, false, &trace, 12);
	};
	//a narrow road with no passing, the ride's own lane is all it has
	Route narrow;
	for (int y = -1000; y <= 5000; y += 200) narrow.nodes.push_back({{0, float(y), 0}, 100, 80, 10, false});
	assert(!Prepare(narrow));
	roadZ = 0;
	bike.position = {0, 0, 3};
	bike.rotation.z = 0;
	State s = fresh();
	auto open = drive(narrow, s, config);
	const float range = trace.lanes[1].range;
	assert(open.throttle > 0 && !open.brake && !trace.lanes[1].hit && trace.lanes[1].room == range && range > 800);
	const unsigned mine = 0xFF00A001;
	place(mine, 0, 250, 200);
	s = fresh();
	auto stopped = drive(narrow, s, config);
	if (!(stopped.brake == 1 && !stopped.throttle && trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 50) < 1))
		std::fprintf(stderr, "mine ahead: throttle %.2f brake %.2f hit %08X room %.1f reason %s\n", stopped.throttle, stopped.brake, trace.lanes[1].hit, trace.lanes[1].room, stopped.reason);
	assert(stopped.brake == 1 && !stopped.throttle && trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 50) < 1);
	assert(trace.sensed.stands && !trace.lanes[1].terrainRetries && !trace.lanes[1].overlap);
	//further on it holds the pace to what the room before its keep-out allows
	reset();
	place(mine, 0, 900, 200);
	s = fresh();
	auto held = drive(narrow, s, config);
	assert(trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 700) < 1 && held.roomLimit < open.roomLimit);
	//the far half kept between refreshes is the sweep's alone, a mine is read again every update
	unsigned castsBefore = casts;
	drive(narrow, s, config);
	assert(casts == castsBefore + 1 && trace.lanes[1].parts[1].cast == 3 && trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 700) < 1);
	MineHazards::count = 0;
	s.distant[1].age = 0;
	drive(narrow, s, config);
	assert(trace.lanes[1].parts[1].cast == 3 && !trace.lanes[1].hit && trace.lanes[1].room == range);
	//a mine outside every lane, or behind the ride, changes nothing
	for (auto at : {std::pair<float, float>{400, 600}, {0, -300}, {200 + 35 + 5, 250}}) {
		reset();
		place(mine, at.first, at.second, 200);
		s = fresh();
		auto same = drive(narrow, s, config);
		assert(same.throttle == open.throttle && same.brake == open.brake && same.steer == open.steer && same.pace == open.pace
			&& !trace.lanes[1].hit && trace.lanes[1].room == range && !trace.sensed.stands);
	}
	//a mine the sweep strikes is never a step the wheels climb, its keep-out still stands
	reset();
	place(mine, 0, 250, 200);
	castResult.hasObstruction = true;
	castResult.obstructionFraction = .01f;
	castResult.obstructionRefID = mine;
	obstacleTop = JourneyNavigation::ClimbAllowance(config) - 4;
	s = fresh();
	stopped = drive(narrow, s, config);
	assert(trace.lanes[1].steps && trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 50) < 1 && stopped.brake == 1 && !stopped.throttle);
	//nearer than a face the sweep refined, a mine leaves the lane no contact normal, so no terrain retry reads it as rising ground
	reset();
	castResult.hasObstruction = true;
	castResult.obstructionFraction = .9f;
	castResult.obstructionNormal = {0, -.94f, .34f};
	castResult.obstructionRefID = 0x151AB8;
	s = fresh();
	drive(narrow, s, config);
	assert(trace.lanes[1].refined && trace.lanes[1].hit && trace.lanes[1].hit != mine && trace.lanes[1].normalZ > 0);
	place(mine, 0, 250, 200);
	s = fresh();
	stopped = drive(narrow, s, config);
	assert(trace.lanes[1].refined && trace.lanes[1].hit == mine && trace.lanes[1].normalZ == 0 && !trace.lanes[1].terrainRetries && stopped.brake == 1);
	//a horse's rays pass over a mine as over the road, the keep-out stops it the same
	Config horse;
	horse.livingMount = 1;
	reset();
	shapeReady = false;
	s = fresh();
	auto rides = drive(narrow, s, horse);
	assert(rides.throttle > 0 && !rides.brake && !casts && !trace.lanes[1].hit);
	reset();
	shapeReady = false;
	place(mine, 0, 250, 200);
	s = fresh();
	auto reined = drive(narrow, s, horse);
	if (!(reined.brake == 1 && !reined.throttle && trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 50) < 1 && trace.sensed.stands))
		std::fprintf(stderr, "horse mine: throttle %.2f brake %.2f hit %08X room %.1f reason %s\n", reined.throttle, reined.brake, trace.lanes[1].hit, trace.lanes[1].room, reined.reason);
	assert(reined.brake == 1 && !reined.throttle && trace.lanes[1].hit == mine && std::fabs(trace.lanes[1].room - 50) < 1 && trace.sensed.stands && !casts && rays);
	//on a road with room to pass the keep-out is measured as a wreck the size of its box would be, and gone round the same way,
	//its disc in the right half of the ride's lane and clear of the oncoming lane
	Route wide;
	wide.keepRight = true;
	for (int y = -1000; y <= 5000; y += 200) wide.nodes.push_back({{0, float(y), 0}, 240, 80, 10, true});
	assert(!Prepare(wide));
	bike.position = {100, 0, 3};
	reset();
	place(mine, 150, 800, 200);
	s = fresh();
	drive(wide, s, config);
	const RoadSectionFollow::Probes measured = trace.sensed;
	assert(measured.stands && measured.parked && trace.parkedBlocker == mine && trace.lanes[1].hit == mine && s.solidAhead);
	assert(measured.sideGap[0] && measured.sideGap[2] && std::isfinite(measured.parkedGap));
	reset();
	wreck = 0x10A152;
	bodyBounds = [&](unsigned id, FlightShell::Vec3& low, FlightShell::Vec3& high) {
		low = {-50, 600, -200};
		high = {350, 1000, 200};
		return id == wreck;
	};
	sceneCast = [&](const FlightShell::CastRequest& r, FlightShell::CastResult& out) {
		out = {};
		out.valid = true;
		float dx = r.endPos.x - r.startPos.x, dy = r.endPos.y - r.startPos.y;
		if (std::fabs(dy) < .001f) return;
		float t = (600 - r.startPos.y) / dy, x = r.startPos.x + dx * t;
		if (t < 0 || t > 1 || x < -50 - 35 || x > 350 + 35) return;
		out.hasObstruction = true;
		out.obstructionFraction = t;
		out.obstructionRefID = wreck;
		out.obstructionNormal = {0, -1, 0};
		out.obstructionPoint = {x, 600, 0};
	};
	s = fresh();
	drive(wide, s, config);
	assert(trace.sensed.stands && trace.sensed.parked && trace.parkedBlocker == wreck);
	assert(std::fabs(trace.sensed.parkedGap - measured.parkedGap) < .01f && std::fabs(trace.sensed.sideGap[0] - measured.sideGap[0]) < .01f
		&& std::fabs(trace.sensed.sideGap[2] - measured.sideGap[2]) < .01f);
	sceneCast = {};
	bodyBounds = {};
	wreck = 0;
	reset();
	place(mine, 150, 800, 200);
	s = fresh();
	auto cmd = drive(wide, s, config);
	for (unsigned i = 0; i < 30 && !s.parkedPass; ++i) cmd = drive(wide, s, config);
	if (!(s.side == -1 && s.parkedPass)) std::fprintf(stderr, "mine pass: side %d parked %d reason %s blocker %08X\n", s.side, int(s.parkedPass), cmd.reason, trace.parkedBlocker);
	assert(s.side == -1 && s.parkedPass && s.solidAhead && trace.lanes[0].allowed && trace.lanes[0].hit != mine);
	MineHazards::count = 0;
}
 {
  reset();Route road;
  for(int y=-1000;y<=5000;y+=200)road.nodes.push_back({{0,float(y),0},400,150,10,false});
  assert(!Prepare(road));bike.position={0,0,3};bike.rotation.z=0;
  config=Config{};config.wheelRadF=config.wheelRadR=26.39f;
  config.travelF=config.travelR=10;config.dynamicsFrontDistance=config.dynamicsRearDistance=121.422f;
  config.dynamicsHalfTrack=66.985f;
  auto hill=[](float y){return y<0?0:y<200?.1f*y:y<500?20+.2f*(y-200):y<650?80:y<800?80-.5f*(y-650):0;};
  terrainHeight=hill;
  auto fresh=[](){State s;s.progress=s.progressAnchor=1000;return s;};
  JourneyNavigation::Trace trace;
  auto run=[&](State&s){return JourneyNavigation::Controls(road,s,&bike,2,config,0,0,.1f,false,&trace,12);};
  //rising ground the wheels roll up is open road to the whole horizon, ridden without a walking-pace cap
  State s=fresh();auto command=run(s);
  if(trace.lanes[1].room<trace.lanes[1].range)std::fprintf(stderr,"terrain: reason %s rejection %s room %.1f range %.1f top %.1f over %.1f normal %.2f hit %u probes %u casts %u\n",command.reason,trace.rejection,trace.lanes[1].room,trace.lanes[1].range,trace.lanes[1].parts[0].topZ,trace.lanes[1].parts[0].topRoad,trace.lanes[1].normalZ,trace.lanes[1].hit,probes,casts);
  assert(command.throttle>0&&!command.brake&&trace.lanes[1].room==trace.lanes[1].range&&trace.lanes[1].range>1000);
  assert(trace.lanes[1].parts[0].rolling||trace.lanes[1].parts[1].rolling||!trace.lanes[1].hit);
  assert(probes<=35&&casts<=12);
  {State fast=fresh();fast.pace=8;command=run(fast);assert(command.pace>1.5f&&!command.brake);}
  //a real ledge keeps rejecting even as the horizon contracts
  terrainHeight=[](float y){return y<200?0:100;};s=fresh();casts=probes=0;command=run(s);
  assert(command.brake==1&&!command.throttle&&trace.lanes[1].room<100);
  assert(trace.lanes[1].terrainRetries<=2&&probes<=35&&casts<=12);
  //a placed road piece on the same rise is ground like the landscape, a placed ledge still stops
  terrainHeight=hill;terrainWall=77;s=fresh();command=run(s);
  assert(command.throttle>0&&!command.brake&&trace.lanes[1].room==trace.lanes[1].range);
  terrainHeight=[](float y){return y<200?0:100;};s=fresh();command=run(s);
  assert(command.brake==1&&!command.throttle&&trace.lanes[1].room<100);
  //a vehicle on the rise never enters the retry
  terrainHeight=hill;hullObstacle=77;s=fresh();command=run(s);
  assert(command.brake==1&&!command.throttle&&!trace.lanes[1].terrainRetries);
  hullObstacle=0;terrainWall=0;terrainHeight=[](float y){return y>100&&y<1100?-300.f:0.f;};s=fresh();command=run(s);
  assert(command.brake==1&&!command.throttle);
  terrainHeight=hill;terrainGroundMissing=true;s=fresh();command=run(s);
  assert(command.brake==1&&!command.throttle);terrainGroundMissing=false;
  terrainQueryMissing=true;s=fresh();command=run(s);assert(command.brake==1&&!command.throttle);terrainQueryMissing=false;
  //world changes during the retry abort without using the old reference
  s=fresh();onExact=[](){onGround=[](){++epoch;};};command=run(s);assert(command.brake==1&&!command.throttle);
  s=fresh();onExact=[](){stopAfterGround=2;};command=run(s);assert(command.brake==1&&!command.throttle);
  s=fresh();s.phase=Phase::Blocked;command=run(s);assert(command.brake==1&&!trace.lanes[1].terrainRetries);
  terrainHeight={};
 }
 puts("production journey controller and contact classifier passed on both generated roads");
}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                        *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe), str(root)], check=True)

"""Run the production ride detour service through its journey consumer against doubles of the ground probe, the ray and the hull sweep: a search spread over
frames within its budget, a sweep hit that forces a re-plan, the road it builds and every way a detour ends."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
#the ride detour service and its trip consumer, the trip's road the one the checks ask on
source = "\n".join((root / name).read_text(encoding="utf-8") for name in ("drivables/RideDetour.cpp", "drivables/JourneyDetour.cpp"))
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
query = (root / "drivables/FlightQuery.h").read_text(encoding="utf-8")
params = query[query.index("\tstruct Params"):query.index("\n\t//pipeline hkpCdPoint")]
navigation = (root / "drivables/JourneyNavigation.cpp").read_text(encoding="utf-8")
mount = navigation[navigation.index("\tconstexpr float kFlankSkin"):navigation.index("\n\t}\n", navigation.index("\tbool SweepMount(")) + 4]
fixture = r'''
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESObjectCELL {};
struct TESForm {unsigned refID=0;};
struct TESObjectREFR:TESForm {TESForm*baseForm=nullptr;TESObjectCELL*parentCell=nullptr;NiVector3 position;};
struct hkMatrix3x4 {float cr[3][4];};
#include "dynamics/RoadSectionFollow.h"
#include "dynamics/DetourPlan.h"
#include "dynamics/RecoveryPlacement.h"
#include "drivables/SceneQueries.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/RoadsideGround.h"
#include "dynamics/FlightShellTypes.h"
#include "drivables/JourneyLedger.h"
#include "drivables/JourneyPair.h"
#include "drivables/JourneyContent.h"
#include "drivables/MineHazards.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/JourneyDetour.h"
#include "drivables/LaneSweep.h"
std::vector<std::string> logs;
void Log(const char*format,...){char line[512];va_list args;va_start(args,format);vsnprintf(line,sizeof line,format,args);va_end(args);logs.push_back(line);}
static unsigned Logged(const char*text){unsigned n=0;for(auto&l:logs)n+=l.find(text)!=std::string::npos;return n;}
//walls on the ground: those the rays see, and thin things only the hull's sweep finds. a ground probe over one lands on its top.
//a ray meets one only between its under and over heights: an overhang hangs above the ground, rubble lies below a height
struct Wall {float x0,y0,x1,y1;bool seen=true;unsigned ref=500;float top=150,under=-1e9f,over=1e9f;};
std::vector<Wall> walls;
std::function<bool(float,float)> wet=[](float,float){return false;};
unsigned queries=0,sweeps=0,epoch=1;
//every ray asked, from and to
std::vector<std::pair<NiVector3,NiVector3>> rayLog;
std::function<void()> onQuery;
static bool Enter(const Wall&w,float grow,float ax,float ay,float bx,float by,float&at){
 float t0=0,t1=1,dx=bx-ax,dy=by-ay;const float p[4]={-dx,dx,-dy,dy},q[4]={ax-(w.x0-grow),(w.x1+grow)-ax,ay-(w.y0-grow),(w.y1+grow)-ay};
 for(unsigned i=0;i<4;++i){if(p[i]==0){if(q[i]<0)return false;continue;}float t=q[i]/p[i];if(p[i]<0)t0=std::max(t0,t);else t1=std::min(t1,t);if(t0>t1)return false;}
 at=t0;return true;}
static void Asked(){++queries;if(onQuery){auto copy=onQuery;onQuery={};copy();}}
std::map<unsigned,TESObjectREFR*> live;
//a pilot's own test: its body's sweep meets every wall the hull's does, the navmesh has holes
std::vector<Wall> holes;unsigned pilotCasts=0;
//a pilot's sweep that names what it met but could not place it
bool unplaced=false;
namespace Drivables::LaneSweep {
 bool Cast(TESObjectREFR*ride,uint32_t,const Config&,float halfWidth,const uint32_t*,uint32_t,const Lanes::Point*from,const Lanes::Point&to,bool,Hit&out,bool startContacts){
  Asked();++pilotCasts;assert(startContacts);out={};out.complete=true;
  const float ax=from?from->x:ride->position.x,ay=from?from->y:ride->position.y;float best=2;const Wall*struck=nullptr;
  for(const Wall&w:walls){float at=0;if(Enter(w,halfWidth,ax,ay,to.x,to.y,at)&&at<best){best=at;struck=&w;}}
  if(struck){out.swept=best*std::hypot(to.x-ax,to.y-ay);out.ref=struck->ref;if(!unplaced)out.point={std::clamp(ax+(to.x-ax)*best,struck->x0,struck->x1),std::clamp(ay+(to.y-ay)*best,struck->y0,struck->y1),to.z};}
  return true;}
 uint32_t Floor(TESObjectREFR*,const Lanes::Point*points,uint32_t count,bool started){bool on=started;
  for(uint32_t i=0;i<count;++i){bool off=false;for(const Wall&h:holes)off=off||(points[i].x>=h.x0&&points[i].x<=h.x1&&points[i].y>=h.y0&&points[i].y<=h.y1);
   if(!off)on=true;else if(on)return i;}
  return count;}
}
namespace Drivables {
 struct Config {bool livingMount=false;float steerMax=24;};
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8){return 0x25;}
 namespace OneBody {constexpr float kRestClearance=3.0f;bool IsHull(UInt32 id){return id>=900;}}
 std::vector<UInt32> riddenRides;bool RideVehicleRidden(UInt32 id){return std::find(riddenRides.begin(),riddenRides.end(),id)!=riddenRides.end();}
 float EffectiveDynamicsFrontDistance(const Config&){return 50;}float EffectiveDynamicsRearDistance(const Config&){return 40;}
 namespace JourneyNavigation {std::vector<unsigned> standing;float ClimbAllowance(const Config&){return 20;}
  float RideHalfWidth(const Config&c){return c.livingMount?40.0f:35.0f;}float turnRadius=0;float TurnRadius(const Config&c){return c.livingMount?0.0f:turnRadius;}float mountCircle=0;float MountCircle(const Config&,float){return mountCircle;}bool Stands(unsigned ref){return std::find(standing.begin(),standing.end(),ref)!=standing.end();}}
 namespace JourneyPair {
  Identity Capture(unsigned id,unsigned base){auto it=live.find(id);return it==live.end()?Identity{}:Identity{id,base,epoch,it->second};}
  Identity Rider(unsigned id){return Capture(id,4);}
  TESObjectREFR*Resolve(const Identity&i){auto it=live.find(i.id);return it!=live.end()&&i.world==epoch&&it->second==i.pointer?i.pointer:nullptr;}}
 namespace JourneyContent {Settings population;const Settings&Population(){return population;}}
 namespace MineHazards {std::vector<MineKeepOut::Mine> mines;UInt32 Mines(const MineKeepOut::Mine*&out){out=mines.data();return UInt32(mines.size());}UInt32 Space(const TESObjectCELL*){return 6;}}
 namespace RideNavigationAccess {SceneQueries::Context RayContext(){return {};}SceneQueries::Context GroundContext(){return {};}}
 namespace SceneQueries {
  bool ProbeGroundSelected(const Context&,const GroundRequest&request,const GroundOutputs&out){Asked();*out.height=0;if(out.normal)*out.normal=NiVector3(0,0,1);
   for(const Wall&w:walls)if(request.position.x>=w.x0&&request.position.x<=w.x1&&request.position.y>=w.y0&&request.position.y<=w.y1&&w.top>*out.height){*out.height=w.top;if(out.ownerRefID)*out.ownerRefID=w.ref;}
   return std::fabs(request.position.x)<5000;}
  bool ProbeRay(const Context&,const RayRequest&request,const RayOutputs&out){Asked();rayLog.push_back({request.from,request.to});float best=2;unsigned owner=0;
   for(const Wall&w:walls){float at=0;if(w.seen&&Enter(w,0,request.from.x,request.from.y,request.to.x,request.to.y,at)&&at<best){
    const float z=request.from.z+(request.to.z-request.from.z)*at;if(z>=w.under&&z<=w.over){best=at;owner=w.ref;}}}
   *out.fraction=best<=1?best:1;if(out.complete)*out.complete=true;if(out.ownerRefID)*out.ownerRefID=owner;return best<=1;}
  bool ProbeWaterHeight(const NiVector3&position,TESObjectCELL*,float&height){Asked();height=10;return wet(position.x,position.y);}
 }
}
//each hull sweep's nose, its travel and the drive direction it was given
struct Swept {float nose[3],travel[3],drive[3];};
std::vector<Swept> swept;
namespace FlightQuery {
''' + params + r''';
 bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3&min,FlightShell::Vec3&max,bool=false,int=-1){min={-60,-30,-5};max={60,30,90};return true;}
 bool Execute(TESObjectREFR*,const FlightShell::CastRequest&request,FlightShell::CastResult&out,const Params&params){Asked();++sweeps;out={};out.valid=true;
  assert(params.driveSurface&&params.excludeRefID[0]==3&&params.rotation&&!request.useLiveOrientation);
  swept.push_back({{params.rotation->cr[0][0],params.rotation->cr[0][1],params.rotation->cr[0][2]},{request.endPos.x-request.startPos.x,request.endPos.y-request.startPos.y,request.endPos.z-request.startPos.z},{params.driveDirection.x,params.driveDirection.y,params.driveDirection.z}});
  float best=2;const Wall*struck=nullptr;
  for(const Wall&w:walls){float at=0;if(Enter(w,params.driveMax.y,request.startPos.x,request.startPos.y,request.endPos.x,request.endPos.y,at)&&at<best){best=at;struck=&w;}}
  //the contact lies on the struck thing, nearest where the hull's centre had come to
  if(struck){float cx=request.startPos.x+(request.endPos.x-request.startPos.x)*best,cy=request.startPos.y+(request.endPos.y-request.startPos.y)*best;
   out.hasObstruction=true;out.obstructionFraction=best;out.obstructionRefID=struck->ref;
   out.obstructionPoint={std::clamp(cx,struck->x0,struck->x1),std::clamp(cy,struck->y0,struck->y1),request.startPos.z};}
  return true;}
}
namespace Drivables::JourneyNavigation {
''' + mount + r'''
}
'''
checks = r'''
int main(){using namespace Drivables;using namespace Drivables::JourneyDetour;
 TESObjectCELL cell;TESForm bikeBase,riderBase;bikeBase.refID=2;riderBase.refID=4;
 TESObjectREFR bike,rider;bike.refID=1;bike.baseForm=&bikeBase;bike.parentCell=&cell;rider.refID=3;rider.baseForm=&riderBase;
 RoadSectionFollow::Route road;
 for(unsigned i=0;i<=20;++i)road.nodes.push_back({{0,i*300.0f,0},180,100,4,true});
 assert(!RoadSectionFollow::Prepare(road));
 Config config;
 auto held=[](float solid){JourneyNavigation::Trace trace;trace.rejection="";trace.sensed.stands=true;trace.sensed.lanes[1]={true,true,solid,1.0e9f};return trace;};
 auto standing=[](float progress){RoadSectionFollow::State state;state.progress=state.progressAnchor=progress;state.held=9;return state;};
 //search frames until the job ends, the most world queries any one frame issued
 auto search=[&](unsigned& frames){unsigned most=0;frames=0;for(unsigned guard=0;guard<2000;++guard){unsigned before=queries;Update(1.0f/60);most=std::max(most,queries-before);
   if(Route(0,1)||Logged(" none (")){frames=guard+1;break;}}return most;};
 auto start=[&](){Reset();logs.clear();walls.clear();JourneyContent::population={};live={{1,&bike},{3,&rider}};bike.position={0,3200,3};rider.position={0,3200,3};queries=sweeps=0;};
 {
  //a barrier across the road, the verge on the left walled off, open ground to the right
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  auto trace=held(100);auto state=standing(3200);
  assert(Wanted(0,1,config,road,state,trace,false,0,0,.1f)==Want::Held);
  Ask(0,Want::Held,&bike,3,config,road,state.progress,trace,0);
  assert(Logged("journey detour: bike 00000001 asked (held) at 3200")==1);
  unsigned frames=0,most=search(frames);
  Detour*detour=Route(0,1);
  assert(detour&&frames>1&&most<=kFrameQueries+8*12);
  std::printf("barrier: %u frames, at most %u queries a frame against %u\n",frames,most,kFrameQueries);
  const auto&path=s_job.planner.Path();
  assert(Logged("journey detour: bike 00000001 found")==1&&sweeps>=path.size()-1);
  //the way found is logged point by point
  {char first[64];std::snprintf(first,sizeof first,"journey detour: bike 00000001 way %.0f/%.0f/%.0f room ",path[0].at.x,path[0].at.y,path[0].at.z);assert(Logged(first)==1);}
  //the road it builds starts at the ride, comes back into the trip's road beyond the barrier and keeps the road on past it
  const auto&route=detour->route;
  assert(route.ready&&!route.keepRight&&route.nodes[0].point.x==bike.position.x&&route.nodes[0].point.y==bike.position.y);
  assert(detour->leave==3200&&detour->join>=3500&&detour->joinAt>0&&route.distance.back()>detour->joinAt+500);
  bool out=false;for(const auto&node:route.nodes)out=out||node.point.x>200;assert(out);
  unsigned joinNode=0;while(route.distance[joinNode]<detour->joinAt)++joinNode;
  const auto join=route.nodes[joinNode].point;
  unsigned segment=RoadSectionFollow::Segment(road,detour->join);
  assert(RoadSectionFollow::InStrip(road,segment,join,35)&&std::fabs(join.y-detour->join)<1);
  //the width it keeps is the clear room found either side, never more
  for(unsigned k=1;k<path.size();++k){
   const auto&p=path[k].at;unsigned n=0;while(n<route.nodes.size()&&(route.nodes[n].point.x!=p.x||route.nodes[n].point.y!=p.y))++n;
   assert(n<route.nodes.size()&&route.nodes[n].halfWidth==std::clamp(std::min(path[k].room.left,path[k].room.right),40.0f,1000.0f));
   assert(route.nodes[n].halfWidth>=35+15&&route.nodes[n].speedLimit==4*.5f);}
  for(unsigned i=joinNode+1;i<route.nodes.size();++i)assert(route.nodes[i].point.x==0&&route.nodes[i].halfWidth==180);
  //riding it the trip's road is covered in step, at the join the ride is back on its road
  float main=0;RoadSectionFollow::State on;on.progress=detour->joinAt*.5f;JourneyNavigation::Trace riding;riding.rejection="";
  assert(Advance(0,on,riding,0,.1f,main)==Leg::Riding&&std::fabs(main-(3200+(detour->join-3200)*.5f))<1&&Logged("riding")==1);
  on.progress=detour->joinAt+20;float join2=detour->join;
  assert(Advance(0,on,riding,0,.1f,main)==Leg::Rejoined&&std::fabs(main-(join2+20))<.01f&&!Route(0,1)&&Logged("rejoined")==1);
  //asked again at once it is refused, its interval has not passed
  Ask(0,Want::Held,&bike,3,config,road,state.progress,trace,0);assert(Logged("asked")==1);
  for(unsigned i=0;i<60*13;++i)Update(1.0f/60);
  Ask(0,Want::Held,&bike,3,config,road,state.progress,trace,0);assert(Logged("asked")==2);
 }
 {
  //a post the rays never see stands on the first way found, the hull's sweep strikes it and the way is planned again round it
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  unsigned frames=0;search(frames);
  const auto first=s_job.planner.Path();
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  //on a leg of the first way, clear of every cell centre a ground probe would land on it from
  const auto&la=first[first.size()>3?2:1].at,&lb=first[first.size()>3?3:2].at;
  float px=(la.x+lb.x)*.5f+13,py=(la.y+lb.y)*.5f+13;
  walls.push_back({px-4,py-4,px+4,py+4,false,600});
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  search(frames);
  assert(Route(0,1)&&Logged("sweep hit 00000258")==1&&s_job.planner.Shuts()==1);
  for(const auto&node:Route(0,1)->route.nodes)assert(std::hypot(node.point.x-px,node.point.y-py)>30);
 }
 {
  //a horse has no hull, its way round is swept with rays and kept as wide as its body and margin
  start();config.livingMount=true;walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  unsigned frames=0;search(frames);config.livingMount=false;
  assert(Route(0,1)&&sweeps==0);
  for(unsigned i=1;i<Route(0,1)->route.nodes.size();++i)assert(Route(0,1)->route.nodes[i].halfWidth>=40.0f+15);
 }
 {
  //walled in on every side there is no way, the old ending stands
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340},{200,2900,240,3340},{-240,2900,240,2940},{-240,2900,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  unsigned frames=0;search(frames);
  assert(!Route(0,1)&&Logged("none (no way found)")==1);
 }
 {
  //knocked off its road, it is steered back onto the road ahead
  start();bike.position={600,3000,3};
  RoadSectionFollow::State state;state.progress=state.progressAnchor=3000;JourneyNavigation::Trace lost;lost.rejection="outside road strip";
  Want want=Want::None;for(unsigned i=0;i<40&&want==Want::None;++i)want=Wanted(0,1,config,road,state,lost,false,0,0,.1f);
  assert(want==Want::Beside);
  //moving, or held by the drive, it asks for nothing
  assert(Wanted(0,1,config,road,state,lost,false,0,3,.1f)==Want::None&&Wanted(0,1,config,road,state,lost,true,0,0,.1f)==Want::None);
  Ask(0,want,&bike,3,config,road,state.progress,lost,-1.5707963f);
  unsigned frames=0;search(frames);
  Detour*detour=Route(0,1);
  assert(detour&&Logged("asked (beside its road)")==1&&detour->join>=3150);
  //a frame on the way round it never gets is given up, the ride is let back to its road
  float main=0;RoadSectionFollow::State on;JourneyNavigation::Trace none;none.rejection="outside road strip";
  Leg leg=Leg::Riding;for(unsigned i=0;i<40&&leg==Leg::Riding;++i)leg=Advance(0,on,none,0,.1f,main);
  assert(leg==Leg::Lost&&!Route(0,1)&&Logged("dropped (no frame on the way round)")==1);
 }
 {
  //what the follower goes round or waits on itself asks for no way round
  start();auto state=standing(3200);
  auto person=held(300);person.sensed.lanes[1].person=150;assert(Wanted(0,1,config,road,state,person,false,0,0,.1f)==Want::None);
  auto moving=held(300);moving.sensed.stands=false;assert(Wanted(0,1,config,road,state,moving,false,0,0,.1f)==Want::None);
  auto early=standing(3200);early.held=RoadSectionFollow::kLeaveAfter;assert(Wanted(0,1,config,road,early,held(300),false,0,0,.1f)==Want::None);
  auto aside=standing(3200);aside.side=1;assert(Wanted(0,1,config,road,aside,held(300),false,0,0,.1f)==Want::None);
  JourneyContent::population.detours=false;assert(Wanted(0,1,config,road,state,held(300),false,0,0,.1f)==Want::None);
  Ask(0,Want::Held,&bike,3,config,road,state.progress,held(300),0);assert(!Logged("asked"));
 }
 {
  //one search at a time: a second ride waits for the first to finish
  start();TESObjectREFR other;other.refID=11;other.baseForm=&bikeBase;other.parentCell=&cell;other.position={0,1000,3};live[11]=&other;
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  Ask(1,Want::Held,&other,3,config,road,standing(1000).progress,held(100),0);
  assert(Logged("asked")==1);
 }
 {
  //every way a ride leaves its way round ends it: dropped by its trip, blocked on it, a reset, its slot taken by another ride, the pair gone mid search
  auto ready=[&](){start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);unsigned f=0;search(f);assert(Route(0,1));};
  ready();Drop(0,"trip ended");assert(!Route(0,1)&&Logged("dropped (trip ended)")==1);
  ready();{float main=0;RoadSectionFollow::State on;on.phase=RoadSectionFollow::Phase::Blocked;JourneyNavigation::Trace t;t.rejection="";
   assert(Advance(0,on,t,0,.1f,main)==Leg::Blocked&&!Route(0,1)&&Logged("dropped (blocked on the way round)")==1);}
  ready();{float main=0;RoadSectionFollow::State on;on.stalled=29;JourneyNavigation::Trace t;t.rejection="";assert(Advance(0,on,t,0,.1f,main)==Leg::Riding&&Route(0,1));
   on.phase=RoadSectionFollow::Phase::Invalid;assert(Advance(0,on,t,0,.1f,main)==Leg::Blocked&&!Route(0,1));}
  ready();Reset();assert(!Route(0,1));
  ready();Wanted(0,77,config,road,standing(3200),held(100),false,0,0,.1f);assert(!Route(0,1)&&!Route(0,77));
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  Update(1.0f/60);Drop(0,"rider dismounted");assert(!s_job.running&&Logged("none (rider dismounted)")==1);
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  onQuery=[&](){live.erase(3);};Update(1.0f/60);assert(!s_job.running&&!Route(0,1)&&Logged("none (the pair changed during a query)")==1);
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  ++epoch;Update(1.0f/60);assert(!s_job.running&&Logged("none (the pair is gone)")==1);
  //a ride that has rolled away from where its search began does not take the way found from there
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  bike.position={0,3150,3};unsigned f=0;search(f);assert(!Route(0,1)&&Logged("none (the ride moved while its way was sought)")==1);
 }
 {
  //a live mine's keep-out is no ground to ride, the rays never see the mine
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  MineHazards::mines={{700,6,300,3320,0,120}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  unsigned f=0;search(f);Detour*detour=Route(0,1);
  assert(detour);for(unsigned i=1;i<detour->route.nodes.size();++i){auto a=detour->route.nodes[i-1].point,b=detour->route.nodes[i].point;
   for(float t=0;t<=1;t+=.05f)assert(std::hypot(a.x+(b.x-a.x)*t-300,a.y+(b.y-a.y)*t-3320)>120);}
  MineHazards::mines.clear();
 }
 {
  //a wheeled ride nose-on to a wall with its road behind it: stood a second it asks astern, its way opens backing up along its circle and rides on forwards
  start();JourneyNavigation::turnRadius=160;walls={{-300,3110,300,3130}};
  const float pi=3.14159265f;
  auto trace=held(1000);trace.sensed.stands=false;RoadSectionFollow::State state;state.progress=state.progressAnchor=3200;
  for(unsigned i=0;i<3;++i)assert(Wanted(0,1,config,road,state,trace,false,pi,0,.25f)==Want::None);
  assert(Wanted(0,1,config,road,state,trace,false,pi,0,.25f)==Want::Astern);
  //moving, or turned less than a quarter from its road, it asks for nothing
  assert(Wanted(0,1,config,road,state,trace,false,pi,2,.25f)==Want::None);
  for(unsigned i=0;i<8;++i)assert(Wanted(0,1,config,road,state,trace,false,1.4f,0,.25f)==Want::None);
  Ask(0,Want::Astern,&bike,3,config,road,3200,trace,pi);
  assert(Logged("asked (facing away from its road) at 3200")==1&&Searching(0,1));
  swept.clear();
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  Detour*detour=Route(0,1);
  const auto path=s_job.planner.Path();const unsigned shift=s_job.planner.ForwardFrom();
  assert(detour&&s_job.back==0&&shift>0&&shift+1<path.size()&&detour->backing&&detour->planned&&detour->backs==shift);
  for(unsigned k=1;k<=shift;++k)assert(path[k].reverse&&detour->back[k-1].x==path[k].at.x&&detour->back[k-1].y==path[k].at.y);
  assert(detour->route.nodes[0].point.x==path[shift].at.x&&detour->route.nodes[0].point.y==path[shift].at.y&&Logged("backs through")==1);
  std::printf("astern: %zu points, forward from %u\n",path.size(),shift);
  //each leg's hull is swept facing its body, opposite its travel where it backs, its drive direction along its travel always
  assert(swept.size()>=path.size()-1);
  for(unsigned i=0;i+1<path.size();++i){const Swept&s=swept[swept.size()-(path.size()-1)+i];
   const float tx=path[i+1].at.x-path[i].at.x,ty=path[i+1].at.y-path[i].at.y,run=std::hypot(tx,ty),nose=(s.nose[0]*tx+s.nose[1]*ty)/run;
   assert(std::fabs(s.travel[0]-tx)<.01f&&std::fabs(s.travel[1]-ty)<.01f&&s.drive[0]*tx+s.drive[1]*ty>0);
   assert(path[i+1].reverse?nose<-.99f:nose>.99f);}
  //backing it steers for each point in turn, a point to the body's right with steer to the right: backing, steer to the right swings the rear to the right
  RoadSectionFollow::State on;JourneyNavigation::Trace t;t.rejection="";float main=0;unsigned steered=0;
  for(unsigned k=0;k<detour->backs;++k){
   const auto from=k?detour->back[k-1]:detour->backFrom,to=detour->back[k],before=k>1?detour->back[k-2]:detour->backFrom;
   const float body=k?std::atan2(from.x-before.x,from.y-before.y)+pi:pi;
   t.at={from.x,from.y,3};s_rides[0].detour.backed=0;
   for(unsigned i=0;i<40;++i)assert(Advance(0,on,t,body,.05f,main)==Leg::Riding&&detour->backing&&detour->backAt==k&&main==3200);
   const float rx=std::cos(body),ry=-std::sin(body),across=(to.x-from.x)*rx+(to.y-from.y)*ry;
   const float ax=from.x-std::sin(body)*40,ay=from.y-std::cos(body)*40,axle=(to.x-ax)*rx+(to.y-ay)*ry;
   if(std::fabs(across)>5&&across*axle>0){assert(across>0?detour->steer>.05f:detour->steer<-.05f);++steered;}
   assert(std::fabs(detour->steer)<=1);
   t.at={to.x,to.y,3};assert(Advance(0,on,t,body,.05f,main)==Leg::Riding);
   char line[64];std::snprintf(line,sizeof line,"reached backing point %u of %u,",k+1,detour->backs);assert(Logged(line)==1);}
  assert(steered>0&&!detour->backing&&Logged("backed to where it rides on forwards")==1);
  //it rides on forwards from there and comes back onto its road
  on.progress=detour->joinAt+20;assert(Advance(0,on,t,0,.1f,main)==Leg::Rejoined&&!Route(0,1));
  //something behind it as it opens its way backing up ends the way round, the ride asks again later
  start();walls={{-300,3110,300,3130}};Ask(0,Want::Astern,&bike,3,config,road,3200,trace,pi);
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  detour=Route(0,1);assert(detour&&detour->planned&&detour->backing);
  walls.push_back({-200,3220,200,3240});Update(1.0f/60);assert(Logged("backing stopped short of point 1 of")==1&&Route(0,1));
  t.at={0,3200,3};on={};assert(Advance(0,on,t,pi,.1f,main)==Leg::Lost&&!Route(0,1)&&Logged("dropped (backing stopped short of its reverse opening)")==1);
  //out of time short of it the same
  start();walls={{-300,3110,300,3130}};Ask(0,Want::Astern,&bike,3,config,road,3200,trace,pi);
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  detour=Route(0,1);assert(detour&&detour->planned&&detour->backTime>=8);
  Leg leg=Leg::Riding;for(unsigned i=0;i<1000&&leg==Leg::Riding;++i)leg=Advance(0,on,t,pi,.1f,main);
  assert(leg==Leg::Lost&&Logged("out of time")==1&&!Route(0,1));
  //a mount turns where it stands: it never asks astern and never backs
  start();config.livingMount=true;walls={{-300,3110,300,3130}};
  for(unsigned i=0;i<8;++i)assert(Wanted(0,1,config,road,state,trace,false,pi,0,.25f)==Want::None);
  Ask(0,Want::Astern,&bike,3,config,road,3200,trace,pi);
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  detour=Route(0,1);assert(detour&&!detour->backing&&!detour->planned&&s_job.planner.ForwardFrom()==0);
  config.livingMount=false;JourneyNavigation::turnRadius=0;
 }
 {
  //held on its way round it asks again from where it stands, what stopped it shut out of the new search, the way found replaces the old
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,3200,held(100),0);unsigned f=0;search(f);
  Detour*detour=Route(0,1);assert(detour);
  const auto first=s_job.planner.Path();const float goal=detour->goal;
  assert(goal==s_job.request.goal&&first.size()>=3&&detour->route.nodes[0].point.y==3200);
  const auto a=first[1].at,b=first[2].at;const float cx=a.x+(b.x-a.x)*.75f,cy=a.y+(b.y-a.y)*.75f,heading=std::atan2(b.x-a.x,b.y-a.y);
  bike.position={a.x,a.y,3};
  auto stuck=held(60);stuck.lanes[1].hit=777;stuck.lanes[1].contact={cx,cy,0};
  RoadSectionFollow::State way;way.progress=way.progressAnchor=100;way.held=9;
  for(unsigned i=0;i<60*13;++i)Update(1.0f/60);
  assert(Wanted(0,1,config,detour->route,way,stuck,false,heading,0,.1f)==Want::Held);
  Ask(0,Want::Held,&bike,3,config,road,3300,stuck,heading);
  assert(Logged("planning again on its way round, try 1 of 3, 1 shut, its contact")==1);
  //it stands held on its old way while the search runs
  assert(Searching(0,1)&&Route(0,1)==detour&&detour->route.nodes[0].point.y==3200);
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  assert(Route(0,1)==detour&&Logged("found again from its way round")==1&&detour->goal==goal&&detour->leave==3300);
  assert(detour->route.nodes[0].point.x==a.x&&detour->route.nodes[0].point.y==a.y);
  for(const auto&node:detour->route.nodes)assert(std::hypot(node.point.x-cx,node.point.y-cy)>30);
  //the contact stays shut for a later try at the same blockage
  for(unsigned i=0;i<60*13;++i)Update(1.0f/60);
  Ask(0,Want::Held,&bike,3,config,road,3300,held(60),heading);
  assert(Logged("try 2 of 3, 1 shut")==1&&Logged("its contact 00000309 at")==1);
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  for(const auto&node:Route(0,1)->route.nodes)assert(std::hypot(node.point.x-cx,node.point.y-cy)>30);
 }
 {
  //walled in where it stands every try finds no way and its old way stays, after the last its trip's road is blocked
  auto ready=[&](){start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,3200,held(100),0);unsigned f=0;search(f);assert(Route(0,1));
   const auto p=s_job.planner.Path()[1].at;bike.position={p.x,p.y,3};
   walls.push_back({p.x-80,p.y-80,p.x+80,p.y-60});walls.push_back({p.x-80,p.y+60,p.x+80,p.y+80});walls.push_back({p.x-80,p.y-80,p.x-60,p.y+80});walls.push_back({p.x+60,p.y-80,p.x+80,p.y+80});};
  RoadSectionFollow::State on;on.progress=100;JourneyNavigation::Trace t;t.rejection="";float main=0;
  auto tryAgain=[&](unsigned k){for(unsigned i=0;i<60*13;++i)Update(1.0f/60);
   Ask(0,Want::Held,&bike,3,config,road,3300,held(60),0);
   char line[96];std::snprintf(line,sizeof line,"planning again on its way round, try %u of 3, 0 shut",k);assert(Logged(line)==1);
   for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
   assert(Logged("none (no way found)")==k&&Route(0,1));};
  ready();Detour*detour=Route(0,1);
  for(unsigned k=1;k<=3;++k){tryAgain(k);if(k<3)assert(Advance(0,on,t,0,.1f,main)==Leg::Riding&&Route(0,1)==detour);}
  assert(Logged("tries used up on its way round, 3 of 3")==1&&Logged("tries used up")==1);
  assert(Advance(0,on,t,0,.1f,main)==Leg::Blocked&&!Route(0,1)&&Logged("dropped (no way round after its tries)")==1);
  //tries made from a way round are forgotten once the ride is back on its road
  ready();detour=Route(0,1);tryAgain(1);tryAgain(2);
  on.progress=detour->joinAt+20;assert(Advance(0,on,t,0,.1f,main)==Leg::Rejoined&&s_rides[0].tries==0&&s_rides[0].shuts==0&&!s_rides[0].spent);
  //and when the way round is dropped
  ready();tryAgain(1);Drop(0,"trip ended");assert(s_rides[0].tries==0);
 }
 {
  //a wheeled ride stood closer to the barrier than its circle swings out in: it stands while its way is sought, the way starts straight back of it, it rolls there and then rides
  start();JourneyNavigation::turnRadius=120;walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);assert(Searching(0,1)&&!Searching(1,1)&&!Searching(0,2));
  unsigned f=0;search(f);Detour*detour=Route(0,1);
  assert(detour&&!Searching(0,1)&&detour->backing&&detour->back[0].x==0&&detour->back[0].y<=3200-DetourPlan::kCell&&detour->route.nodes[0].point.y==detour->back[detour->backs-1].y);
  const auto&path=s_job.planner.Path();
  for(unsigned k=2;k<path.size();++k){
   float h0=std::atan2(path[k-1].at.x-path[k-2].at.x,path[k-1].at.y-path[k-2].at.y)+(path[k-1].reverse?3.14159265f:0),h1=std::atan2(path[k].at.x-path[k-1].at.x,path[k].at.y-path[k-1].at.y)+(path[k].reverse?3.14159265f:0);
   assert(std::fabs(std::remainder(h1-h0,6.2831853f))<=.7954f);}
  float main=0;RoadSectionFollow::State on;on.progress=50;JourneyNavigation::Trace t;t.rejection="";t.at={0,3200,3};
  assert(Advance(0,on,t,0,.1f,main)==Leg::Riding&&detour->backing&&main==3200&&detour->state.progress==0);
  Update(1.0f/60);assert(detour->backing);
  for(unsigned k=0;k<detour->backs;++k){t.at={detour->back[k].x,detour->back[k].y+10,3};assert(Advance(0,on,t,0,.1f,main)==Leg::Riding);}assert(!detour->backing&&Logged("backed to")==1);
  assert(Advance(0,on,t,0,.1f,main)==Leg::Riding&&detour->state.progress==50);
  //a thing close behind stops a ride backing through its reverse opening short of it
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);search(f);detour=Route(0,1);
  assert(detour&&detour->backing);walls.push_back({-200,3150,200,3170});Update(1.0f/60);assert(detour->planned&&detour->stopped&&Logged("backing stopped short")==1);
  //a horse turns where it stands and backs nowhere
  start();config.livingMount=true;walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);search(f);detour=Route(0,1);
  assert(detour&&!detour->backing&&detour->route.nodes[0].point.y==3200);config.livingMount=false;
  JourneyNavigation::turnRadius=0;
 }
 {
  //a ride under way stood on the line is neither a thing to go round nor raised ground, the same hull parked is gone round
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340},{240,3250,330,3420,true,950,60}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);unsigned f=0;search(f);
  assert(Route(0,1));float through=0;for(const auto&p:s_job.planner.Path())through=std::max(through,p.at.x);
  start();JourneyNavigation::standing={950};walls={{-200,3300,200,3340},{-1200,3150,-200,3340},{240,3250,330,3420,true,950,60}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);search(f);
  assert(Route(0,1));float round=0;for(const auto&p:s_job.planner.Path())round=std::max(round,p.at.x);
  assert(through<330+35+15&&round>=330+35+15);JourneyNavigation::standing.clear();
 }
 {
  //a ridden mount standing on the way a horse would take is no wall to the rays, the search shuts it by its bounds where it stands
  start();config.livingMount=true;walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);unsigned f=0;search(f);
  assert(Route(0,1));const auto first=s_job.planner.Path();
  const auto la=first[first.size()>3?2:1].at,lb=first[first.size()>3?3:2].at;
  const float mx=(la.x+lb.x)*.5f,my=(la.y+lb.y)*.5f;
  auto met=held(100);met.standing={mx,my,0};met.standingRadius=60;
  start();walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,met,0);search(f);
  assert(Route(0,1)&&s_job.planner.Shuts()==0&&s_rides[0].shuts==0);
  const auto&route=Route(0,1)->route.nodes;
  for(unsigned i=1;i<route.size();++i)for(float k=0;k<=1;k+=.05f)
   assert(std::hypot(route[i-1].point.x+(route[i].point.x-route[i-1].point.x)*k-mx,route[i-1].point.y+(route[i].point.y-route[i-1].point.y)*k-my)>60+40.0f);
  //a ride knocked off its road seeks its way back past nothing it met standing
  start();bike.position={600,3000,3};RoadSectionFollow::State lost;lost.progress=lost.progressAnchor=3000;
  auto beside=met;beside.rejection="outside road strip";Ask(0,Want::Beside,&bike,3,config,road,3000,beside,-1.5707963f);
  assert(Searching(0,1)&&s_job.standingRadius==0);
  config.livingMount=false;
 }
 {
  //a horse's rays: its centre and both flanks, each flank starting no further out than its side of the ride is open
  auto live=[](void*){return true;};
  auto sweep=[&](){JourneyNavigation::MountSweep out;
   assert(JourneyNavigation::SweepMount(NiVector3(0,3200,63),NiVector3(0,3600,63),62.5f,0,0x25,&bike,3,nullptr,live,nullptr,out)&&out.complete&&out.rays==10);return out;};
  auto crosses=[&](float x){float fraction=1;bool finished=false;unsigned owner=0;
   return SceneQueries::ProbeRay({},{NiVector3(x,3200,63),NiVector3(x,3600,63),0x25,true,1,3,true},{&fraction,nullptr,nullptr,nullptr,nullptr,nullptr,&finished,nullptr,&owner});};
  for(float side:{-1.0f,1.0f}){
   //a thin fence 39 beside the ride, between its centre and its flank, running away from its course
   walls.clear();
   for(unsigned k=0;k<12;++k){float a=39+6.0f*k,b=a+6;walls.push_back({side>0?a:-b,3150+20.0f*k,side>0?b:-a,3170+20.0f*k,true,510});}
   assert(crosses(62.5f*side)&&!crosses(43*side));
   assert(!sweep().hit);
   //a wall across the course ahead stands in its way, the fence beside it notwithstanding
   walls.push_back({-100,3400,100,3406,true,520});
   auto across=sweep();assert(across.hit&&across.owner==520&&std::fabs(across.share-.5f)<.01f&&std::fabs(across.point.y-3400)<.5f);
   //a wall end reaching into the flank's path ahead from beyond the ride's side stands in its way
   walls={{side>0?55.0f:-140.0f,3400,side>0?140.0f:-55.0f,3406,true,530}};
   auto end=sweep();assert(end.hit&&end.owner==530&&std::fabs(end.share-.5f)<.01f&&std::fabs(end.point.x-62.5f*side)<.5f);
  }
  //a ride under way on the course is no thing in the way, what the caller disregards counts as clear
  walls={{-100,3400,100,3406,true,950}};
  {JourneyNavigation::MountSweep out;assert(JourneyNavigation::SweepMount(NiVector3(0,3200,63),NiVector3(0,3600,63),62.5f,0,0x25,&bike,3,[](void*,unsigned o){return o==950;},live,nullptr,out)&&!out.hit);}
  //the caller's liveness is asked after every ray, a failed one ends the sweep at once
  {JourneyNavigation::MountSweep out;assert(!JourneyNavigation::SweepMount(NiVector3(0,3200,63),NiVector3(0,3600,63),62.5f,0,0x25,&bike,3,nullptr,[](void*){return false;},nullptr,out)&&out.rays==1);}
  //the planner sweeps a horse's first leg from where it stands, as its follower does, not from the ground the search probed under it
  start();config.livingMount=true;bike.position={0,3200,38};walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);rayLog.clear();
  unsigned frames=0;search(frames);config.livingMount=false;
  assert(Route(0,1));
  const auto&path=s_job.planner.Path();bool fromRide=false,fromGround=false;
  for(const auto&r:rayLog)if(r.first.x==path[0].at.x&&r.first.y==path[0].at.y){
   fromRide=fromRide||r.first.z==38+JourneyNavigation::kMountSweepLift;
   fromGround=fromGround||r.first.z==path[0].at.z+OneBody::kRestClearance+JourneyNavigation::kMountSweepLift;}
  assert(path[0].at.z==0&&fromRide&&!fromGround);
  bike.position={0,3200,3};
 }
 {
  //a horse's rays sweep a low line at what it steps up, judging what they strike there, and a top line just under its top, its planner's short probes reach down to just over what it steps up
  using JourneyNavigation::kMountSweepLift;using JourneyNavigation::kMountSweepTop;
  assert(kMountSweepLift==JourneyNavigation::kMountClimb&&kMountSweepLift<kMountSweepTop&&kMountSweepTop==JourneyNavigation::kMountTop-JourneyNavigation::kUnderTop);
  auto live=[](void*){return true;};
  const float stands=3,between=stands+(kMountSweepLift+kMountSweepTop)*.5f;
  auto sweep=[&](){JourneyNavigation::MountSweep out;
   assert(JourneyNavigation::SweepMount(NiVector3(0,3200,stands+kMountSweepLift),NiVector3(0,3600,stands+kMountSweepLift),62.5f,0,0x25,&bike,3,nullptr,live,nullptr,out)&&out.complete);return out;};
  //an overhang across the course, hanging between its low and top lines, stops it: a hanging chassis, a low beam
  walls={{-100,3400,100,3406,true,540,0,between}};
  {auto met=sweep();assert(met.hit&&met.owner==540&&std::fabs(met.share-.5f)<.01f&&met.point.z>=between);}
  //one hanging beside its flank reaches the flank's ray, one hanging over its top line does not
  walls={{40,3400,140,3406,true,541,0,between}};assert(sweep().hit);
  walls={{-100,3400,100,3406,true,542,0,stands+kMountSweepTop+10}};assert(!sweep().hit);
  //rubble and kerbs below what it steps up never reach its body
  walls={{-100,3400,100,3406,true,543,0,-1e9f,stands+JourneyNavigation::kMountClimb}};assert(!sweep().hit);
  //a face whose top stands more than its step over the ground before it stops it, a barrier 58 tall sunk to stand 35 over the road among them,
  //its top read past where the low line strikes it and only what the low line alone strikes judged
  walls={{-100,3400,100,3440,true,546,35,-1e9f,35}};
  {auto met=sweep();assert(met.hit&&met.owner==546&&std::fabs(met.share-.5f)<.01f&&met.probes==2&&!met.steps);}
  walls={{-100,3400,100,3440,true,546,150}};{auto met=sweep();assert(met.hit&&met.owner==546&&!met.probes);}
  //the same face on a slab it stands within a step of is stepped onto, as is a crest of rolling ground it walks up and over
  walls={{-100,3380,100,3480,true,547,10,-1e9f,10},{-100,3400,100,3440,true,548,35,-1e9f,35}};
  {auto met=sweep();assert(!met.hit&&met.steps==3&&met.probes==6);}
  walls.clear();
  for(int k=1;k<=20;++k){const float top=6.0f*(k<=10?k:21-k);walls.push_back({-100,3290+10.0f*k,100,3300+10.0f*k,true,549,top,-1e9f,top});}
  {auto met=sweep();assert(!met.hit&&met.steps==3);}
  //the planner keeps the same span for its probes, and its leg sweep meets the overhang its follower would
  start();config.livingMount=true;walls={{-200,3300,200,3340},{-1200,3150,-200,3340}};
  Ask(0,Want::Held,&bike,3,config,road,standing(3200).progress,held(100),0);
  assert(s_job.low==JourneyNavigation::kMountClimb+JourneyNavigation::kOverClimb&&s_job.high==kMountSweepTop);
  unsigned f=0;search(f);assert(Route(0,1));
  const auto a=s_job.planner.Path()[0].at,b=s_job.planner.Path()[1].at;
  const float mx=(a.x+b.x)*.5f,my=(a.y+b.y)*.5f;
  Probe probe{s_job,&bike,0x25};bool hit=false;DetourPlan::Point contact;UInt32 struck=0;
  walls={{mx-90,my-90,mx+90,my+90,true,544,0,between}};
  assert(Sweep(probe,0,hit,contact,struck)&&hit&&struck==544);
  walls={{mx-90,my-90,mx+90,my+90,true,545,0,-1e9f,a.z+JourneyNavigation::kMountClimb}};
  assert(Sweep(probe,0,hit,contact,struck)&&!hit);
  config.livingMount=false;
 }
 {
  //a ride meaning to move along a lane it reads clear that gets nowhere asks for another way once its stall clock passes its share of the limit
  start();
  JourneyNavigation::Trace clear;clear.rejection="";clear.sensed.lanes[1]={true,true,600,600};
  auto stalled=[](float seconds){RoadSectionFollow::State s;s.progress=s.progressAnchor=3200;s.pace=1;s.stalled=seconds;return s;};
  const float after=kStalledShare*RoadSectionFollow::kStallLimit;
  assert(after<RoadSectionFollow::kStallLimit&&after>kHeldAfter);
  assert(Wanted(0,1,config,road,stalled(after-.1f),clear,false,0,1,.1f)==Want::None);
  assert(Wanted(0,1,config,road,stalled(after),clear,false,0,1,.1f)==Want::Stalled);
  //not while a person keeps it waiting, a ride under way ahead queues it, it means to stand, or the drive holds it
  {auto waiting=stalled(after);waiting.personWait=.5f;assert(Wanted(0,1,config,road,waiting,clear,false,0,1,.1f)==Want::None);}
  {auto queue=clear;queue.sensed.lanes[1].solid=300;queue.sensed.lanes[1].ride=true;assert(Wanted(0,1,config,road,stalled(after),queue,false,0,1,.1f)==Want::None);}
  {auto still=stalled(after);still.pace=0;assert(Wanted(0,1,config,road,still,clear,false,0,1,.1f)==Want::None);}
  assert(Wanted(0,1,config,road,stalled(after),clear,true,0,1,.1f)==Want::None);
  //held behind a standing thing it is still the held ask
  {auto stood=held(100);auto s=stalled(after);s.held=9;assert(Wanted(0,1,config,road,s,stood,false,0,0,.1f)==Want::Held);}
  //asked, the ground just past its front is shut out of the search, nothing sensed names what stops it
  Ask(0,Want::Stalled,&bike,3,config,road,3200,clear,0);
  const float ahead=3200+50+kStalledAhead;
  {char line[96];std::snprintf(line,sizeof line,"asked (stalled) at 3200, 0/3200/3, goal %.0f, the ground ahead at 0/%.0f/3",3200+kGoalPast,ahead);assert(Logged(line)==1);}
  assert(Searching(0,1)&&s_job.aheadRadius==kStalledShut&&std::string(Asked(0,1))=="stalled");
  //searching already it asks nothing more
  assert(Wanted(0,1,config,road,stalled(after),clear,false,0,1,.1f)==Want::None);
  unsigned f=0;search(f);Detour*detour=Route(0,1);
  assert(detour&&std::string(Asked(0,1))=="stalled");
  for(unsigned i=1;i<detour->route.nodes.size();++i){auto a=detour->route.nodes[i-1].point,b=detour->route.nodes[i].point;
   if(a.y>ahead+kStalledShut+200)break;
   for(float t=0;t<=1;t+=.05f)assert(std::hypot(a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t-ahead)>kStalledShut);}
  //on its way round the ask is one of its counted tries, the ground ahead of it kept shut for the next
  const auto p=detour->route.nodes[2].point;const float heading=std::atan2(p.x-detour->route.nodes[1].point.x,p.y-detour->route.nodes[1].point.y);
  bike.position={p.x,p.y,3};
  for(unsigned i=0;i<60*13;++i)Update(1.0f/60);
  RoadSectionFollow::State way=stalled(after);way.progress=way.progressAnchor=100;
  assert(Wanted(0,1,config,detour->route,way,clear,false,heading,1,.1f)==Want::Stalled);
  Ask(0,Want::Stalled,&bike,3,config,road,3300,clear,heading);
  assert(Logged("planning again on its way round, try 1 of 3, 1 shut, the ground ahead at")==1&&s_rides[0].tries==1&&s_rides[0].shuts==1&&s_rides[0].shut[0].radius==kStalledShut);
  for(unsigned guard=0;guard<2000&&s_job.running;++guard)Update(1.0f/60);
  //backing through a planned opening it asks nothing
  if(Route(0,1)){Route(0,1)->backing=true;assert(Wanted(0,1,config,Route(0,1)->route,way,clear,false,heading,1,.1f)==Want::None);Route(0,1)->backing=false;}
  //a way round that ends forgets why it was asked
  Drop(0,"trip ended");assert(!*Asked(0,1));
 }
 std::puts("journey detour glue contracts passed");
}
'''
if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
        cpp.write_text(fixture + source + checks, encoding="utf-8")
        for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                            *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

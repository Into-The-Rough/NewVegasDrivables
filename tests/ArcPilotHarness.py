"""Run the production trial pilot on a straight patrol road against doubles of its body sweep and the navmesh, the ride moved by a
plain kinematic model of its pace and rein: its lane looked along ahead, a static met there asked a way round from its lane ahead
while it still rolls, a path falling short of that static not chosen over its lane, a ride on its lane passed on the right, and
what it does with no way to be planned. A model of the ride, not the game: it says what the code asks for, not what a horse does."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
pilot = "\n".join(s for s in (root / "drivables/ArcPilot.cpp").read_text(encoding="utf-8").splitlines() if not s.startswith("#include"))

fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;
#include "src/LaneDrive.h"
#include "dynamics/DriverModel.h"
#include "dynamics/MineKeepOut.h"
#include "src/BuildMode.h"
#include "src/RoadTrafficAccess.h"
#include "drivables/LaneSweep.h"
#include "drivables/WanderPeople.h"
#include "drivables/TrafficDraw.h"
#include "drivables/ArcPilot.h"
struct NiVector3 {float x=0,y=0,z=0;};
struct TESObjectCELL {};
struct TESForm {UInt32 refID=0;bool actor=false,dead=false;bool GetIsReference()const{return true;}bool IsActor()const{return actor;}};
struct TESObjectREFR:TESForm {NiVector3 position;TESObjectCELL*parentCell=nullptr;};
struct CharacterController {void*refObject=nullptr;};
struct BaseProcess {CharacterController*GetCharacterController(){return nullptr;}};
struct Actor:TESObjectREFR {BaseProcess*baseProcess=nullptr;bool GetDead()const{return dead;}};
std::vector<std::string> logs;
void Log(const char*format,...){char line[1024];va_list args;va_start(args,format);vsnprintf(line,sizeof line,format,args);va_end(args);logs.push_back(line);}
static unsigned Logged(const char*text){unsigned n=0;for(auto&l:logs)n+=l.find(text)!=std::string::npos;return n;}
std::map<UInt32,TESForm*> forms;
TESForm*LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
//a box on the ground the body's sweep meets, a ridden ride is one too
struct Wall {float x0,y0,x1,y1;UInt32 ref;};
std::vector<Wall> walls;
std::vector<UInt32> ridden;
unsigned casts=0;
//where the navmesh is not: off, a band 60 wide across the road at y = 2000 running further on the further right or the further left, or all the ground left of x = -40
enum class Hole {None,SeamRight,SeamLeft,EdgeLeft} hole=Hole::None;
bool Navmeshed(float x,float y){
 if(hole==Hole::SeamRight){return !(y>=2000+x&&y<2060+x);}
 if(hole==Hole::SeamLeft){return !(y>=2000-x&&y<2060-x);}
 return hole!=Hole::EdgeLeft||x>=-40;}
static bool Enter(const Wall&w,float grow,float ax,float ay,float bx,float by,float&at){
 float t0=0,t1=1,dx=bx-ax,dy=by-ay;const float p[4]={-dx,dx,-dy,dy},q[4]={ax-(w.x0-grow),(w.x1+grow)-ax,ay-(w.y0-grow),(w.y1+grow)-ay};
 for(unsigned i=0;i<4;++i){if(p[i]==0){if(q[i]<0)return false;continue;}float t=q[i]/p[i];if(p[i]<0)t0=std::max(t0,t);else t1=std::min(t1,t);if(t0>t1)return false;}
 at=t0;return true;}
namespace Drivables {
 struct Config {UInt8 livingMount=1;float mountGallopTurnScale=.5f,topSpeed=800,mountTurnRate=90,mountTurnAttack=0;};
 struct DriveActions {float throttle=0,brake=0,reverse=0,steer=0,pace=0;bool analogueSteer=false;};
 enum RideState : UInt32 {kState_None=0};
 bool RideVehicleRidden(UInt32 ref){return std::find(ridden.begin(),ridden.end(),ref)!=ridden.end();}
 UInt32 RideStateForVehicle(UInt32){return kState_None;}
 UInt32 GetPlayerVehicle(){return 0;}
 namespace RideContinuation {struct Token {};Token Capture(){return {};}bool Current(const Token&){return true;}}
 namespace SpawnTiming {double NowMs(){return 0;}}
 namespace Traffic {UInt32 RiderOfRide(UInt32 ride){return ride+2;}}
 namespace LaneRuntime {Lanes::Vehicle Body(UInt32,const Config&,float){Lanes::Vehicle v;v.wheelbase=200;v.halfWidth=40;v.front=110;v.rear=90;v.braking=4;v.accel=2;return v;}}
 namespace PatrolRoads {
  struct Bound {UInt32 vehID=0,serial=0,road=0;UInt8 direction=0;float along=0,cruise=-1;bool held=false,turnRound=false,away=false;};
  std::vector<Lanes::Road> roads;const std::vector<Lanes::Road>&Roads(){return roads;}
  UInt32 Generation(){return 1;}UInt32 Serial(UInt32){return 7;}const char*RoadName(UInt32){return "test road";}
  std::vector<Bound> bound;UInt32 Bindings(Bound*out,UInt32 max){UInt32 n=0;for(auto&b:bound)if(n<max)out[n++]=b;return n;}}
 namespace RiderJourneys {std::vector<UInt32> riding;UInt32 Riding(UInt32*out,UInt32 max){UInt32 n=0;for(UInt32 v:riding)if(n<max)out[n++]=v;return n;}}
 //the ride's own pose and every other bound ride's, as the traffic reads them
 namespace RoadTrafficAccess {std::map<uint32_t,Snapshot> snapshots;Snapshot Read(uint32_t vehicle){auto it=snapshots.find(vehicle);return it==snapshots.end()?Snapshot{}:it->second;}}
 namespace LaneSweep {
  bool Cast(TESObjectREFR*ride,uint32_t,const Config&,float halfWidth,const uint32_t*,uint32_t,const Lanes::Point*from,const Lanes::Point&to,bool,Hit&out,bool startContacts){
   ++casts;assert(startContacts);out={};out.complete=true;
   const float ax=from?from->x:ride->position.x,ay=from?from->y:ride->position.y;float best=2;const Wall*struck=nullptr;
   for(const Wall&w:walls){float at=0;if(w.ref!=ride->refID&&Enter(w,halfWidth,ax,ay,to.x,to.y,at)&&at<best){best=at;struck=&w;}}
   out.end={to.x,to.y,to.z};
   if(struck){out.swept=best*std::hypot(to.x-ax,to.y-ay);out.ref=struck->ref;out.point={ax+(to.x-ax)*best,ay+(to.y-ay)*best,to.z};
    const TESForm*form=LookupForm(struck->ref);if(form&&form->actor&&!RideVehicleRidden(struck->ref))out.person=struck->ref;}
   return true;}
  uint32_t Floor(TESObjectREFR*,const Lanes::Point*points,uint32_t count,bool started){bool on=started;
   for(uint32_t i=0;i<count;++i){if(Navmeshed(points[i].x,points[i].y)){on=true;}else if(on){return i;}}
   return count;}}
 //each box of someone on their own legs is a body of half its width
 namespace WanderPeople {unsigned Afoot(Body*out,unsigned capacity,TESObjectREFR*ride,unsigned,float reach){unsigned n=0;
  for(const Wall&w:walls){const TESForm*form=LookupForm(w.ref);if(!form||!form->actor||w.ref==ride->refID||RideVehicleRidden(w.ref))continue;
   const float x=(w.x0+w.x1)/2,y=(w.y0+w.y1)/2;if(n<capacity&&std::hypot(x-ride->position.x,y-ride->position.y)<=reach+400)out[n++]={w.ref,x,y,0,std::max(w.x1-w.x0,w.y1-w.y0)/2};}
  return n;}}
 namespace TrafficDraw {bool Enabled(){return false;}void Begin(unsigned){}void Line(At,At,Tone){}void Mark(At,Tone,const char*){}void Blocker(At,unsigned){}
  void Say(At,const char*,...){}void Centre(const Lanes::Road&,unsigned char,float,float,float){}}
 namespace MineHazards {
  std::vector<MineKeepOut::Mine> active;
  UInt32 Mines(const MineKeepOut::Mine*&out){out=active.data();return UInt32(active.size());}
  UInt32 Space(const TESObjectCELL*){return 1;}
  MineKeepOut::Cut Nearest(TESObjectREFR*,const RoadSectionFollow::Point&from,const RoadSectionFollow::Point&mid,const RoadSectionFollow::Point&target,float halfWidth){
   return active.empty()?MineKeepOut::Cut{}:MineKeepOut::Nearest(from,mid,target,halfWidth,1,active.data(),unsigned(active.size()));}}
}
'''

checks = r'''
int main(){using namespace Drivables;
 //a straight patrol road north along x = 0, 300 either side, 256 of it paved
 std::string text;for(int i=0;i<=100;++i)text+="0 "+std::to_string(i*100)+" 0 300 300 40 10 1 256 256\n";
 Lanes::Road road;assert(Lanes::Parse(text.c_str(),road));assert(!Lanes::Prepare(road));
 PatrolRoads::roads={road};
 RoadBinding on{&PatrolRoads::roads[0],"test road",0,7,PatrolRoads::Serial};
 Config config;Actor horse;horse.refID=1;horse.actor=true;TESObjectREFR barrier;barrier.refID=0x500;Actor other;other.refID=11;other.actor=true;Actor walker;walker.refID=12;walker.actor=true;
 const float lane=Lanes::LaneRight(road,1000,0,40,ArcPilot::kLane);
 struct Frame {float y,x,v;bool ask;float fromY,fromX,gap;UInt32 on;bool clear,arrived,stuck;};
 //rides the horse from a stand at along 200 on its lane up to a canter until it stands or passes the end, each frame as the pilot asks and as a plain model moves it
 auto run=[&](bool mayAsk,float seconds,std::vector<Frame>&frames,float from=200,float until=9000){
  ArcPilot::Reset();logs.clear();casts=0;forms={{1,&horse},{0x500,&barrier},{11,&other}};for(UInt32 id=12;id<32;++id)forms[id]=&walker;
  horse.position={lane,from,0};float heading=0,speed=0;const float dt=1.0f/60;frames.clear();
  for(float t=0;t<seconds;t+=dt){
   RoadTrafficAccess::Snapshot self;self.valid=true;self.vx=speed*std::sin(heading);self.vy=speed*std::cos(heading);self.pose={horse.position.x,horse.position.y,0,heading};
   RoadTrafficAccess::snapshots[1]=self;
   DriveActions out;ArcPilot::Report report;
   assert(ArcPilot::Controls(&horse,config,on,horse.position.y,heading,speed,5.8f,dt,false,mayAsk,out,report));
   frames.push_back({horse.position.y,horse.position.x,speed,report.ask,report.askFrom.y,report.askFrom.x,report.askGap,report.askOn,report.clear,report.arrived,report.stuck});
   speed+=std::clamp(out.pace-speed,-4*dt,2*dt);
   const float units=std::fabs(speed)*70,share=1-.5f*std::clamp(units/800,0.0f,1.0f);
   heading+=out.steer*90*share*.0174532925f*dt*(units>1?1.0f:0.0f);
   horse.position.x+=std::sin(heading)*speed*70*dt;horse.position.y+=std::cos(heading)*speed*70*dt;
   if(horse.position.y>until)break;}
  return casts;};
 std::vector<Frame> frames;
 {
  //an open road: no ask, it keeps its lane, its look ahead adds a few sweeps a second to its paths'
  walls.clear();const unsigned swept=run(true,20,frames);
  float wander=0;for(auto&f:frames){assert(!f.ask);wander=std::max(wander,std::fabs(f.x-lane));}
  std::printf("open road: %zu frames, %.2f sweeps a frame, %.0f off its lane at most, %s\n",frames.size(),float(swept)/frames.size(),wander,frames.back().clear?"lane ahead clear":"lane ahead unsure");
  assert(wander<30&&frames.back().clear);
 }
 {
  //a barrier across the whole road 2200 on and open ground beyond its ends: asked from its lane 275 ahead while it canters, keeping its lane meanwhile
  walls={{-450,2400,450,2440,0x500}};run(true,25,frames);
  const Frame*first=nullptr;for(auto&f:frames)if(f.ask){first=&f;break;}
  assert(first);
  std::printf("barrier ahead: asked at %.0f, %.0f short of it, at %.1f m/s, its way from %.0f/%.0f, %.0f on from there\n",first->y,2400-first->y,first->v,first->fromX,first->fromY,first->gap);
  assert(first->on==0x500&&first->v>5&&std::fabs(first->fromY-first->y-275)<5&&std::fabs(first->fromX-lane)<1&&2400-first->y>900);
  float wander=0,least=1e9f;for(auto&f:frames){wander=std::max(wander,std::fabs(f.x-lane));least=std::min(least,2400-f.y);}
  //no way planned in this model, so it pulls up short of the barrier on its lane, never turned aside and never backed
  std::printf("no way given: stood %.0f short of the barrier, %.0f off its lane at most, %.1f m/s at the last\n",least,wander,frames.back().v);
  assert(wander<30&&least>40&&least<200&&std::fabs(frames.back().v)<.3f&&!Logged("backs"));
  assert(frames.back().ask&&std::fabs(frames.back().fromY-frames.back().y)<30);
 }
 {
  //a way round as a road of its own: off its lane to 600 east, north past a barrier and back onto its lane, in legs of 50, 80 either side as a way is proven
  RoadSectionFollow::Route way;
  const float corners[5][2]={{lane,200},{600,900},{600,2000},{lane,2700},{lane,4200}};
  for(unsigned c=0;c+1<5;++c){const float dx=corners[c+1][0]-corners[c][0],dy=corners[c+1][1]-corners[c][1];const unsigned legs=unsigned(std::ceil(std::hypot(dx,dy)/50));
   for(unsigned k=c?1:0;k<=legs;++k)way.nodes.push_back({{corners[c][0]+dx*k/legs,corners[c][1]+dy*k/legs,0},80,120,3,false});}
  assert(!RoadSectionFollow::Prepare(way));
  auto off=[&](float x,float y){float least=1e9f;for(size_t i=0;i+1<way.nodes.size();++i){const auto&a=way.nodes[i].point,&b=way.nodes[i+1].point;
    const float dx=b.x-a.x,dy=b.y-a.y,s=std::clamp(((x-a.x)*dx+(y-a.y)*dy)/(dx*dx+dy*dy),0.0f,1.0f);least=std::min(least,std::hypot(a.x+dx*s-x,a.y+dy*s-y));}return least;};
  struct Rode {float along,v,off;bool ask;UInt32 on;};
  auto follow=[&](UInt32 laid,float seconds,std::vector<Rode>&rode){
   ArcPilot::Reset();logs.clear();casts=0;forms={{1,&horse},{0x500,&barrier}};
   horse.position={lane,200,0};float heading=std::atan2(corners[1][0]-lane,corners[1][1]-200.0f),speed=0;const float dt=1.0f/60;rode.clear();
   for(float t=0;t<seconds;t+=dt){
    RoadTrafficAccess::Snapshot self;self.valid=true;self.vx=speed*std::sin(heading);self.vy=speed*std::cos(heading);self.pose={horse.position.x,horse.position.y,0,heading};
    RoadTrafficAccess::snapshots[1]=self;
    DriveActions out;ArcPilot::Report report;
    assert(ArcPilot::Way(&horse,config,on,way,laid,heading,speed,5.8f,dt,false,true,out,report));
    rode.push_back({report.along,speed,off(horse.position.x,horse.position.y),report.ask,report.askOn});
    speed+=std::clamp(out.pace-speed,-4*dt,2*dt);
    const float units=std::fabs(speed)*70,share=1-.5f*std::clamp(units/800,0.0f,1.0f);
    heading+=out.steer*90*share*.0174532925f*dt*(units>1?1.0f:0.0f);
    horse.position.x+=std::sin(heading)*speed*70*dt;horse.position.y+=std::cos(heading)*speed*70*dt;
    if(report.along>way.distance.back()-900)break;}
   return casts;};
  std::vector<Rode> rode;
  //the barrier it goes round stands across its road, its way clear of it: from a stand up to the pace the way was planned for and steady at it, kept inside the band the way was proven for
  walls={{-450,1400,450,1440,0x500}};const unsigned swept=follow(1,60,rode);
  float slowest=1e9f,wide=0;bool asked=false,cantered=false;for(auto&r:rode){cantered=cantered||r.v>2.9f;if(cantered)slowest=std::min(slowest,r.v);wide=std::max(wide,r.off);asked=asked||r.ask;}
  std::printf("way round ridden by the pilot: %.0f of %.0f along it in %.1f s, slowest %.1f m/s, %.0f off it at most, %.2f sweeps a frame\n",rode.back().along,way.distance.back(),rode.size()/60.0f,slowest,wide,float(swept)/rode.size());
  std::fflush(stdout);
  assert(rode.back().along>way.distance.back()-900&&slowest>2.8f&&wide<40&&!asked&&Logged("held by its way's pace")>0&&Logged("on its way round way 0")>0&&!Logged("backs"));
  //a second way is taken afresh from its start
  follow(2,1,rode);assert(rode.front().along<50);
  //a crate on the way itself, as wide as the way: it pulls up short and asks about it where it stands, never backing, nothing planned as it rolls on
  walls={{-450,1400,450,1440,0x500},{480,1500,720,1540,0x501}};follow(3,30,rode);
  unsigned asks=0;for(auto&r:rode)asks+=r.ask;
  std::printf("crate on its way round: stood at %.0f along it at %.1f m/s, asked about %08X in %u frames\n",rode.back().along,rode.back().v,rode.back().on,asks);
  assert(std::fabs(rode.back().v)<.3f&&rode.back().ask&&rode.back().on==0x501&&!Logged("backs")&&!Logged("lane ahead planned round"));
 }
 {
  //its spot refused, no way to be planned: the pilot's own paths answer as they did before any look ahead
  walls={{-450,2400,450,2440,0x500}};run(false,25,frames);
  float wander=0;bool asked=false;for(auto&f:frames){wander=std::max(wander,std::fabs(f.x-lane));asked=asked||f.ask;}
  std::printf("spot refused: %.0f off its lane at most, last at %.0f/%.0f\n",wander,frames.back().x,frames.back().y);
  assert(!asked);
 }
 {
  //a crate on its lane only, open road beside it, no way to be planned: its own paths step round it as they did before any look ahead
  walls={{lane-60,1500,lane+60,1540,0x500}};run(false,20,frames);
  float wander=0;for(auto&f:frames)wander=std::max(wander,std::fabs(f.x-lane));
  std::printf("crate on its lane, spot refused: %.0f off its lane at most, last at %.0f/%.0f\n",wander,frames.back().x,frames.back().y);
  assert(wander>40&&frames.back().y>1540);
 }
 {
  //a ride stood on its lane facing it 1300 on: nothing living is planned round, it is passed on the right
  walls={{lane-80,1500,lane+0,1600,11}};ridden={11};
  RoadTrafficAccess::Snapshot snapshot;snapshot.valid=true;snapshot.pose={lane-40,1550,0,3.14159265f};snapshot.halfWidth=40;RoadTrafficAccess::snapshots[11]=snapshot;
  PatrolRoads::bound={{1,7,0,0,200},{11,9,0,1,1550}};
  run(true,12,frames);
  bool asked=false;float right=-1e9f,slowest=1e9f;for(auto&f:frames){asked=asked||f.ask;if(f.y>1400&&f.y<1700){right=std::max(right,f.x);slowest=std::min(slowest,f.v);}}
  std::printf("ride on its lane: passed at %.0f across, %.1f m/s at the slowest beside it\n",right,slowest);
  assert(!asked&&frames.back().y>1700&&right>lane+40);
  ridden.clear();PatrolRoads::bound.clear();RoadTrafficAccess::snapshots.erase(11);
 }
 {
  //a trip's ride stood on its lane facing it is passed on the right as a patrol's is
  walls={{lane-80,1500,lane+0,1600,11}};ridden={11};
  RoadTrafficAccess::Snapshot snapshot;snapshot.valid=true;snapshot.pose={lane-40,1550,0,3.14159265f};snapshot.halfWidth=40;RoadTrafficAccess::snapshots[11]=snapshot;
  RiderJourneys::riding={11};
  run(true,12,frames);
  bool asked=false;float right=-1e9f;for(auto&f:frames){asked=asked||f.ask;if(f.y>1400&&f.y<1700)right=std::max(right,f.x);}
  std::printf("trip ride on its lane: passed at %.0f across\n",right);
  assert(!asked&&frames.back().y>1700&&right>lane+40);
  ridden.clear();RiderJourneys::riding.clear();RoadTrafficAccess::snapshots.erase(11);walls.clear();
 }
 {
  //a road bound with its own pace limits kept: ridden no faster than the share of them it is bound to, a road bound without is ridden at its cruise
  walls.clear();on.limits=.3f;run(true,12,frames);on.limits=0;
  float fastest=0;for(auto&f:frames)fastest=std::max(fastest,f.v);
  std::printf("road's own pace: %.2f m/s at the fastest of a limit of 3, its cruise 5.8\n",fastest);
  assert(fastest>2.8f&&fastest<3.05f&&Logged("held by its road's pace"));
 }
 {
  //a gap in the navmesh across the road, slanting either way: its lane crosses it too, so it is no edge and the ride rides over it at its cruise from wherever on the road it comes
  for(Hole slant:{Hole::SeamRight,Hole::SeamLeft})for(float from:{0.0f,-150.0f,150.0f}){
   walls.clear();hole=slant;ArcPilot::Reset();logs.clear();run(true,14,frames);
   std::vector<Frame> offset;hole=slant;
   //the same again begun off its lane, where its path and its lane meet the gap at different places
   {ArcPilot::Reset();logs.clear();casts=0;forms={{1,&horse}};horse.position={lane+from,1000,0};float heading=0,speed=0;const float dt=1.0f/60;
    for(float t=0;t<9;t+=dt){RoadTrafficAccess::Snapshot self;self.valid=true;self.vx=speed*std::sin(heading);self.vy=speed*std::cos(heading);self.pose={horse.position.x,horse.position.y,0,heading};
     RoadTrafficAccess::snapshots[1]=self;DriveActions out;ArcPilot::Report report;
     assert(ArcPilot::Controls(&horse,config,on,horse.position.y,heading,speed,5.8f,dt,false,true,out,report));
     offset.push_back({horse.position.y,horse.position.x,speed,report.ask,0,0,0,0,report.clear,report.arrived,report.stuck});
     speed+=std::clamp(out.pace-speed,-4*dt,2*dt);const float units=std::fabs(speed)*70,share=1-.5f*std::clamp(units/800,0.0f,1.0f);
     heading+=out.steer*90*share*.0174532925f*dt;horse.position.x+=std::sin(heading)*speed*70*dt;horse.position.y+=std::cos(heading)*speed*70*dt;}}
   hole=Hole::None;
   float slowest=1e9f;bool asked=false;for(auto&f:frames){asked=asked||f.ask;if(f.y>1200&&f.y<2600)slowest=std::min(slowest,f.v);}
   float slowestOff=1e9f;for(auto&f:offset){asked=asked||f.ask;if(f.y>1700&&f.y<2600)slowestOff=std::min(slowestOff,f.v);}
   std::printf("gap across the road slanting %s, begun %.0f off its lane: %.1f m/s at the slowest on its lane, %.1f begun off it, reached %.0f\n",slant==Hole::SeamRight?"right":"left",from,slowest,slowestOff,offset.back().y);
   assert(!asked&&slowest>5.5f&&slowestOff>5.5f&&frames.back().y>2600&&offset.back().y>2600&&!Logged("navmesh edge")&&!Logged("backs"));}
 }
 {
  //people stood on its lane 1300 on and across the road right of it: with navmesh left of them it goes round on the left, with none left of x = -40 that side is an edge beside its road and it stands short of them on the ground it has
  auto crowd=[&](){walls={{lane-25,1500,lane+25,1550,12}};for(int k=0;k<5;++k)walls.push_back({lane+25+k*50.0f,1500,lane+75+k*50.0f,1550,UInt32(13+k)});};
  crowd();run(false,14,frames);
  float left=1e9f;for(auto&f:frames)left=std::min(left,f.x);
  assert(frames.back().y>1700&&left<-45);
  crowd();hole=Hole::EdgeLeft;run(false,14,frames);hole=Hole::None;
  float edge=1e9f;for(auto&f:frames)edge=std::min(edge,f.x);
  std::printf("edge beside the road: round them at %.0f across with ground there, stood at %.0f with none, %.0f across at the furthest\n",left,frames.back().y,edge);
  assert(frames.back().y<1500&&std::fabs(frames.back().v)<.3f&&edge>-45);
 }
 {
  //its stop taken: a wall over the whole road 200 short of its end is gone round by no way of its own, it comes as near as it can and has arrived where it stands, never backing
  walls={{-450,9800,450,9840,0x500}};run(true,30,frames,8600,1e9f);
  bool asked=false;for(auto&f:frames)asked=asked||f.ask;
  std::printf("stop taken: stood at %.0f short of a wall at 9800, arrived %d, asked %d\n",frames.back().y,int(frames.back().arrived),int(asked));
  assert(!asked&&frames.back().arrived&&std::fabs(frames.back().v)<.3f&&frames.back().y>9550&&frames.back().y<9760&&!Logged("backs")&&!frames.back().stuck);
  //the same wall well short of the approach to its end is a thing on its road as any other, asked about as it comes
  walls={{-450,9000,450,9040,0x500}};run(true,20,frames,7600,1e9f);
  asked=false;for(auto&f:frames)asked=asked||f.ask;
  assert(asked&&!frames.back().arrived);
  walls.clear();
 }
 {
  //its road's end: it comes to a stand short of it and says it has arrived, never before
  walls.clear();run(true,30,frames,8600,1e9f);
  bool early=false;for(auto&f:frames)early=early||(f.arrived&&f.y<9800);
  std::printf("road's end: stood at %.0f of 10000 at %.2f m/s, arrived %d\n",frames.back().y,frames.back().v,int(frames.back().arrived));
  assert(!early&&frames.back().arrived&&std::fabs(frames.back().v)<.3f&&frames.back().y>9850&&frames.back().y<=10000&&!frames.back().stuck);
 }
 {
  //someone on foot stood on its lane 1300 on, open road beside them: gone round at half its cruise, never waited on and never planned round, its canter taken up again past them
  walls={{lane-25,1500,lane+25,1550,12}};run(true,12,frames);
  bool asked=false;float wide=0,slowest=1e9f;for(auto&f:frames){asked=asked||f.ask;if(f.y>1300&&f.y<1700){wide=std::max(wide,std::fabs(f.x-lane));slowest=std::min(slowest,f.v);}}
  std::printf("someone on its lane: passed %.0f off its lane, %.1f m/s at the slowest beside them\n",wide,slowest);
  assert(!asked&&frames.back().y>1700&&wide>65&&slowest>1&&slowest<3.1f&&frames.back().v>5);
 }
 {
  //people stood across the whole road: no room to pass, it pulls up short of them and stands, never backing and never asking a way round
  walls.clear();for(int k=0;k<18;++k)walls.push_back({-450.0f+k*50,1500,-400.0f+k*50,1550,UInt32(12+k)});run(true,12,frames);
  bool asked=false;float least=1e9f;for(auto&f:frames){asked=asked||f.ask;least=std::min(least,1500-f.y);}
  std::printf("people across its road: stood %.0f short of them, %.1f m/s at the last\n",least,frames.back().v);
  assert(!asked&&least>40&&std::fabs(frames.back().v)<.3f&&!Logged("backs"));
 }
 {
  //a live mine on its lane: with room on the road and no detour it steps round the keep-out, with a detour allowed it asks ahead and never enters the keep-out
  walls.clear();MineHazards::active={{0x900,1,lane,1600,0,100}};
  run(false,20,frames);
  float nearest=1e9f;for(auto&f:frames)nearest=std::min(nearest,std::hypot(f.x-lane,f.y-1600));
  std::printf("mine no detour: ended at %.0f/%.0f v %.1f, nearest %.0f\n",frames.back().x,frames.back().y,frames.back().v,nearest);
  std::fflush(stdout);
  assert(frames.back().y>1800&&nearest>=100+40-15);
  MineHazards::active={{0x900,1,lane,1600,0,160}};
  run(true,20,frames);
  bool askedMine=false;for(auto&f:frames)askedMine=askedMine||(f.ask&&f.on==0x900);
  nearest=1e9f;for(auto&f:frames)nearest=std::min(nearest,std::hypot(f.x-lane,f.y-1600));
  std::printf("mine detour asked: asked %d ended at %.0f/%.0f v %.1f, nearest %.0f\n",int(askedMine),frames.back().x,frames.back().y,frames.back().v,nearest);
  std::fflush(stdout);
  assert(askedMine&&nearest>=160+40-15);
  MineHazards::active.clear();
  //non-finite inputs stop cleanly
  DriveActions out;ArcPilot::Report report;
  assert(ArcPilot::Controls(&horse,config,on,NAN,0,0,5.0f,1.0f/60,false,false,out,report)&&out.brake==1);
 }
 std::puts("arc pilot: looks along its lane, asks ahead while it rolls, passes the living, avoids mines, stops short with no way");
}
'''

if __name__ == "__main__":
	with TemporaryDirectory() as tmp:
		cpp, exe = Path(tmp) / "pilot.cpp", Path(tmp) / "pilot"
		cpp.write_text(fixture + pilot + checks, encoding="utf-8")
		for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
			subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-multichar", "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-parameter", "-Wno-missing-field-initializers", *flags,
				"-I", str(root), str(cpp), str(root / "src/LaneRoad.cpp"), str(root / "src/LaneDrive.cpp"), "-o", str(exe)], check=True)
			subprocess.run([str(exe)], check=True)

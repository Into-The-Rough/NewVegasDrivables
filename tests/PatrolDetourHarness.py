"""Run the production ride detour service through its patrol consumer against the journey detour harness's doubles of the ground
probe, the ray and the hull sweep, on a lane road: the lanes' ask, the search, the way round ridden and the ride re-seated where it
rejoins its lane, a way refused leaving the spot to the ladder, two rides at one search, a way round asked again where it is held, and
the patrol roads' control step that wires it in."""
from pathlib import Path
from tempfile import TemporaryDirectory
import importlib.util
import re
import subprocess

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("JourneyDetourHarness", root / "tests/JourneyDetourHarness.py")
journey = importlib.util.module_from_spec(spec)
spec.loader.exec_module(journey)


def strip(name):
	return "\n".join(s for s in (root / name).read_text(encoding="utf-8").splitlines() if not s.startswith("#include"))


def block(text, marker):
	start = text.index(marker)
	end = text.index("{", start) + 1
	depth = 1
	while depth:
		depth += (text[end] == "{") - (text[end] == "}")
		end += 1
	return text[start:end]


def squash(text):
	return re.sub(r"\s+", "", text)


#the patrol consumer's world beside the journey harness's: the lane road it rides, its binding, its rider, what it tows and the follower
doubles = r'''
#include "src/LaneRoad.h"
#include "dynamics/DriverModel.h"
#include "drivables/RideContinuation.h"
namespace Drivables {struct DriveActions {float throttle=0,brake=0,reverse=0,steer=0,pace=0;bool analogueSteer=false;};}
#include "drivables/LaneRuntime.h"
#include "drivables/PatrolDetour.h"
#include "drivables/ArcPilot.h"
namespace Drivables {
 //the pilot on the way round: whether it rides, how far each frame carries it on, what it pulled up short of and the way it was last given
 namespace ArcPilot {bool on=false,slot=true,asks=false,lost=false;float advance=0,along=0;UInt32 laid=0,askOn=0;unsigned ways=0,points=0;
  bool Enabled(){return on;}
  bool Way(TESObjectREFR*,const Config&,const RoadBinding&,const RoadSectionFollow::Route&way,UInt32 number,float,float,float,float,bool,bool mayAsk,DriveActions&out,Report&report){
   out={};report={};if(!slot)return false;if(laid!=number){laid=number;along=0;}++ways;points=unsigned(way.nodes.size());along+=advance;
   report.along=along;report.lost=lost;report.ask=asks&&mayAsk;report.askOn=askOn;report.askGap=60;report.askAt={9,8,7};out.throttle=.8f;out.steer=.25f;out.pace=5;out.analogueSteer=true;return true;}}
 TESForm*LookupForm(UInt32 id){auto it=live.find(id);return it==live.end()?nullptr:it->second;}
 namespace RideContinuation {bool continuing=true;Token Capture(Actor*,AnimData*,bool){return {};}bool Current(const Token&){return continuing;}}
 namespace PatrolRoads {std::vector<Lanes::Road> roads;const std::vector<Lanes::Road>&Roads(){return roads;}const char*RoadName(UInt32){return "test road";}
  UInt32 generation=1,serial=7;UInt32 Generation(){return generation;}UInt32 Serial(UInt32){return serial;}}
 namespace Traffic {UInt32 RiderOfRide(UInt32 ride){return ride+2;}}
 namespace Trailer {UInt32 towed=0;UInt32 TrailerOf(UInt32){return towed;}}
 namespace RoadTrafficAccess {float HalfWidth(uint32_t,const Config&c){return Trailer::towed?70.0f:c.livingMount?40.0f:35.0f;}}
 //the follower on the way round: how far each frame carries the ride on, what it says holds it and where it struck
 namespace JourneyNavigation {float advance=0,heldFor=0;bool stands=false;unsigned blocker=0;RoadSectionFollow::Point contact;
  RoadSectionFollow::Phase phase=RoadSectionFollow::Phase::Driving;
  RoadSectionFollow::Command Controls(const RoadSectionFollow::Route&,RoadSectionFollow::State&s,TESObjectREFR*,unsigned,const Config&,float,float,float,bool,Trace*trace,float,unsigned,float){
   s.progress+=advance;s.phase=phase;if(heldFor>0)s.held=heldFor;
   if(trace){*trace={};trace->rejection="";trace->sensed.stands=stands;if(stands)trace->sensed.lanes[1]={true,true,60,1.0e9f};trace->lanes[1].hit=blocker;trace->lanes[1].contact=contact;}
   RoadSectionFollow::Command c;c.throttle=.6f;c.brake=0;return c;}}
}
'''

checks = r'''
int main(){using namespace Drivables;
 TESObjectCELL cell;TESForm bikeBase,riderBase;bikeBase.refID=2;riderBase.refID=4;
 TESObjectREFR bike,rider,other,otherRider;bike.refID=1;bike.baseForm=&bikeBase;bike.parentCell=&cell;rider.refID=3;rider.baseForm=&riderBase;
 other.refID=11;other.baseForm=&bikeBase;other.parentCell=&cell;otherRider.refID=13;otherRider.baseForm=&riderBase;
 //a straight patrol road north along x = 0, 300 either side, 256 of it paved
 std::string text;for(int i=0;i<=100;++i)text+="0 "+std::to_string(i*100)+" 0 300 300 40 10 1 256 256\n";
 Lanes::Road road;assert(Lanes::Parse(text.c_str(),road));road.trafficHalfWidth=87.4f;assert(!Lanes::Prepare(road));
 PatrolRoads::roads={road};
 Config config;
 const RoadBinding lane{&PatrolRoads::roads[0],"test road",0,7,PatrolRoads::Serial};
 const unsigned slot=RideDetour::kTripSlots;
 const float laneAcross=Lanes::KeepRight(road,3200,0,35,Lanes::Kind::Bike);
 auto place=[&](TESObjectREFR&ride,TESObjectREFR&on,float along){const auto p=Lanes::Place(road,along,laneAcross);ride.position={p.x,p.y,3};on.position=ride.position;};
 auto asked=[&](float along,float to){LaneRuntime::Outcome o;o.along=along;o.ask=true;o.askOn=500;o.askGap=60;o.askTo=to;return o;};
 auto start=[&](){PatrolDetour::Reset();JourneyDetour::Reset();logs.clear();walls.clear();JourneyContent::population={};live={{1,&bike},{3,&rider},{11,&other},{13,&otherRider}};
  queries=sweeps=0;Trailer::towed=0;PatrolRoads::serial=7;JourneyNavigation::advance=JourneyNavigation::heldFor=0;JourneyNavigation::stands=false;JourneyNavigation::blocker=0;
  JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;place(bike,rider,3200);place(other,otherRider,1000);
  ArcPilot::on=ArcPilot::asks=ArcPilot::lost=false;ArcPilot::slot=true;ArcPilot::advance=ArcPilot::along=0;ArcPilot::laid=ArcPilot::askOn=0;ArcPilot::ways=0;};
 auto search=[&](UInt32 ride){for(unsigned guard=0;guard<3000&&PatrolDetour::Seeking(ride);++guard)PatrolDetour::Update(1.0f/60);};
 auto wait=[&](float seconds){for(float t=0;t<seconds;t+=1.0f/60)PatrolDetour::Update(1.0f/60);};
 //the barrier across the whole road and its verges, open ground either side beyond it
 const std::vector<Wall> barrier={{-450,3300,450,3340}};
 DriveActions out;RideDetour::Leg leg;float own=0;
 auto ride=[&](float speed,float heading=0){PatrolDetour::Update(.1f);return PatrolDetour::Ride(&bike,config,lane,heading,speed,4,.1f,false,out,leg,own);};
 {
  //asked by the lanes it stands while its way is sought, the way round comes back into its own lane past the barrier, it rides it and is re-seated there
  start();walls=barrier;
  assert(PatrolDetour::MayAsk(1,7,3200));
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);
  assert(Logged("patrol detour: ride 00000001 on test road way 0 stood at 3200 with no line past 000001F4 60 ahead, try 1 of 3 to rejoin at 3700")==1);
  assert(Logged("patrol detour: ride 00000001 asked (held) at ")==1&&PatrolDetour::Seeking(1)&&!PatrolDetour::Away(1));
  //asked again while it searches nothing more is sought
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);assert(Logged("asked (held)")==1);
  search(1);
  RideDetour::Detour*detour=RideDetour::Way(slot,1);
  assert(detour&&Logged("patrol detour: ride 00000001 found")==1&&!PatrolDetour::Seeking(1));
  //it rejoins inside its own half, past the barrier, and the road past the join is its lane line
  unsigned joinNode=0;while(detour->route.distance[joinNode]<detour->joinAt)++joinNode;
  const auto join=detour->route.nodes[joinNode].point;
  assert(join.x>Lanes::kCentreKeep+35&&join.y>=3340+35);
  for(unsigned i=joinNode+1;i<detour->route.nodes.size();++i)assert(std::fabs(detour->route.nodes[i].point.x-laneAcross)<1);
  bool round=false;for(const auto&node:detour->route.nodes)round=round||std::fabs(node.point.x)>450;assert(round);
  //ridden in step its place on its road moves on, it is away from its lanes and moving it stands for nobody
  JourneyNavigation::advance=40;
  assert(ride(3)&&leg==RideDetour::Leg::Riding&&own>=3200&&own<3700+1&&PatrolDetour::Away(1)&&!PatrolDetour::Stood(1)&&out.throttle==.6f);
  unsigned frames=0;while(ride(3)&&leg==RideDetour::Leg::Riding&&frames<2000)++frames;
  assert(leg==RideDetour::Leg::Rejoined&&own>=3700-1&&!RideDetour::Way(slot,1)&&!PatrolDetour::Away(1));
  assert(Logged("patrol detour: ride 00000001 rejoined test road way 0 at")==1&&Logged("patrol detour: ride 00000001 rejoined at")==1);
  //back on its lanes the lanes drive it
  assert(!ride(3));
  std::printf("patrol way round: rejoined at %.0f, %zu points\n",own,detour->route.nodes.size());
 }
 {
  //stood on its way round past the stood time it stands for any other ride's planner, moving or back on its lanes it does not
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);assert(RideDetour::Way(slot,1));
  for(unsigned i=0;i<49;++i){assert(ride(0)&&leg==RideDetour::Leg::Riding);}
  assert(!PatrolDetour::Stood(1));for(unsigned i=0;i<2;++i)ride(0);assert(PatrolDetour::Stood(1)&&!PatrolDetour::Stood(11));
  ride(1);assert(!PatrolDetour::Stood(1));
 }
 {
  //walled in where it stands no way is found: the spot is refused, the lanes' ladder answers there, past it or put back it may ask again
  start();walls={{laneAcross-80,3120,laneAcross+80,3140},{laneAcross-80,3260,laneAcross+80,3280},{laneAcross-80,3120,laneAcross-60,3280},{laneAcross+60,3120,laneAcross+80,3280}};
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
  assert(!RideDetour::Way(slot,1)&&Logged("patrol detour: ride 00000001 none (no way found)")==1);
  assert(!PatrolDetour::MayAsk(1,7,3200)&&Logged("refused short of 3700, no way round, the lanes' ladder answers there")==1);
  assert(PatrolDetour::MayAsk(1,7,3800));
  wait(13);PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);assert(Logged("asked (held)")==1);
  PatrolDetour::Forget(1,"put back");assert(PatrolDetour::MayAsk(1,7,3200));
  //a binding of another serial is a ride afresh
  start();walls={{laneAcross-80,3120,laneAcross+80,3140},{laneAcross-80,3260,laneAcross+80,3280},{laneAcross-80,3120,laneAcross-60,3280},{laneAcross+60,3120,laneAcross+80,3280}};
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);assert(!PatrolDetour::MayAsk(1,7,3200)&&PatrolDetour::MayAsk(1,8,3200));
  //planning switched off nothing is asked
  start();JourneyContent::population.detours=false;assert(!PatrolDetour::MayAsk(1,7,3200));PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);assert(!Logged("asked"));
 }
 {
  //a search that could not be read is no refusal, a spot's third such leaves it to the ladder
  start();walls=barrier;
  for(unsigned k=1;k<=3;++k){
   place(bike,rider,3200);PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);
   char line[96];std::snprintf(line,sizeof line,"try %u of 3 to rejoin at 3700",k);assert(Logged(line)==1);
   bike.position.y-=100;search(1);
   assert(!RideDetour::Way(slot,1)&&Logged("none (the ride moved while its way was sought)")==k);
   assert(PatrolDetour::MayAsk(1,7,3200)==(k<3));wait(13);}
  assert(Logged("refused short of 3700, its tries spent")==1);
 }
 {
  //one search at a time: the second ride's ask waits for the first to end, then is taken
  start();walls=barrier;const RoadBinding second{&PatrolRoads::roads[0],"test road",0,9,PatrolRoads::Serial};PatrolRoads::serial=7;
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);PatrolDetour::Ask(&other,config,second,asked(1000,1500),0,4);
  assert(Logged("asked (held)")==1&&PatrolDetour::Seeking(1)&&!PatrolDetour::Seeking(11));
  search(1);PatrolDetour::Ask(&other,config,second,asked(1000,1500),0,4);
  assert(Logged("patrol detour: ride 0000000B asked (held)")==1&&PatrolDetour::Seeking(11)&&RideDetour::Way(slot,1));
 }
 {
  //held on its way round by a ride stood on it, it asks again from where it stands with what it struck shut, standing while it searches
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
  RideDetour::Detour*detour=RideDetour::Way(slot,1);assert(detour&&detour->route.nodes.size()>5);
  const auto a=detour->route.nodes[1].point,b=detour->route.nodes[4].point;
  bike.position={a.x,a.y,3};
  wait(13);
  JourneyNavigation::heldFor=9;JourneyNavigation::stands=true;JourneyNavigation::blocker=777;JourneyNavigation::contact={a.x+(b.x-a.x)*.75f,a.y+(b.y-a.y)*.75f,0};
  assert(ride(0,std::atan2(b.x-a.x,b.y-a.y))&&leg==RideDetour::Leg::Riding&&Logged("patrol detour: ride 00000001 planning again on its way round, try 1 of 3, 1 shut, its contact 00000309")==1);
  assert(PatrolDetour::Seeking(1)&&out.throttle==0&&out.brake==1&&RideDetour::Way(slot,1)==detour);
  JourneyNavigation::heldFor=0;JourneyNavigation::stands=false;JourneyNavigation::blocker=0;
  search(1);assert(RideDetour::Way(slot,1)==detour&&Logged("found again from its way round")==1);
 }
 {
  //taken off its way a while, by a fight or anything else, it goes back to its lanes from where it stands
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
  assert(ride(3)&&PatrolDetour::Away(1));wait(1);assert(!PatrolDetour::Away(1));
  assert(ride(3)&&leg==RideDetour::Leg::Lost&&!RideDetour::Way(slot,1)&&Logged("dropped (taken off its way round)")==1);
  //one frame however long is no time unridden: ridden the frame before and this one, it keeps its way
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
  assert(ride(3)&&PatrolDetour::Away(1));PatrolDetour::Update(3);assert(PatrolDetour::Away(1));
  assert(PatrolDetour::Ride(&bike,config,lane,0,3,4,3,false,out,leg,own)&&leg==RideDetour::Leg::Riding&&RideDetour::Way(slot,1)&&Logged("taken off its way round")==0);
  //a long frame after frames unridden counts those frames alone
  PatrolDetour::Update(.3f);PatrolDetour::Update(3);assert(PatrolDetour::Away(1));
  PatrolDetour::Update(.3f);PatrolDetour::Update(3);assert(!PatrolDetour::Away(1));
  //blocked on it, the spot is the ladder's
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
  JourneyNavigation::phase=RoadSectionFollow::Phase::Blocked;assert(ride(0)&&leg==RideDetour::Leg::Blocked&&!PatrolDetour::MayAsk(1,7,3200));
  //rebound, turned round, put back or unbound its way round ends
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
  PatrolRoads::serial=8;const RoadBinding rebound{&PatrolRoads::roads[0],"test road",0,8,PatrolRoads::Serial};
  assert(!PatrolDetour::Ride(&bike,config,rebound,0,0,4,.1f,false,out,leg,own)&&!RideDetour::Way(slot,1)&&Logged("dropped (bound afresh)")==1);
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);PatrolDetour::Forget(1,"turned back");
  assert(!RideDetour::Way(slot,1)&&Logged("dropped (turned back)")==1);
  //the ride deleted mid search, the search ends
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);live.erase(1);PatrolDetour::Update(1.0f/60);
  assert(!PatrolDetour::Seeking(1)&&Logged("none (the pair is gone)")==1&&PatrolDetour::MayAsk(1,7,3200));
 }
 {
  //a ride towing a cart is planned at the cart's width and never backs
  start();walls=barrier;JourneyNavigation::turnRadius=160;Trailer::towed=9;
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);
  assert(RideDetour::s_job.running&&RideDetour::s_job.halfWidth>=70&&!RideDetour::s_job.request.params.reverse&&RideDetour::s_job.back==0);
  start();walls=barrier;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);
  assert(RideDetour::s_job.request.params.reverse&&RideDetour::s_job.back>0);
  JourneyNavigation::turnRadius=0;
 }
 {
  //asked by its pilot each leg is tested as the pilot tests its paths, its body's sweep and the navmesh under it, never the hull sweep:
  //a thin post beyond the barrier's right end only that sweep finds, or a navmesh hole there, leave a way round that crosses neither
  for(bool hole:{false,true}){
   start();walls=barrier;if(hole)holes={{460,3000,1000,3700}};else walls.push_back({460,3300,480,3360,false,601});pilotCasts=0;
   PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);
   assert(RideDetour::s_job.piloted);search(1);
   const RideDetour::Detour*detour=RideDetour::Way(slot,1);
   std::printf("piloted way round past a %s: %s, %u pilot casts, %u hull sweeps, %u legs struck\n",hole?"navmesh hole":"thin post",detour?"found":"none",pilotCasts,sweeps,Logged("sweep hit"));
   assert(detour&&pilotCasts>0&&sweeps==0);
   for(size_t i=1;i<detour->route.nodes.size();++i){const auto&a=detour->route.nodes[i-1].point,&b=detour->route.nodes[i].point;float at=0;
    for(const Wall&w:hole?holes:walls)assert(!Enter(w,0,a.x,a.y,b.x,b.y,at));}
   holes.clear();}
  //a hit its sweep could not place shuts the leg where the body meets it, never the cells round the world's origin
  start();walls=barrier;walls.push_back({460,3300,480,3360,false,601});pilotCasts=0;unplaced=true;logs.clear();
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);unplaced=false;
  {const RideDetour::Detour*detour=RideDetour::Way(slot,1);
   for(auto&l:logs)assert(l.find("sweep hit")==std::string::npos||l.find(" at 0/0/0 ")==std::string::npos);
   std::printf("piloted way round past an unplaced hit: %s, %u legs struck\n",detour?"found":"none",Logged("sweep hit"));
   assert(detour&&Logged("sweep hit")>0);
   for(size_t i=1;i<detour->route.nodes.size();++i){const auto&a=detour->route.nodes[i-1].point,&b=detour->route.nodes[i].point;float at=0;
    for(const Wall&w:walls)assert(!Enter(w,0,a.x,a.y,b.x,b.y,at));}}
  //asked by the lanes the hull sweep tests the legs as before
  start();walls=barrier;pilotCasts=0;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);assert(!RideDetour::s_job.piloted);search(1);
  assert(RideDetour::Way(slot,1)&&pilotCasts==0&&sweeps>0);
  //a gap in the barrier its bare body fits and the band its pilot's way is proven for does not: asked by its pilot its way goes round the barrier's end, asked by the lanes through the gap as before
  {const std::vector<Wall> gapped={{-450,3300,laneAcross-60,3340},{laneAcross+60,3300,450,3340}};
   auto through=[&](const RideDetour::Detour*d){for(size_t i=1;d&&i<d->route.nodes.size();++i){const auto&a=d->route.nodes[i-1].point,&b=d->route.nodes[i].point;
     if((a.y<3320)!=(b.y<3320)&&std::fabs(a.x+(b.x-a.x)*(3320-a.y)/(b.y-a.y)-laneAcross)<60)return true;}return false;};
   start();walls=gapped;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);
   const bool round=RideDetour::Way(slot,1)!=nullptr,roundThrough=through(RideDetour::Way(slot,1));
   float strip=0;if(round)for(const auto&n:RideDetour::Way(slot,1)->route.nodes)strip=std::max(strip,n.halfWidth<200?n.halfWidth:0.0f);
   start();walls=gapped;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);
   const bool straight=RideDetour::Way(slot,1)!=nullptr,straightThrough=through(RideDetour::Way(slot,1));
   std::printf("gap 120 wide in the barrier: asked by its pilot %s%s, its way's strip %.0f, asked by the lanes %s%s\n",round?"found":"none",roundThrough?" through it":" round the end",strip,straight?"found":"none",straightThrough?" through it":" round the end");std::fflush(stdout);
   assert(round&&!roundThrough&&straight&&straightThrough);}
 }
 {
  //asked by its pilot, its pilot rides its way round as a road of its own: the way's own points and number, its place on its road in step, rejoined where the way joins
  start();walls=barrier;ArcPilot::on=true;ArcPilot::advance=40;
  PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);
  RideDetour::Detour*detour=RideDetour::Way(slot,1);assert(detour&&detour->laid);
  assert(ride(3)&&leg==RideDetour::Leg::Riding&&out.throttle==.8f&&out.steer==.25f&&out.pace==5&&out.analogueSteer&&own>=3200&&PatrolDetour::Away(1));
  assert(ArcPilot::laid==detour->laid&&ArcPilot::points==detour->route.nodes.size()&&detour->state.progress==40);
  unsigned frames=0;while(ride(3)&&leg==RideDetour::Leg::Riding&&frames<2000)++frames;
  assert(leg==RideDetour::Leg::Rejoined&&own>=3700-1&&!RideDetour::Way(slot,1)&&ArcPilot::ways==frames+2);
  std::printf("piloted way round ridden by its pilot: rejoined at %.0f after %u frames\n",own,frames+2);
  //asked by the lanes, or with no slot for it, the follower rides it
  start();walls=barrier;ArcPilot::on=true;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4);search(1);assert(ride(3)&&out.throttle==.6f&&ArcPilot::ways==0);
  start();walls=barrier;ArcPilot::on=true;ArcPilot::slot=false;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);assert(ride(3)&&out.throttle==.6f);
  //pulled up short of a thing on its way its pilot asks and the way is sought again from where it stands, what it met shut. a second way is another number
  start();walls=barrier;ArcPilot::on=true;ArcPilot::advance=40;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);
  detour=RideDetour::Way(slot,1);assert(detour);const unsigned first=detour->laid;wait(13);
  ArcPilot::advance=0;ArcPilot::asks=true;ArcPilot::askOn=777;
  assert(ride(0)&&leg==RideDetour::Leg::Riding&&Logged("patrol detour: ride 00000001 planning again on its way round, try 1 of 3, 1 shut, its contact 00000309 at 9/8/7")==1);
  assert(PatrolDetour::Seeking(1)&&out.throttle==0&&out.brake==1);
  ArcPilot::asks=false;search(1);assert(RideDetour::Way(slot,1)==detour&&detour->laid!=first&&detour->laid);
  //off the navmesh with nothing named the ground ahead is shut
  start();walls=barrier;ArcPilot::on=true;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);wait(13);
  ArcPilot::asks=true;assert(ride(0)&&Logged("asked (stalled)")==1);
  //no frame on its way a while, it is lost from it
  start();walls=barrier;ArcPilot::on=true;ArcPilot::lost=true;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);
  frames=0;while(ride(3)&&leg==RideDetour::Leg::Riding&&frames<200)++frames;assert(leg==RideDetour::Leg::Lost&&frames>10&&Logged("dropped (no frame on the way round)")==1);
  //asking with no search that could begin, its tries on its way spent, it is blocked there and the spot is the ladder's
  start();walls=barrier;ArcPilot::on=true;PatrolDetour::Ask(&bike,config,lane,asked(3200,3700),0,4,85,true);search(1);assert(ride(3));
  ArcPilot::asks=true;ArcPilot::askOn=777;
  frames=0;while(ride(0)&&leg==RideDetour::Leg::Riding&&frames<4000)++frames;
  std::printf("piloted way round asked about again and again: %s after %.0f s, %u searches\n",leg==RideDetour::Leg::Blocked?"blocked":"other",frames*.1f,Logged("planning again on its way round"));
  assert(leg==RideDetour::Leg::Blocked&&!RideDetour::Way(slot,1)&&!PatrolDetour::MayAsk(1,7,3200)&&Logged("planning again on its way round")==3&&Logged("taken off its way round")==0);
 }
 {
  //asked by its pilot as it rolls on, a barrier 800 on: sought from its lane 275 ahead while the ride rides on toward there, never backing, and taken up there without a stand
  const std::vector<Wall> later={{-450,4000,450,4040}};
  const Lanes::Point anchor=Lanes::Place(road,3475,laneAcross);const Lanes::Point ahead{anchor.x,anchor.y,3};
  LaneRuntime::Outcome o=asked(3200,4500);o.askGap=425;
  auto roll=[&](float step){unsigned frames=0;for(;frames<3000&&PatrolDetour::Seeking(1);++frames){bike.position.y+=step;rider.position=bike.position;PatrolDetour::Update(1.0f/60);}return frames;};
  start();walls=later;JourneyNavigation::turnRadius=160;
  PatrolDetour::Ask(&bike,config,lane,o,0,4,85,true,&ahead);
  assert(Logged("way 0 rolling at 3200, its way from 275 on, no line past 000001F4 425 on from there, try 1 of 3 to rejoin at 4500")==1&&Logged(" stood at ")==0);
  assert(RideDetour::s_job.rolling&&RideDetour::s_job.piloted&&!RideDetour::s_job.request.params.reverse&&RideDetour::s_job.back==0&&std::fabs(RideDetour::s_job.origin.y-3475)<1);
  const unsigned frames=roll(3);
  RideDetour::Detour*detour=RideDetour::Way(slot,1);
  std::printf("rolling ask: found after %u frames with the ride 275 short of where its way starts, now %.0f short, %zu points\n",frames,3475-bike.position.y,detour?detour->route.nodes.size():0);
  assert(detour&&!detour->backing&&std::fabs(detour->route.nodes[0].point.y-bike.position.y)<1);
  //its lane on to where its way starts at its road's pace, the way round from there at the way's
  unsigned taken=0;while(taken<detour->route.nodes.size()&&std::hypot(detour->route.nodes[taken].point.x-anchor.x,detour->route.nodes[taken].point.y-anchor.y)>1)++taken;
  assert(taken>0&&taken<detour->route.nodes.size());
  for(unsigned i=0;i<=taken;++i)assert(std::fabs(detour->route.nodes[i].point.x-laneAcross)<1&&detour->route.nodes[i].speedLimit==4);
  assert(detour->route.nodes[taken+1].speedLimit<4);
  for(size_t i=1;i<detour->route.nodes.size();++i){const auto&a=detour->route.nodes[i-1].point,&b=detour->route.nodes[i].point;float cut=0;assert(!Enter(later[0],0,a.x,a.y,b.x,b.y,cut));}
  JourneyNavigation::advance=40;assert(ride(4)&&leg==RideDetour::Leg::Riding&&out.throttle==.6f&&out.brake==0&&PatrolDetour::Away(1));
  JourneyNavigation::advance=0;JourneyNavigation::turnRadius=0;
  //a mount asked for as it rolls on is planned with the circle it turns under way: its way's first move lies near its heading and no corner of it is sharper than an eighth,
  //as a wheeled ride's. asked for where it stands it turns on the spot as before
  {Config mount;mount.livingMount=true;
   auto sharpest=[&](const RideDetour::Detour*d){float worst=0;for(size_t i=2;d&&i<d->route.nodes.size();++i){const auto&a=d->route.nodes[i-2].point,&b=d->route.nodes[i-1].point,&c=d->route.nodes[i].point;
     worst=std::max(worst,std::fabs(std::remainder(std::atan2(c.x-b.x,c.y-b.y)-std::atan2(b.x-a.x,b.y-a.y),6.2831853f)));}return worst;};
   start();walls=later;JourneyNavigation::mountCircle=170;
   PatrolDetour::Ask(&bike,mount,lane,o,0,4,85,true,&ahead);
   assert(RideDetour::s_job.rolling&&RideDetour::s_job.request.params.wheeled&&RideDetour::s_job.request.params.turnRadius>170&&!RideDetour::s_job.request.params.reverse);
   roll(3);const float rolled=sharpest(RideDetour::Way(slot,1));const bool found=RideDetour::Way(slot,1)!=nullptr;
   start();walls=later;PatrolDetour::Ask(&bike,mount,lane,asked(3200,4500),0,4,85,true);
   assert(!RideDetour::s_job.rolling&&!RideDetour::s_job.request.params.wheeled&&RideDetour::s_job.request.params.turnRadius==0);
   std::printf("mount asked as it rolls on: %s, its sharpest corner %.2f radians\n",found?"found":"none",rolled);std::fflush(stdout);
   assert(found&&rolled<=.79f);JourneyNavigation::mountCircle=0;}
  //a way found once the ride has passed where it starts is dropped, and asked afresh at once from further on
  start();walls=later;PatrolDetour::Ask(&bike,config,lane,o,0,4,85,true,&ahead);bike.position.y=3475+40;search(1);
  assert(!RideDetour::Way(slot,1)&&Logged("none (the ride passed where its way starts)")==1&&!RideDetour::Busy(slot,1)&&PatrolDetour::MayAsk(1,7,3515));
  {const Lanes::Point on=Lanes::Place(road,3600,laneAcross);const Lanes::Point next{on.x,on.y,3};LaneRuntime::Outcome again=asked(3515,4500);
   PatrolDetour::Ask(&bike,config,lane,again,0,4,85,true,&next);assert(Logged("asked (held)")==2&&Logged("try 2 of 3 to rejoin at 4500")==1);}
  //one that has left the line it rode in on is dropped
  start();walls=later;PatrolDetour::Ask(&bike,config,lane,o,0,4,85,true,&ahead);bike.position.x+=60;bike.position.y+=100;search(1);
  assert(!RideDetour::Way(slot,1)&&Logged("none (the ride left its lane while its way was sought)")==1);
  //its lane ahead runs clear while it is sought, the search ends and the spot is not refused
  start();walls=later;PatrolDetour::Ask(&bike,config,lane,o,0,4,85,true,&ahead);assert(PatrolDetour::Seeking(1));
  PatrolDetour::Drop(1,"its lane ahead runs clear");assert(!PatrolDetour::Seeking(1)&&Logged("none (its lane ahead runs clear)")==1&&PatrolDetour::MayAsk(1,7,3200));
  //a search asked where it stands is no rolling search to drop
  start();walls=later;PatrolDetour::Ask(&bike,config,lane,asked(3200,4500),0,4);PatrolDetour::Drop(1,"its lane ahead runs clear");assert(PatrolDetour::Seeking(1));
  //no way past a wall right across the ground: refused, no more asks at the spot, the pilot is left to pull up short
  start();walls={{-6000,4000,6000,4040}};PatrolDetour::Ask(&bike,config,lane,o,0,4,85,true,&ahead);roll(3);
  assert(!RideDetour::Way(slot,1)&&Logged("none (no way found)")==1&&!PatrolDetour::MayAsk(1,7,3300)&&Logged("refused short of 4500, no way round")==1);
  //asked by the lanes where it stands, the way starts where it stands and a ride moved off it loses it, as before
  start();walls=later;PatrolDetour::Ask(&bike,config,lane,asked(3200,4500),0,4);
  assert(!RideDetour::s_job.rolling&&RideDetour::s_job.request.params.reverse&&std::fabs(RideDetour::s_job.origin.y-bike.position.y)<1&&Logged("stood at 3200")==1);
  bike.position.y+=30;search(1);assert(!RideDetour::Way(slot,1)&&Logged("none (the ride moved while its way was sought)")==1);
  //asked by its pilot where it stands, no further on than the start drift, it is sought as a stand
  start();walls=later;{const Lanes::Point close=Lanes::Place(road,3215,laneAcross);const Lanes::Point here{close.x,close.y,3};PatrolDetour::Ask(&bike,config,lane,o,0,4,85,true,&here);}
  assert(!RideDetour::s_job.rolling&&Logged("stood at 3200")==1);
 }
 std::puts("patrol detour glue contracts passed");
}
'''

#the patrol roads' control step: a way round drives the ride off its lanes, an ask from its lanes is passed on and stood for
patrol = (root / "drivables/PatrolRoads.cpp").read_text(encoding="utf-8")
step = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;
#include <algorithm>
#include "src/LaneTraffic.h"
#include "drivables/RoadBinding.h"
struct TESForm {UInt32 refID=0;};
struct NiVector3 {float x=0,y=0,z=0;};
struct TESObjectREFR:TESForm {NiVector3 position;};
std::vector<std::string> logs;
TESForm*liveRide=nullptr;TESForm*LookupForm(UInt32){return liveRide;}
void Log(const char*format,...){logs.push_back(format);}
namespace Drivables {
 struct Config {};
 struct DriveActions {float throttle=0,brake=0,reverse=0,steer=0,pace=0;bool analogueSteer=false;};
 struct RoadControlFilter {};
 namespace RouteAccess {struct Policy {};}
 namespace AiUnstick {const char*GiveUpAnswer(TESObjectREFR*,const Config&,bool){return "";}}
 namespace RideDetour {enum class Leg : unsigned char {Riding,Rejoined,Blocked,Lost};}
 namespace LaneRuntime {struct Lane {uint32_t road=0,serial=0;uint8_t direction=0;};
  struct Outcome {Lanes::Wait wait=Lanes::Wait::None;Lanes::Recovery recovery=Lanes::Recovery::None;uint32_t blocker=0,person=0;bool waiting=false;uint32_t givingWay=0;
   bool located=false,queueFront=false,blocked=false,turned=false;float along=0;bool ask=false;uint32_t askOn=0;float askGap=0,askTo=0;};
  unsigned controls=0,forgets=0;Outcome next;
  void Controls(TESObjectREFR*,const Config&,const Lane&,float,float,float,bool,DriveActions&out,RoadControlFilter,Outcome&outcome){++controls;outcome=next;out={};out.throttle=.5f;}
  void Forget(uint32_t){++forgets;}}
 //the consumer: whether it drives the ride this frame and what that came to, the asks passed on, whether a search runs, what it was told to forget
 namespace PatrolDetour {bool riding=false,seeking=false;RideDetour::Leg leg=RideDetour::Leg::Riding;float own=-1;unsigned asks=0;std::string forgot;
  bool Ride(TESObjectREFR*,const Config&,const RoadBinding&,float,float,float,float,bool,DriveActions&out,RideDetour::Leg&l,float&o){if(!riding)return false;out={};out.throttle=.6f;l=leg;o=own;return true;}
  float askedLane=0;bool may=true;
  bool MayAsk(UInt32,UInt32,float){return may;}
  bool askedPiloted=false,askedAhead=false;Lanes::Point askedFrom;float askedHeading=0;std::string dropped;
  void Ask(TESObjectREFR*,const Config&,const RoadBinding&,const LaneRuntime::Outcome&asked,float heading,float,float lane=0,bool piloted=false,const Lanes::Point*from=nullptr){
   asks+=asked.ask;askedLane=lane;askedPiloted=piloted;askedAhead=from!=nullptr;askedFrom=from?*from:Lanes::Point{};askedHeading=heading;}
  bool Seeking(UInt32){return seeking;}
  void Drop(UInt32,const char*why){dropped=why;}
  bool Away(UInt32){return riding;}
  void Forget(UInt32,const char*why){forgot=why;}}
 namespace TrafficLeftovers {std::vector<UInt32> noted;void NoteBlocking(UInt32 id){noted.push_back(id);}}
 //the trial pilot: off unless a case turns it on, then it drives the ride and reports where it stands
 namespace ArcPilot {struct Report {float along=0;UInt32 blocker=0;bool stuck=false,ask=false;UInt32 askOn=0;float askGap=0,askTo=0;Lanes::Point askFrom;float askHeading=0;bool clear=false;};
  constexpr float kLane=85;bool on=false,asks=false,clear=false,stuck=false;UInt32 askOn=0,blocker=0;unsigned drives=0,forgets=0;
  bool Enabled(){return on;}
  const Lanes::Road*drove=nullptr;UInt32 droveSerial=0;
  bool Controls(TESObjectREFR*,const Config&,const RoadBinding&bound,float along,float,float,float,float,bool,bool mayAsk,DriveActions&out,Report&report){++drives;drove=bound.road;droveSerial=bound.serial;out={};out.throttle=.7f;report.along=along+50;
   report.ask=asks&&mayAsk;report.askOn=askOn;report.askTo=along+600;report.askFrom={1,2,3};report.askHeading=.5f;report.clear=clear;report.stuck=stuck;report.blocker=blocker;return true;}
  void Forget(UInt32){++forgets;}}
 namespace PatrolRoads {
  struct Bound {UInt32 vehID=0,serial=0,road=0;UInt8 direction=0;float along=0,cruise=-1;bool held=false,turnRound=false,away=false;};
''' + block(patrol, "\tstruct Road {") + ";\n" + block(patrol, "\tstruct Binding {") + r''';
  constexpr UInt32 kMaxBound=16;
  static std::vector<Road> s_roads;static std::vector<Lanes::Road> s_lanes;static UInt32 s_generation=1;static Binding s_bound[kMaxBound];
''' + block(patrol, "\tstatic Binding* Find(UInt32 vehID)") + "\n" + block(patrol, "\tUInt32 Serial(UInt32 vehicle)") + "\n" + block(patrol, "\tbool Controls(TESObjectREFR* veh,") + "\n" + block(patrol, "\tUInt32 Bindings(Bound* out, UInt32 max)") + r'''
 }
}
int main(){using namespace Drivables;using namespace Drivables::PatrolRoads;
 std::string text;for(int i=0;i<=100;++i)text+="0 "+std::to_string(i*100)+" 0 300 300 40 10 1 256 256\n";
 Lanes::Road road;assert(Lanes::Parse(text.c_str(),road));assert(!Lanes::Prepare(road));
 s_lanes={road};s_roads.resize(1);s_roads[0].name="test road";
 s_bound[0].vehID=1;s_bound[0].serial=7;s_bound[0].along=3200;
 TESObjectREFR veh;veh.refID=1;Config config;DriveActions out;Bound bound[kMaxBound];
 auto step=[&](){return Controls(&veh,config,0,0,4,.1f,false,out,0,false,{});};
 //an ask for a ride whose form is gone is not passed on
 LaneRuntime::next.ask=true;assert(step()&&PatrolDetour::asks==0);LaneRuntime::next={};LaneRuntime::controls=0;liveRide=&veh;
 //on its lanes an ask is passed on, and while its way is sought it stands, waiting, so the unstick leaves it be
 LaneRuntime::next.ask=true;PatrolDetour::seeking=true;
 assert(step()&&LaneRuntime::controls==1&&PatrolDetour::asks==1&&!PatrolDetour::askedPiloted&&!PatrolDetour::askedAhead&&out.throttle==0&&out.brake==1&&s_bound[0].waiting);
 LaneRuntime::next={};PatrolDetour::seeking=false;assert(step()&&out.throttle==.5f&&PatrolDetour::asks==1);
 //on its way round the lanes drive it no more, their state for it dropped as it leaves and its place moving on in step
 PatrolDetour::riding=true;PatrolDetour::own=3500;const unsigned forgets=LaneRuntime::forgets;
 assert(step()&&LaneRuntime::controls==2&&LaneRuntime::forgets==forgets+1&&s_bound[0].away&&std::fabs(s_bound[0].along-3500)<1&&out.throttle==.6f&&s_bound[0].waiting);
 assert(Bindings(bound,kMaxBound)==1&&bound[0].away);
 PatrolDetour::own=3600;assert(step()&&LaneRuntime::forgets==forgets+1&&std::fabs(s_bound[0].along-3600)<1);
 //rejoined it is re-seated where it came back, its lane state afresh, and the lanes drive it from the next frame
 PatrolDetour::leg=RideDetour::Leg::Rejoined;PatrolDetour::own=3800;
 assert(step()&&LaneRuntime::forgets==forgets+2&&!s_bound[0].away&&std::fabs(s_bound[0].along-3800)<1&&LaneRuntime::controls==2);
 PatrolDetour::riding=false;PatrolDetour::leg=RideDetour::Leg::Riding;assert(step()&&LaneRuntime::controls==3);
 //a way round that ended while the lanes did not see it hands the ride back to them
 s_bound[0].away=true;assert(step()&&!s_bound[0].away&&LaneRuntime::forgets==forgets+3);
 //turned round its way round and its refusals end
 LaneRuntime::next.turned=true;assert(step()&&PatrolDetour::forgot=="turned back"&&s_bound[0].direction==1);
 //switched to the trial pilot the lanes and the planner drive it no more and see it as any other ride, switched back they take it up afresh
 s_bound[0].direction=0;LaneRuntime::next={};ArcPilot::on=true;const unsigned lanesBefore=LaneRuntime::controls;const float alongBefore=s_bound[0].along;
 assert(step()&&ArcPilot::drives==1&&LaneRuntime::controls==lanesBefore&&out.throttle==.7f&&s_bound[0].piloted&&std::fabs(s_bound[0].along-alongBefore-50)<1);
 //its pilot is given the road it is bound to and the serial its binding carries
 assert(ArcPilot::drove==&s_lanes[0]&&ArcPilot::droveSerial==7);
 assert(Bindings(bound,kMaxBound)==1&&bound[0].away);
 //a static its pilot meets is asked a way round with its own lane, from where its pilot says the way starts and the way it faces there, a way round once found drives it before the pilot does
 const unsigned asksBefore=PatrolDetour::asks;ArcPilot::asks=true;ArcPilot::askOn=0x55;TrafficLeftovers::noted.clear();
 assert(step()&&PatrolDetour::asks==asksBefore+1&&PatrolDetour::askedLane==ArcPilot::kLane&&PatrolDetour::askedPiloted&&PatrolDetour::askedAhead&&PatrolDetour::askedFrom.y==2&&PatrolDetour::askedHeading==.5f&&out.throttle==.7f);
 assert(TrafficLeftovers::noted==std::vector<UInt32>({0x55}));
 //while its way is sought its pilot keeps it rolling, waiting so the unstick leaves it be
 PatrolDetour::seeking=true;assert(step()&&out.throttle==.7f&&out.brake==0&&s_bound[0].waiting);PatrolDetour::seeking=false;
 PatrolDetour::may=false;assert(step()&&PatrolDetour::asks==asksBefore+2);PatrolDetour::may=true;ArcPilot::asks=false;ArcPilot::askOn=0;
 //stuck behind a static without an ask, the blocker is noted once not held
 TrafficLeftovers::noted.clear();ArcPilot::stuck=true;ArcPilot::blocker=0x66;
 assert(step()&&TrafficLeftovers::noted==std::vector<UInt32>({0x66}));
 TrafficLeftovers::noted.clear();ArcPilot::blocker=1;assert(step()&&TrafficLeftovers::noted.empty());
 ArcPilot::stuck=false;ArcPilot::blocker=0;
 //its lane ahead swept clear, a search it asked as it rolled on is dropped
 assert(step()&&PatrolDetour::dropped.empty());ArcPilot::clear=true;assert(step()&&PatrolDetour::dropped=="its lane ahead runs clear");ArcPilot::clear=false;
 const unsigned drivesBefore=ArcPilot::drives;PatrolDetour::riding=true;PatrolDetour::own=4000;assert(step()&&ArcPilot::drives==drivesBefore&&s_bound[0].away&&out.throttle==.6f);
 PatrolDetour::leg=RideDetour::Leg::Rejoined;assert(step()&&!s_bound[0].away);PatrolDetour::riding=false;PatrolDetour::leg=RideDetour::Leg::Riding;
 assert(step()&&ArcPilot::drives==drivesBefore+1&&s_bound[0].piloted);
 ArcPilot::on=false;const unsigned forgetsBefore=ArcPilot::forgets;assert(step()&&!s_bound[0].piloted&&ArcPilot::forgets==forgetsBefore+1&&LaneRuntime::controls==lanesBefore+1);
 std::puts("patrol roads control step: asks passed on, stood while sought, off its lanes on its way round, re-seated where it rejoins");
}
'''

#the lanes read whether a way may be asked, leave a ride on its way round to be seen as any other, and pass the plan's ask on
runtime = squash((root / "drivables/LaneRuntime.cpp").read_text(encoding="utf-8"))
assert "PatrolDetour::Update(dt);" in runtime, "the service ticks once a frame before any ride drives"
assert "if(b.road>=roads.size()||!roads[b.road].ready||b.away)continue;" in runtime, "a ride on its way round is no bound ride of the lanes"
assert "ride.mayAsk=PatrolDetour::MayAsk(b.vehID,b.serial,Lanes::Own(road,b.direction,ride.along));" in runtime
assert "outcome.ask=plan.ask;" in runtime and "outcome.askTo=plan.askTo;" in runtime
navigation = squash((root / "drivables/JourneyNavigation.cpp").read_text(encoding="utf-8"))
assert "if(LaneRuntime::Standing(ref)||RiderJourneys::Stood(ref)||PatrolDetour::Stood(ref))returntrue;" in navigation, "a patrol ride stood on its way round stands for every planner"
roads = squash(patrol)
for forget in ('"bound afresh"', '"unbound"', '"put back"', '"turned back"'):
	assert "PatrolDetour::Forget(vehID," + squash(forget) + ")" in roads or "PatrolDetour::Forget(vehicleID," + squash(forget) + ")" in roads, forget

if __name__ == "__main__":
	with TemporaryDirectory() as tmp:
		for name, code, extra in (("detour", journey.fixture + doubles + strip("drivables/RideDetour.cpp") + "\n" + strip("drivables/JourneyDetour.cpp") + "\n"
				+ strip("drivables/PatrolDetour.cpp") + checks, ["src/LaneRoad.cpp", "src/LaneDrive.cpp"]), ("step", step, ["src/LaneRoad.cpp"])):
			cpp, exe = Path(tmp) / f"{name}.cpp", Path(tmp) / name
			cpp.write_text(code, encoding="utf-8")
			for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
				subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-multichar", "-Wno-unused-function", "-Wno-unused-variable", *flags, "-I", str(root),
					str(cpp), *[str(root / e) for e in extra], "-o", str(exe)], check=True)
				subprocess.run([str(exe)], check=True)

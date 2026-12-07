"""Run the production trip pilot against doubles of the arc pilot, the way-round consumer and the ground probe, on a trip road that climbs:
the road laid as lanes once and measured as its follower measures it, the binding the pilot is given, arrival, a blocked road, a way round
asked and ridden, the end of loaded ground, and what ends its state."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]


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


pilot = (root / "drivables/ArcPilot.cpp").read_text(encoding="utf-8")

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
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm {UInt32 refID=0;};
class TESObjectREFR:public TESForm {public:NiVector3 position;};
namespace Drivables {struct Config {};struct DriveActions {float throttle=0,brake=0,reverse=0,steer=0,pace=0;bool analogueSteer=false;};}
#include "src/LaneRoad.h"
#include "dynamics/RoadCorridor.h"
#include "drivables/ArcPilot.h"
#include "drivables/PatrolDetour.h"
#include "drivables/JourneyContent.h"
#include "drivables/JourneyPilot.h"
std::vector<std::string> logs;
void Log(const char*format,...){char text[512];va_list args;va_start(args,format);vsnprintf(text,sizeof text,format,args);va_end(args);logs.push_back(text);}
unsigned Logged(const char*part){unsigned n=0;for(auto&l:logs)n+=l.find(part)!=std::string::npos;return n;}
std::map<UInt32,TESForm*> live;
namespace Drivables {
 TESForm*LookupForm(UInt32 id){auto it=live.find(id);return it==live.end()?nullptr:it->second;}
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8){return 0;}
 struct GroundProbePolicy {float above=120,below=350;bool ignoreWater=false;};
 //the ground: it lies under every point short of groundEnd, each read counted and its point kept
 namespace SceneQueries {struct Context {};
  struct GroundRequest {NiVector3 position;UInt32 filterInfo;TESObjectREFR*ignoreA=nullptr;TESObjectREFR*ignoreB=nullptr;const GroundProbePolicy*policy=nullptr;};
  struct GroundOutputs {float*height;int*material=nullptr;TESForm**baseForm=nullptr;UInt32*ownerRefID=nullptr;UInt8**body=nullptr;NiVector3*normal=nullptr;};
  float groundEnd=1e9f;unsigned probes=0;NiVector3 probed;
  bool ProbeGroundSelected(const Context&,const GroundRequest&r,const GroundOutputs&o){++probes;probed=r.position;if(r.position.y>=groundEnd)return false;*o.height=r.position.z;return true;}}
 namespace RideNavigationAccess {SceneQueries::Context GroundContext(){return {};}}
 namespace RideContinuation {struct Token {};bool continuing=true;Token Capture(){return {};}bool Current(const Token&){return continuing;}}
 namespace RoadTrafficAccess {float HalfWidth(uint32_t,const Config&){return 40;}}
 //the arc pilot: whether it is on and has a slot, what its next frame reports, how far a frame carries the ride on, and what it was last given
 namespace ArcPilot {bool on=true,slot=true;Report next;unsigned drives=0,forgets=0;float advance=0,droveAlong=0,droveCruise=0;bool droveHeld=false,droveMayAsk=false;RoadBinding drove;
  bool Enabled(){return on;}
''' + block(pilot, "\tconst char* Lay(const RoadSectionFollow::Route& from, Lanes::Road& road)") + r'''
  bool Controls(TESObjectREFR*,const Config&,const RoadBinding&bound,float along,float,float,float cruise,float,bool held,bool mayAsk,DriveActions&out,Report&report){
   if(!slot){return false;}
   ++drives;drove=bound;droveAlong=along;droveCruise=cruise;droveHeld=held;droveMayAsk=mayAsk;report=next;report.along=along+advance;
   out={};out.analogueSteer=true;out.throttle=held?0:.7f;out.brake=held?1:0;return true;}
  void Forget(UInt32){++forgets;}}
 //the way-round consumer: whether the ride is on a way round and what a frame there came to, whether one may be asked and is sought, what was asked and forgotten
 namespace PatrolDetour {bool riding=false,seeking=false,may=true;RideDetour::Leg leg=RideDetour::Leg::Riding;float own=-1,askedLane=0;unsigned asks=0,forgets=0;
  std::string dropped,forgot;LaneRuntime::Outcome asked;bool askedPiloted=false;const Lanes::Road*askedRoad=nullptr;
  bool Ride(TESObjectREFR*,const Config&,const RoadBinding&,float,float,float,float,bool,DriveActions&out,RideDetour::Leg&l,float&o){
   if(!riding){return false;}
   out={};out.analogueSteer=true;out.throttle=.6f;l=leg;o=own;return true;}
  bool MayAsk(UInt32,UInt32,float){return may;}
  void Ask(TESObjectREFR*,const Config&,const RoadBinding&bound,const LaneRuntime::Outcome&a,float,float,float lane,bool piloted,const Lanes::Point*){++asks;asked=a;askedLane=lane;askedPiloted=piloted;askedRoad=bound.road;}
  bool Seeking(UInt32){return seeking;}
  void Drop(UInt32,const char*why){dropped=why;}
  void Forget(UInt32,const char*why){++forgets;forgot=why;}}
}
'''

checks = r'''
int main(){using namespace Drivables;using Phase=RoadSectionFollow::Phase;
 //a trip whose roads run north along x = 0 and climb 75 for each 100 on: its follower and its lanes both measure it over the ground, 100 a leg
 JourneyContent::Trip trip;trip.index=3;trip.name="Test Trip";trip.cruise=4;
 for(int d=0;d<2;++d){
  for(int i=0;i<=60;++i){trip.roads[d].nodes.push_back({{0,i*100.0f,i*75.0f},150,100,5,true});}
  assert(!RoadSectionFollow::Prepare(trip.roads[d]));}
 assert(std::fabs(trip.roads[0].distance.back()-6000)<1);
 Config config;TESObjectREFR bike;bike.refID=1;live={{1,&bike}};DriveActions out;JourneyPilot::Frame frame;
 auto fresh=[&](){JourneyPilot::Reset();logs.clear();ArcPilot::on=ArcPilot::slot=true;ArcPilot::next={};ArcPilot::advance=0;ArcPilot::drives=ArcPilot::forgets=0;
  PatrolDetour::riding=PatrolDetour::seeking=false;PatrolDetour::may=true;PatrolDetour::leg=RideDetour::Leg::Riding;PatrolDetour::own=-1;PatrolDetour::asks=PatrolDetour::forgets=0;
  PatrolDetour::dropped.clear();PatrolDetour::forgot.clear();SceneQueries::groundEnd=1e9f;SceneQueries::probes=0;RideContinuation::continuing=true;};
 auto step=[&](float progress,float speed=3,bool held=false,UInt8 direction=0,float dt=.1f){return JourneyPilot::Controls(&bike,config,trip,direction,progress,0,speed,6,dt,held,out,frame);};
 //its pilot off, its follower rides it and no lanes are laid
 fresh();ArcPilot::on=false;assert(!step(1250)&&!trip.lanes[0].tried&&ArcPilot::drives==0&&frame.progress==1250);
 //its pilot on: the trip's road laid once as lanes point for point, the pilot given that road one way, the share of the road's pace its cruise is of the trip's, and its place on it
 fresh();ArcPilot::advance=100;assert(step(1250)&&trip.lanes[0].tried&&trip.lanes[0].road.ready&&trip.lanes[0].road.nodes.size()==61);
 assert(ArcPilot::drove.road==&trip.lanes[0].road&&ArcPilot::drove.direction==0&&std::string(ArcPilot::drove.name)=="Test Trip"&&std::fabs(ArcPilot::drove.limits-1.5f)<1e-4f);
 assert(ArcPilot::droveAlong==1250&&trip.lanes[0].road.length==trip.roads[0].distance.back()&&ArcPilot::droveCruise==6&&!ArcPilot::droveHeld&&ArcPilot::droveMayAsk&&out.throttle==.7f&&out.analogueSteer);
 assert(std::fabs(trip.lanes[0].road.nodes[7].left-150)<1e-3f&&std::fabs(trip.lanes[0].road.nodes[7].right-150)<1e-3f&&trip.lanes[0].road.nodes[7].speedLimit==5);
 //where its pilot's frame leaves it is its place on the trip's road
 assert(frame.progress==1350&&frame.phase==Phase::Driving&&!frame.searching&&!frame.edge&&!frame.blocker);
 //its binding holds while the trip keeps it, and its serial is its own through every frame on the one road
 const UInt32 serial=ArcPilot::drove.serial;const RoadBinding first=ArcPilot::drove;assert(serial&&first.Current(1)&&!first.Current(2));
 assert(step(1350)&&ArcPilot::drove.serial==serial&&ArcPilot::forgets==0&&PatrolDetour::forgets==0);
 //its trip's other road is a road afresh: what was known of the first is forgotten and a frame begun on it is current no more
 assert(step(1250,3,false,1)&&ArcPilot::drove.road==&trip.lanes[1].road&&ArcPilot::drove.serial!=serial&&ArcPilot::forgets==1&&PatrolDetour::forgot=="its road changed"&&!first.Current(1));
 //forgotten by its trip its binding is current no more, its way round and its pilot's state end with the reason given
 {const RoadBinding second=ArcPilot::drove;JourneyPilot::Forget(1,"trip stage changed");assert(!second.Current(1)&&PatrolDetour::forgot=="trip stage changed"&&ArcPilot::forgets==2);
  JourneyPilot::Forget(1,"again");assert(PatrolDetour::forgot=="trip stage changed");}
 //at its road's end it has arrived once it stands
 fresh();ArcPilot::next.arrived=true;assert(step(5900,2)&&frame.phase==Phase::Driving);assert(step(5900,.1f)&&frame.phase==Phase::Arrived);
 //what it stands behind is told
 fresh();ArcPilot::next.blocker=77;assert(step(1250,0)&&frame.blocker==77&&frame.phase==Phase::Driving);
 //stuck with no way round asked for its road is blocked, with one to ask for it asks as a patrol ride does and is not, nor while a way is sought
 fresh();ArcPilot::next.stuck=true;assert(step(1250,0)&&frame.phase==Phase::Blocked&&PatrolDetour::asks==0);
 fresh();ArcPilot::next.stuck=ArcPilot::next.ask=true;ArcPilot::next.askOn=0x500;ArcPilot::next.askGap=60;ArcPilot::next.askTo=1700;
 assert(step(1250,0)&&frame.phase==Phase::Driving&&frame.askOn==0x500&&PatrolDetour::asks==1&&PatrolDetour::askedLane==ArcPilot::kLane&&PatrolDetour::askedPiloted&&PatrolDetour::askedRoad==&trip.lanes[0].road);
 assert(PatrolDetour::asked.ask&&PatrolDetour::asked.askOn==0x500&&PatrolDetour::asked.askGap==60&&PatrolDetour::asked.askTo==1700&&PatrolDetour::asked.along==1250);
 PatrolDetour::may=false;assert(step(1250,0)&&frame.phase==Phase::Blocked&&!ArcPilot::droveMayAsk);
 PatrolDetour::may=true;ArcPilot::next.ask=false;PatrolDetour::seeking=true;assert(step(1250,0)&&frame.phase==Phase::Driving&&frame.searching);
 //its lane ahead clear again, a way sought as it rolled is dropped
 fresh();assert(step(1250)&&PatrolDetour::dropped.empty());ArcPilot::next.clear=true;assert(step(1250)&&PatrolDetour::dropped=="its lane ahead runs clear");
 //on its way round the consumer drives it and its pilot is left be, its place on its road told from the way. blocked there its road is blocked
 fresh();assert(step(1250));PatrolDetour::riding=true;PatrolDetour::own=2000;const unsigned drove=ArcPilot::drives;
 assert(step(1250)&&ArcPilot::drives==drove&&out.throttle==.6f&&frame.progress==2000&&frame.phase==Phase::Driving);
 PatrolDetour::leg=RideDetour::Leg::Blocked;assert(step(2000)&&frame.phase==Phase::Blocked);
 //ground under its lane a stop's length on lets it ride, read on its lane's line and no more often than it need be
 fresh();SceneQueries::groundEnd=3000;assert(step(2300,0)&&!frame.edge&&!ArcPilot::droveHeld&&SceneQueries::probes==1);
 assert(std::fabs(SceneQueries::probed.y-2900)<1&&std::fabs(SceneQueries::probed.x-Lanes::LaneRight(trip.lanes[0].road,2900,0,40,ArcPilot::kLane))<.5f&&std::fabs(SceneQueries::probed.z-2175)<1);
 assert(step(2300,0)&&SceneQueries::probes==1);
 //the faster it rides the further on its ground is read
 fresh();SceneQueries::groundEnd=3000;assert(step(1250,6)&&std::fabs(SceneQueries::probed.y-(1250+600+36*70/6.0f))<1);
 //none there is the end of what is loaded: it is held short of it, and held there long its road is blocked
 fresh();SceneQueries::groundEnd=3000;assert(step(2500,0)&&frame.edge&&ArcPilot::droveHeld&&out.brake==1&&out.throttle==0&&frame.phase==Phase::Driving);
 for(int i=0;i<198;++i)assert(step(2500,0)&&frame.edge&&frame.phase==Phase::Driving);
 for(int i=0;i<3;++i){assert(step(2500,0));}
 assert(frame.phase==Phase::Blocked);
 //ground there again, it rides on
 SceneQueries::groundEnd=1e9f;
 for(int i=0;i<4;++i){assert(step(2500,0));}
 assert(!frame.edge&&!ArcPilot::droveHeld&&frame.phase==Phase::Driving);
 //its pilot with no slot for it, its follower rides it and its way round ends
 fresh();assert(step(1250));ArcPilot::slot=false;assert(!step(1250)&&PatrolDetour::forgot=="its follower rides it");
 //the ride changed under a query, it is braked and nothing more is done with it
 fresh();assert(step(1250));RideContinuation::continuing=false;ArcPilot::next.ask=true;assert(step(1250)&&out.brake==1&&out.throttle==0&&PatrolDetour::asks==0);
 //journeys reset, every ride is forgotten
 fresh();assert(step(1250));{const RoadBinding held=ArcPilot::drove;JourneyPilot::Reset();assert(!held.Current(1)&&PatrolDetour::forgot=="journeys reset");}
 //a road no lanes can be made of, here one with no points, is tried once and left to its follower
 JourneyContent::Trip bare;bare.index=4;bare.name="Bare Trip";
 fresh();assert(!JourneyPilot::Controls(&bike,config,bare,0,100,0,3,6,.1f,false,out,frame)&&!JourneyPilot::Controls(&bike,config,bare,0,100,0,3,6,.1f,false,out,frame));
 assert(Logged("Bare Trip way 0 is no road for the pilot (point count)")==1&&ArcPilot::drives==0&&bare.lanes[0].tried&&!bare.lanes[0].road.ready);
 std::puts("journey pilot: road laid as lanes, its place on it, arrival, blocked road, way round, end of loaded ground, state ended");
}
'''

if __name__ == "__main__":
	with TemporaryDirectory() as tmp:
		cpp, exe = Path(tmp) / "trip.cpp", Path(tmp) / "trip"
		cpp.write_text(fixture + strip("drivables/JourneyPilot.cpp") + checks, encoding="utf-8")
		for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
			subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-multichar", "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-parameter",
				"-Wno-missing-field-initializers", *flags, "-I", str(root), str(cpp), str(root / "src/LaneRoad.cpp"), "-o", str(exe)], check=True)
			subprocess.run([str(exe)], check=True)

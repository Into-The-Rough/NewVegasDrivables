"""Replay actual navigation continuation checks and action publication boundaries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
core = (root / "Drivables.cpp").read_text()
navigation = (root / "drivables/RideNavigation.cpp").read_text()


def block(source, signature):
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


capture = block(core, "RideContinuation::Token RideContinuation::Capture(")
current = block(core, "bool RideContinuation::Current(const Token& token)")
drive = block(core, "static DriveActions AiDriveActions(TESObjectREFR* veh, float dt)")
mount = block(core, "static void UpdateAiLivingMount(")
start = mount.index("auto navigationRide = RideContinuation::Capture(mount);")
mount = mount[start:mount.index("s_actions = actions;", start) + len("s_actions = actions;")]
prepare = block(core, "static bool ProduceDrivingControls(")
prepare_prefix = prepare[prepare.index("{") + 1:prepare.index("if (!s_aiDriving)")]
start = prepare.index("const auto navigationRide = RideContinuation::Capture(")
prepare = prepare[start:prepare.index("s_actions = actions;", start) + len("s_actions = actions;")]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <map>
#include "dynamics/FormationPeople.h"
#include "src/RoadControlFilter.h"
using UInt32=uint32_t;
struct AnimData {};
class BaseProcess { public: AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;} };
class TESObjectREFR { public: unsigned refID=0;TESObjectREFR* baseForm=this;bool GetIsReference(){return true;}virtual ~TESObjectREFR()=default; };
using TESForm=TESObjectREFR;
class Actor:public TESObjectREFR {
 public: AnimData animation;BaseProcess process{&animation};BaseProcess* baseProcess=&process;
};
class PlayerCharacter:public Actor {
 public: AnimData* animData1stPerson=nullptr;static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
#include "drivables/RideContinuation.h"

namespace Drivables {
constexpr unsigned kMaxAiSessions=2,kRide_Traffic=2,kRide_Journey=6,kNav_Hold=3,kCarDismountAudioPhase=9;
namespace AiSteering {constexpr unsigned kDriving=1;struct PursuitState{unsigned phase=0;};}
namespace WanderSteer {struct State{unsigned rng=0;};float StoppableSpeed(float gap,float decel){return ::WanderSteer::StoppableSpeed(gap,decel);}}
namespace HuntRouting {struct Haul{};struct Sight{};}
struct Config {bool havokDrive=true,livingMount=false,rotorcraft=false,groundHunter=false;float topSpeed=700;};
struct HornState{};
struct Navigation {
 HornState horn;bool trafficWaiting=false,following=false;unsigned mode=0,destinationID=0,peopleVehicle=0;
 float groupBack=0,peopleTimer=0;FormationFollow::State formation;FormationPeople::Clearance people;
 unsigned chaseTargetID=0;float leashOverride=0;HuntRouting::Haul haul;HuntRouting::Sight sight;
 AiSteering::PursuitState pursuit;WanderSteer::State wander;
};
struct DriveActions {float throttle=0,brake=0,reverse=0,pace=0,steer=0;bool analogueSteer=false;};
struct VehicleSessionState {
 unsigned vehRefID=20,rideSource=kRide_Traffic,aiDismountStage=0;
 bool driving=true,driveActive=true;const char* aiEndReason=nullptr;
 Config cfg;Navigation navigation;DriveActions actions{.2f,.3f,0,4};
 struct {float fvWX=0,fvWY=0,speed=0;}planarMotion;
};
VehicleSessionState s_aiSessions[kMaxAiSessions],s_playerSession;
VehicleSessionState* s_cur=&s_aiSessions[0];
unsigned s_cycleAPGeneration=1,s_mountPhase=0;
float s_trueHorizMS=0,s_heading=0;
struct {float aiAirSpeedScale=1,aiCruise=10,aiAirLeash=1000,chaseLeash=1000;bool horseGaitLadder=true;}s_cfgGlobal;
#define s_cfg (s_cur->cfg)
#define s_vehRefID (s_cur->vehRefID)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_aiEndReason (s_cur->aiEndReason)
#define s_actions (s_cur->actions)
#define s_aiDriving (s_cur != &s_playerSession)
std::map<unsigned,TESObjectREFR*> forms;
Actor* liveVehicle=nullptr;
Actor* liveRider=nullptr;
TESObjectREFR* LookupForm(unsigned id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
TESObjectREFR* ResolveVehicleRef(unsigned id){return LookupForm(id);}
bool IsAiBank(VehicleSessionState* p){return p==&s_aiSessions[0]||p==&s_aiSessions[1];}
bool IsVtolAircraft(const Config& c){return c.rotorcraft;}
unsigned controls=0,air=0,hunt=0,reads=0,unstick=0,brains=0,samples=0,mountPublished=0,carPublished=0;
void(*duringNavigation)()=nullptr;
void(*duringBrain)()=nullptr;
void(*duringSample)()=nullptr;
void(*duringUnstick)()=nullptr;
const char* navigationReason="navigation end";
void CheckLive(TESObjectREFR* vehicle){assert(vehicle&&LookupForm(vehicle->refID)==vehicle);}
namespace RideNavigation {
 struct Ride {unsigned source,dismountStage,index;};
 struct Kinematics {float heading,speed,measuredSpeed;};
 struct Tuning {float cruise,leash;bool gaitLadder;};
 DriveActions Controls(Navigation&,TESObjectREFR* vehicle,const Config&,Ride,Kinematics,Tuning,const char*& end,float){
  CheckLive(vehicle);++controls;end=navigationReason;if(duringNavigation)duringNavigation();return {1,0,0,9};
 }
}
namespace AirChase {bool HaulBack(TESObjectREFR* v,Navigation&,float,const char*&){CheckLive(v);++air;return false;}}
namespace RideNavigationAccess {
 struct Drive {bool grounded[4]={true,true,true,true};};
 Drive ReadDrive(){++reads;return {};}
}
namespace HuntRouting {
 bool GroundHunter(const Config& c){return c.groundHunter;}
 bool HaulBack(Haul&,TESObjectREFR* v,unsigned,float,const bool*,float){CheckLive(v);++hunt;return false;}
}
namespace AiUnstick {
 void Frame(TESObjectREFR* v,const Config&,unsigned,Navigation&,const DriveActions&,float,const char*&,bool){CheckLive(v);++unstick;if(duringUnstick)duringUnstick();}
}
void AiBrainFrame(Actor* mount,float){CheckLive(mount);++brains;if(duringBrain)duringBrain();}
DriveActions SampleDriveActions(){++samples;if(duringSample)duringSample();return {.7f,0,0,6};}
'''
fixture += capture + "\n" + current + "\n" + drive
fixture += "\nvoid MountBoundary(Actor* mount, Actor* npc, float dt){\n" + mount + "\n++mountPublished;\n}\n"
fixture += "\n" + block(core, "struct DrivingFrame {") + ";\n"
fixture += "\nbool DrivingBoundary(TESObjectREFR* vehicle, Actor* vehicleActor, float elapsed){\n"
fixture += "DrivingFrame frame{elapsed,nullptr,vehicle,vehicleActor};\n" + prepare_prefix
fixture += "(void)pc;\n" + prepare + "\n++carPublished;return true;\n}\n"
fixture += r'''
static void DeleteVehicle(){forms.erase(20);delete liveVehicle;liveVehicle=nullptr;}
static void ReplaceVehicle(){auto old=liveVehicle;liveVehicle=new Actor;liveVehicle->refID=20;forms[20]=liveVehicle;delete old;}
static void Rebind(){++s_cycleAPGeneration;s_cur->actions={.6f,.8f,0,2};s_cur->aiEndReason="replacement ride";}
static void Takeover(){s_cur=&s_playerSession;s_cur->actions={.6f,.8f,0,2};s_cur->aiEndReason="player ride";}
static void Dismount(){s_cur->driving=false;}
static void StopActive(){s_cur->driveActive=false;}
static void DeleteRider(){forms.erase(30);delete liveRider;liveRider=nullptr;}
static bool Unpublished(const DriveActions& actions){return actions.throttle!=1&&actions.throttle!=.7f;}
struct Fixture {
 Fixture(){
  assert(forms.empty());
  liveVehicle=new Actor;liveVehicle->refID=20;forms[20]=liveVehicle;
  liveRider=new Actor;liveRider->refID=30;forms[30]=liveRider;
  for(auto& bank:s_aiSessions)bank={};
  s_playerSession={};s_cur=&s_aiSessions[0];
  ++s_cycleAPGeneration;s_mountPhase=0;
  controls=air=hunt=reads=unstick=brains=samples=mountPublished=carPublished=0;
  duringNavigation=duringBrain=duringSample=duringUnstick=nullptr;navigationReason="navigation end";
 }
 ~Fixture(){duringNavigation=duringBrain=duringSample=duringUnstick=nullptr;for(auto& item:forms)delete item.second;forms.clear();liveVehicle=liveRider=nullptr;}
};
static void NoAfterNavigation(){assert(!air&&!hunt&&!reads&&!unstick);}
static void CallerGuards(){
 for(auto invalidate:{DeleteVehicle,ReplaceVehicle,Rebind,Takeover,Dismount,StopActive}){
  for(unsigned mode:{0u,1u,2u}){
   Fixture f;s_cfg.rotorcraft=mode==1;s_cfg.groundHunter=mode==2;s_cur->navigation.chaseTargetID=mode==2?90:0;
   duringNavigation=invalidate;auto result=AiDriveActions(liveVehicle,.1f);
   assert(controls==1&&result.brake==1&&result.throttle==0&&result.reverse==0&&result.pace==0);
   NoAfterNavigation();assert(s_aiEndReason!=navigationReason);
  }
 }
 //the unstick repair can move a mount pair through package events, a ride lost inside it publishes nothing
 for(auto invalidate:{DeleteVehicle,ReplaceVehicle,Rebind,Takeover,Dismount,StopActive}){
  Fixture f;duringUnstick=invalidate;auto result=AiDriveActions(liveVehicle,.1f);
  assert(unstick==1&&result.brake==1&&result.throttle==0&&result.reverse==0&&result.pace==0);
  assert(s_aiEndReason!=navigationReason);
 }
 for(unsigned mode:{0u,1u,2u}){
  Fixture f;s_cfg.rotorcraft=mode==1;s_cfg.groundHunter=mode==2;s_cur->navigation.chaseTargetID=mode==2?90:0;
  auto result=AiDriveActions(liveVehicle,.1f);
  assert(result.throttle==1&&controls==1&&unstick==1&&s_aiEndReason==navigationReason);
  assert(air==(mode==1)&&hunt==(mode==2));
 }
}
static void MountPublication(){
 for(auto invalidate:{DeleteVehicle,ReplaceVehicle,Rebind,Takeover,Dismount,StopActive}){
  Fixture f;duringNavigation=invalidate;MountBoundary(liveVehicle,liveRider,.1f);
  assert(brains==1&&controls==1&&!mountPublished);NoAfterNavigation();assert(Unpublished(s_actions));
 }
 for(auto invalidate:{DeleteVehicle,ReplaceVehicle,Rebind,Takeover,Dismount,StopActive,DeleteRider}){
  Fixture f;duringBrain=invalidate;MountBoundary(liveVehicle,liveRider,.1f);
  assert(brains==1&&!controls&&!mountPublished);NoAfterNavigation();assert(Unpublished(s_actions));
 }
 {Fixture f;duringNavigation=DeleteRider;MountBoundary(liveVehicle,liveRider,.1f);assert(!mountPublished&&Unpublished(s_actions));}
 {Fixture f;MountBoundary(liveVehicle,liveRider,.1f);assert(mountPublished==1&&controls==1&&s_actions.throttle==1);}
}
static void DrivingPublication(){
 for(auto invalidate:{DeleteVehicle,ReplaceVehicle,Rebind,Takeover,Dismount,StopActive}){
  Fixture f;duringNavigation=invalidate;assert(!DrivingBoundary(liveVehicle,liveVehicle,.1f));
  assert(controls==1&&!carPublished);NoAfterNavigation();assert(Unpublished(s_actions));
 }
 for(auto invalidate:{DeleteVehicle,ReplaceVehicle,Rebind,Dismount,StopActive}){
  Fixture f;s_cur=&s_playerSession;duringSample=invalidate;assert(!DrivingBoundary(liveVehicle,liveVehicle,.1f));
  assert(samples==1&&!controls&&!carPublished&&Unpublished(s_actions));
 }
 {Fixture f;assert(DrivingBoundary(liveVehicle,liveVehicle,.1f));assert(carPublished==1&&s_actions.throttle==1);}
 {Fixture f;s_cur=&s_playerSession;assert(DrivingBoundary(liveVehicle,liveVehicle,.1f));assert(carPublished==1&&s_actions.throttle==.7f);}
 {Fixture f;s_mountPhase=1;assert(DrivingBoundary(liveVehicle,liveVehicle,.1f));assert(!controls&&!samples&&s_actions.throttle==0);}
}
}
int main(){Drivables::CallerGuards();Drivables::MountPublication();Drivables::DrivingPublication();
 puts("AI navigation lifetime: actual continuation, caller and publication guards reject deletion, replacement, rebinding and takeover");}
'''

road_controls = block(navigation, "DriveActions Controls(")
road_controls = road_controls[:road_controls.index("\n\t\tAiSteering::Command cmd;")] + "\nreturn a;\n}"
road_controls = road_controls.replace("DriveActions Controls(", "DriveActions RoadControls(", 1)
road = r'''
namespace Drivables {
unsigned roadSerial=1,sensorCalls=0,roadCalls=0,yieldCalls=0;
void(*duringSensor)()=nullptr;
void(*duringRoad)()=nullptr;
void(*duringYield)()=nullptr;
float PlanningBraking(const Config&){return 2.2f;}
float EffectiveDynamicsRearDistance(const Config&){return 100;}
float EffectiveDynamicsFrontDistance(const Config&){return 100;}
float EffectiveDynamicsHalfTrack(const Config&,float){return 60;}
Config* ProfileForForm(unsigned){return nullptr;}
namespace HorseMount {
 bool AiMountClipActive(unsigned){return false;}bool AiDismountClipActive(unsigned){return false;}
 bool AiActionActive(unsigned){return false;}bool AiActionCoasts(unsigned){return false;}
}
namespace Racing {bool Controls(unsigned,DriveActions&,float,bool){return false;}}
namespace TrafficHorn {void Observe(HornState&,TESObjectREFR*,const Config&,float,float,bool,float){}}
namespace Traffic {bool HeldAtEdge(unsigned){return false;}}
namespace RiderJourneys {DriveActions Controls(TESObjectREFR*,const Config&,float,float,float,bool,float){assert(false);return {};}}
namespace RideNavigationAccess {
 struct Vehicle{bool found=false;float velocityX=0,velocityY=0;};Vehicle ReadVehicle(unsigned){return {};}
}
namespace LaneRuntime {
 struct Outcome{unsigned person=99;bool waiting=false,queueFront=true,blocked=true;};
 const Outcome* Last(unsigned){static Outcome outcome;return &outcome;}
}
namespace WanderPeople {
 void Following(FormationPeople::Clearance& out,TESObjectREFR* vehicle,float,float,float,float){
  CheckLive(vehicle);++sensorCalls;out={};out.ahead=0;out.aheadID=99;out.pivotClear=true;
  if(duringSensor)duringSensor();
 }
}
namespace PatrolRoads {
 unsigned Serial(unsigned){return roadSerial;}bool Gap(unsigned,unsigned,float*){return false;}bool Column(unsigned,unsigned){return false;}
 bool Controls(TESObjectREFR* vehicle,const Config&,float,float,float,float,bool,DriveActions& out,
  unsigned,bool,RoadControlFilter filter){
  CheckLive(vehicle);++roadCalls;out={1,0,0,4};filter.Apply(out);if(duringRoad)duringRoad();return true;
 }
 bool Waiting(unsigned){return true;}bool Piloted(unsigned){return false;}bool Blocked(unsigned){return false;}
}
namespace TrafficYield {
 struct Decision{bool reassess=false;};
 Decision Update(unsigned,unsigned,bool front,bool blocked,float,const Config&,float,unsigned binding){
  assert(front&&blocked&&binding==roadSerial);++yieldCalls;if(duringYield)duringYield();return {true};
 }
}
namespace RideNavigation {
using State=Navigation;
float CruiseMS(const State&,const Config&,Tuning){return 8;}
float JourneyCruiseMS(const Config&,Tuning){return 8;}
void ForwardFeelers(TESObjectREFR*,const Config&,Kinematics,float&,float&,float&){}
'''
road += "\n".join(line for line in navigation.splitlines() if "constexpr float k" in line) + "\n"
road += block(navigation, "struct RoadGate {") + ";\n" + road_controls + "\n}\n"
road += r'''
static void RebindRoad(){++roadSerial;}
static void RoadPublication(){
 for(unsigned phase:{0u,1u,2u}){
  for(auto invalidate:{RebindRoad,DeleteVehicle,ReplaceVehicle,Takeover}){
   Fixture f;s_cfg.livingMount=true;roadSerial=10;
   sensorCalls=roadCalls=yieldCalls=0;
   duringSensor=phase==0?invalidate:nullptr;duringRoad=phase==1?invalidate:nullptr;duringYield=phase==2?invalidate:nullptr;
   auto& state=s_aiSessions[0].navigation;state.trafficWaiting=true;state.formation.personWait=.25f;
   const char* reason=nullptr;
   auto result=RideNavigation::RoadControls(state,liveVehicle,s_cfg,{kRide_Traffic,0,0},{0,0,0},{8,1000,true},reason,.1f);
   assert(result.brake==1&&result.throttle==0&&result.pace==0&&result.reverse==0);
   assert(!state.trafficWaiting&&state.formation.personWait==.25f&&!reason);
   assert(sensorCalls==1&&roadCalls==(phase>0)&&yieldCalls==(phase>1));
   duringSensor=duringRoad=duringYield=nullptr;
  }
 }
 {
  Fixture f;s_cfg.livingMount=true;roadSerial=20;sensorCalls=roadCalls=yieldCalls=0;
  const char* reason=nullptr;
  auto result=RideNavigation::RoadControls(s_cur->navigation,liveVehicle,s_cfg,{kRide_Traffic,0,0},{0,0,0},{8,1000,true},reason,.1f);
  assert(result.brake==1&&s_cur->navigation.trafficWaiting&&yieldCalls==1);
  assert(s_cur->navigation.formation.personWait==FormationPeople::kPatience);
 }
}
}
'''
fixture = fixture.replace("\nint main(){", "\n" + road + "\nint main(){Drivables::RoadPublication();", 1)

with TemporaryDirectory() as temp:
    cpp, binary = Path(temp) / "lifetime.cpp", Path(temp) / "lifetime"
    cpp.write_text(fixture)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", *flags,
                        "-I", str(root), str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=30)

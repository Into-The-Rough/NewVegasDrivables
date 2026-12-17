"""Run stopped queues through extracted production race controls and bicycle input wiring."""
from pathlib import Path
import subprocess
import os

root=Path(__file__).resolve().parents[1]
race=(root/'drivables/Racing.cpp').read_text()
core=(root/'Drivables.cpp').read_text()
state=(root/'drivables/DriveActions.h').read_text()
onebody=(root/'drivables/OneBody.cpp').read_text()
braking=(root/'drivables/RideBraking.h').read_text()
kickstart=(root/'drivables/Kickstart.cpp').read_text()
gait_source=(root/'drivables/HorseGaitPolicy.h').read_text()

def extract(source,signature):
    start=source.index(signature);brace=source.index('{',start);depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise AssertionError(signature)

def between(source,start,end):
    a=source.index(start);return source[a:source.index(end,a)]

if 'RideNavigation::Controls(' in core:
    navigation=(root/'drivables/RideNavigation.cpp').read_text()
    race_first=between(navigation,'DriveActions Controls(', '\n\t\tAiSteering::Command cmd;')
    race_first='static DriveActions AiDriveActions(TESObjectREFR* veh,float dt,Ride ride={},const Config& config=Config(),Kinematics motion={},NavState state={},int globalTuning=0)\n'+race_first[race_first.index('{'):]
else:
    race_first=between(core,'static DriveActions AiDriveActions(', '\n\t\tAiSteering::Command cmd;')
unpack_end='\n\t\tEngineDemand::UpdateIgnition(' if 'EngineDemand::UpdateIgnition(' in core else '\n\t\tbool ignKey'
unpack=between(core,'float throttle = s_actions.throttle - s_actions.reverse;', unpack_end)

gait=between(gait_source,'constexpr unsigned kRungs','\n\t//the run clip').replace('Drivables::Config','Config')

fixture=r'''
#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "dynamics/RaceCycle.h"
#include "dynamics/CarRaceNavigation.h"
#include "dynamics/RaceFinish.h"
#include "dynamics/RaceStrike.h"
#include "dynamics/RaceDynamite.h"
#include "dynamics/RaceMount.h"
#include "dynamics/RaceFence.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/RoadWetness.h"
#include "dynamics/MotorcyclePitch.h"
#include "dynamics/FlightShellTypes.h"
#include "tests/CycleTrafficAssertions.h"
#include "dynamics/FormationFollow.h"
#include "dynamics/FormationPeople.h"
#include <cassert>
#include <map>
using UInt32=unsigned;
namespace RoadWetness=Drivables::RoadWetness;
using namespace RaceCore;
using RaceCore::Clamp;
using RaceCore::kPi;
namespace Dynamite {
bool enabled=false;
RaceDynamite::Pickup pickups[RaceDynamite::kPickups];unsigned pickupCount=0;
RaceDynamite::Threat threats[RaceDynamite::kFlights];unsigned threatCount=0;
RaceDynamite::Hand hands[8];RaceDynamite::Rider riders[8];
bool Lane(unsigned id,const Track& track,const Car* traffic,unsigned count,float now,float& target){
 return enabled && id && id<=8 && RaceDynamite::Lane(track,riders[id-1],hands[id-1],pickups,pickupCount,threats,threatCount,traffic,count,now,target);
}
}
enum DriveInputSource {kInputNone};
'''+extract(state,'struct DriveActions {')+r''';
struct Config {
 bool bicycle=true,motorcycle=false,deckPropulsion=false;
 float balanceSpeed=5,balanceFloor=1.5f;
 float mass=1200;
 float topSpeed=690,dynamicsHalfTrack=0,steerLateralG=.45f,lateralGripScale=1,steerHighSpeedG=.45f;
 float steerBlendStart=8,steerBlendEnd=25,steerHighSpeedRate=1,steerMax=24,steerMin=1.5f;
 unsigned handlingPreset=kHandlingBalanced;
 unsigned livingMount=0,hoverBike=0,actionWheelie=0,paddleReverse=0,monsterTruck=0,kickstart=0;
 float mountAccel=0,animSpeedBase=0,jumpVelocity=0;
 float mountRunAnimSpeed=0,mountCanterAnimSpeed=0,mountGallopAnimSpeed=0;
 float mountCanterThreshold=0,mountGallopThreshold=0,mountSprintThreshold=0;
};
inline bool UsesTyreContact(const Config& c){return !c.hoverBike;}
struct {bool horseGaitLadder=false;} s_cfgGlobal;
namespace EasyBikes {template<class C> unsigned Preset(const C& c) {return c.handlingPreset;}}
'''+extract(braking,'inline float PlanningBraking(')+r'''
namespace HorseGaitPolicy {
'''+gait+r'''
}
Parameters params;
float EffectiveDynamicsFrontDistance(const Config&){return params.frontDistance*70;}
float EffectiveDynamicsRearDistance(const Config&){return params.rearDistance*70;}
float EffectiveDynamicsHalfTrack(const Config&,float fallback){return fallback;}
namespace SupportRide {void ParkingGravity(float&,float&) {}}
bool CanSlipstream(const Config& c){return !c.bicycle;}
struct TESForm {unsigned refID=1;bool GetIsReference(){return true;}} base,world;
struct Cell {TESForm* worldSpace=&world;} cell;
struct TESObjectREFR {unsigned refID=0;TESForm* baseForm=&base;Point position;bool loaded=true;void* GetRefNiNode(){return loaded?this:nullptr;} Point rotation;Cell* parentCell=&cell;bool disabled=false;bool GetDisabled(){return disabled;}} refs[32];
namespace FlightQuery {
bool haveBounds[32]{};FlightShell::Vec3 minimum[32],maximum[32];
bool ReadShapeAabb(TESObjectREFR* ref,FlightShell::Vec3& lo,FlightShell::Vec3& hi,bool worldSpace=false){
 if(!worldSpace || !haveBounds[ref->refID-1])return false;
 lo=minimum[ref->refID-1];hi=maximum[ref->refID-1];return true;
}
}
Point Position(TESObjectREFR* r){return r->position;}
TESObjectREFR* Ref(unsigned id){return id>=1&&id<=32?&refs[id-1]:nullptr;}
constexpr unsigned kNav_Race=4;
struct VehicleSessionState {
 bool driving=true;Config cfg;float heading=0,trueWX=0,trueWY=0;unsigned rideNavMode=kNav_Race;
 struct {float fvWX=0,fvWY=0;} planarMotion;
 struct {float launchMS=0;} controllerSupport;
 struct {bool exhausted=false;} livingMountStamina;
 struct {float fWheelSupport[4]{1,1,1,1};} springs;
 bool passiveMotion=false,flightAuthority=false;
 MotorcyclePitch::State motorcyclePitch;
 State dynamics;
} banks[32];
VehicleSessionState* SessionForVehicle(unsigned id){return id>=1&&id<=32?&banks[id-1]:nullptr;}
Config* ProfileForForm(unsigned id){return id==1?&banks[8].cfg:nullptr;}
template<class... T> void Log(const char*,T...){}
float MountStaminaFraction(unsigned){return -1;}
namespace RaceParkedVehicles {bool Clear(unsigned){return false;}}
bool HkActive(){return true;}
float MotorcycleDabWeight(){return 1;}
namespace HordePickups {bool BoostFor(unsigned){return false;}}
namespace CarCrushClimb {void TyreClimb(unsigned,float (&)[4]){}}
namespace Kickstart {
'''+extract(kickstart,'bool Owns(')+r'''
}
namespace OneBody {
UInt32 CopyHullRefsAfter(UInt32,UInt32*,UInt32,bool=false);
struct HullState {float hp=100;};std::map<unsigned,HullState> s_hulls;
unsigned ProfileFormForHull(unsigned){return 1;}
'''+extract(onebody,'UInt32 CopyHullRefsAfter(')+r'''
}
namespace Racing {
using RaceCore::Clamp;
constexpr unsigned kEntrants=8;
'''+extract(race,'struct Racer {')+r''';
Racer s_racers[8];Track s_track;unsigned s_entrants=8;
enum Phase {Idle,Preparing,Countdown,Running,Results};Phase s_phase=Running;
float s_time=0;bool s_slipstream=true;unsigned s_aiCornerPercent=115,s_rivalCornerPercent=125;
Car s_foreignTraffic[kForeignVehicles];unsigned s_foreignCount=0,s_world=1;bool s_foreignOverflow=false;float s_trafficPoll=0;
unsigned s_kickGeneration=0;
bool Active(){return s_phase!=Idle;}
bool WantsCycleSprint(const Racer&){return false;}
bool CycleFinish(const Racer&){return false;}
Command CarRoadCommand(Racer& r,const Car& car,const Car* traffic,unsigned count,float dt){
 CarRaceNavigation::Access access;access.time=s_time;access.ready=true;access.plan=true;
 access.query=[](void*,const CarRaceNavigation::Path& path,unsigned){return CarRaceNavigation::Hit{path.length,0,PathStop::Clear,true};};
 return CarRaceNavigation::Drive(s_track,r.navigation,r.brain,car,traffic,count,dt,access);
}
'''+';\n'.join(extract(race,s) for s in ['static void BankVelocity(','struct MountScales {','static MountScales MountScalesFor(','static float MountPaceScale(','static void ConfigureCar(','static void ReadParkedCar(','static bool ReadCar(','static bool ReadForeignCar(','static void ReadForeignTraffic(','static Command RoadCommand(','bool Controls('])+r'''
}
enum {kRide_Journey=1,kNav_Hold=255};
struct Ride {unsigned index=0,dismountStage=0,source=0;};
struct Kinematics {float heading=0,measuredSpeed=0;};
namespace HorseMount {
bool AiMountClipActive(unsigned){return false;}
bool AiDismountClipActive(unsigned){return false;}
bool AiActionActive(unsigned){return false;}
bool AiActionCoasts(unsigned){return false;}
}
namespace RiderJourneys {DriveActions Controls(TESObjectREFR*,const Config&,float,float,float,bool,float){assert(false);return {};}}
TESForm* LookupForm(unsigned){return nullptr;}
namespace RideNavigationAccess {struct Vehicle {bool found=false;float velocityX=0,velocityY=0;};Vehicle ReadVehicle(unsigned){return {};}}
namespace WanderPeople {void Following(FormationPeople::Clearance&,TESObjectREFR*,float,float,float,float){}}
namespace RideContinuation {struct Token{};Token Capture(){return {};}bool Current(Token){return true;}}
namespace TrafficHorn {struct State{};void Observe(State&,TESObjectREFR*,const Config&,float,float,bool,float){}}
namespace Traffic {bool HeldAtEdge(unsigned){return false;}}
struct NavState {TrafficHorn::State horn;unsigned mode=0;unsigned chaseTargetID=0,destinationID=0,peopleVehicle=0; bool following=false,trafficWaiting=false;float groupBack=0,peopleTimer=0;FormationPeople::Clearance people;FormationFollow::State formation;};
float CruiseMS(const NavState&,const Config&,int){return 8;}
float JourneyCruiseMS(const Config&,int){return 8;}
struct RoadControlFilter {void* context=nullptr;uint32_t(*apply)(void*,DriveActions&)=nullptr;};
namespace LaneRuntime {struct Outcome{unsigned person=0;bool waiting=false,queueFront=false,blocked=false;};const Outcome* Last(unsigned){assert(false);return nullptr;}}
namespace TrafficYield {struct Decision{bool reassess=false;};Decision Update(unsigned,unsigned,bool,bool,float,const Config&,float,unsigned){assert(false);return {};}}
namespace PatrolRoads {bool Controls(TESObjectREFR*,const Config&,float,float,float,float,bool,DriveActions&,unsigned,bool,RoadControlFilter){assert(false);return false;}unsigned Serial(unsigned){assert(false);return 0;}bool Waiting(unsigned){assert(false);return false;}bool Piloted(unsigned){assert(false);return false;}bool Blocked(unsigned){return false;}bool Gap(unsigned,unsigned,float*){return false;}bool Column(unsigned,unsigned){return false;}}
static const char* endReason=nullptr;
'''+ '\n'.join(line for line in navigation.splitlines() if 'constexpr float k' in line) +'\n'+extract(navigation,'struct RoadGate {')+';\n'+race_first+r'''
 assert(false);return a;
}
FrameInput productionInput(VehicleSessionState& bank,const DriveActions& s_actions,float dt){
 auto* s_cur=&bank;auto& s_dynamics=bank.dynamics;const Config& c=bank.cfg;
 bool s_aiDriving=true,s_engineOn=true,s_fWallNear=false,s_handbrake=false;const auto& p=params;
 float s_fSpeedAlpha=-s_dynamics.yawRate,s_lastTireFx=s_dynamics.contactAccelerationLong,s_lastTireFy=s_dynamics.contactAccelerationLat;
 float velX=s_dynamics.forward,velY=s_dynamics.left;
 float speed=hypot(velX,velY);
 auto steeringEnvelope=ResolveSteeringEnvelope(speed,c.steerLateralG,c.steerHighSpeedG,c.steerBlendStart,c.steerBlendEnd,c.steerHighSpeedRate);
 float steerMaxAngle=SpeedSensitiveSteeringLimit(speed,params.frontDistance+params.rearDistance,steeringEnvelope.lateralG,c.steerMax,c.steerMin);
 StabilityInput stabilityInput;stabilityInput.grounded=true;
 const auto& s_cfg=c;UInt32 s_vehRefID=unsigned(&bank-banks)+1;unsigned s_mountPhase=0;
 bool s_driving=true,s_airborne=false,s_rollover=false,s_dbDrawn=false,s_impactBailoutPending=false,s_balanceBailoutPending=false;
 struct {bool active=false;} s_hkRollover;
'''+unpack+r'''
 float steerInput=steer;steer=0;
 float s_motorcycleIntent=0,s_motorcycleControl=0,s_fSteerDeg=0,motorcycleRiderCommand=0;
 struct {float footDown;unsigned handlingPreset;} request{s_aiDriving?0:MotorcycleDabWeight(),s_cfg.handlingPreset};
'''+extract((root/'drivables/SteeringRuntime.cpp').read_text(),'if (balanceSteering) {').replace('if (balanceSteering)', 'if (true)',1).replace('request.plannedBicycle','s_aiDriving && s_cur->rideNavMode==kNav_Race').replace('motion.headingRate','s_fSpeedAlpha').replace('state.motorcycleIntent','s_motorcycleIntent').replace('state.motorcycleControl','s_motorcycleControl').replace('state.fSteerDeg','s_fSteerDeg')+r'''
 float steering=steer,differentialSteering=0,motorcycleLateralG=steeringEnvelope.lateralG;
 bool boost=false,parkHold=false;float gradeAcceleration=0,normalAcceleration=9.81f,stabilityBrake=0;unsigned stabilityBrakePatch=0;
 DrivingDynamics::FrameInput input;
'''+between(core[core.index('static bool StepPatchDynamics('):],'input.dt = dt;', '\n\t\tbool rolloverActive')+r'''
 SetSupport(input,params,1.1f);return input;
}
using namespace Racing;
void updateCompleted(){for(unsigned i=0;i<s_entrants;++i){auto& r=s_racers[i];
'''+extract(race,'if (r.progress.finished || r.progress.dnf) {')+r'''
}}
void place(unsigned i,float distance,float lateral,float speed=0,bool oncoming=false){
 auto& r=s_racers[i];r={};r.vehicle=i+1;r.base=1;r.car.id=i+1;r.car.present=true;
 r.brain.personality={.7f,.5f,.5f,.5f};r.brain.lane=r.brain.laneTarget=lateral;
 ConfigureCar(r.car,banks[i].cfg);r.car.distance=distance;r.car.lateral=lateral;r.progress.distance=distance;
 auto at=At(s_track,distance);r.car.p=at.p+Point{at.forward.y,-at.forward.x,0}*lateral;
 r.car.heading=atan2(at.forward.x,at.forward.y)+(oncoming?kPi:0);r.car.speed=speed;
 refs[i]={i+1,&base,r.car.p};auto& bank=banks[i];bank={};Reset(bank.dynamics,params);
 auto& state=bank.dynamics;state.positionX=r.car.p.x/70;state.positionY=r.car.p.y/70;
 state.heading=kPi/2-r.car.heading;state.forward=speed;
 state.patch[0].wheelOmega=speed/params.wheelRadiusF;state.patch[2].wheelOmega=speed/params.wheelRadiusR;
 bank.heading=r.car.heading;bank.planarMotion.fvWX=sin(bank.heading)*speed;bank.planarMotion.fvWY=cos(bank.heading)*speed;
}
void refresh(unsigned i){
 auto& r=s_racers[i];auto& bank=banks[i];auto& state=bank.dynamics;
 refs[i].position={state.positionX*70,state.positionY*70,0};bank.heading=RaceCore::Angle(kPi/2-state.heading);
 bank.planarMotion.fvWX=cos(state.heading)*state.forward-sin(state.heading)*state.left;
 bank.planarMotion.fvWY=sin(state.heading)*state.forward+cos(state.heading)*state.left;
 assert(ReadCar(r));auto sample=Project(s_track,r.car.p,r.car.distance);
 r.car.distance=r.progress.distance=sample.distance;r.car.lateral=sample.lateral;
}
void circuit(bool curve){
 s_track={};s_track.halfWidth=420;
 if(curve){s_track.count=800;s_track.length=2*kPi*3500;
  for(unsigned i=0;i<s_track.count;++i){float angle=2*kPi*i/s_track.count;s_track.points[i]={3500*std::sin(angle),3500*std::cos(angle),0};}
 }else{s_track.count=400;s_track.length=400000;
  for(unsigned i=0;i<s_track.count;++i){unsigned side=i/100;float along=(i%100)*1000.f;
   s_track.points[i]=side==0?Point{along,0,0}:side==1?Point{100000,along,0}:side==2?Point{100000-along,100000,0}:Point{0,100000-along,0};}
 }
}
void queue(float dt,bool curve,unsigned riders,unsigned scenario,float spacing=173,float lateral=0){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=riders+1;s_foreignCount=0;
 for(auto& r:s_racers)r={};place(0,10000,lateral);
 float stationSpacing=curve?spacing/(1-lateral/3500):spacing;
 for(unsigned i=1;i<=riders;++i)place(i,10000-stationSpacing*i,lateral);
 bool controlled[8]{};for(unsigned i=1;i<=riders;++i)controlled[i]=true;
 if(scenario==1 || scenario==5){s_entrants=4;place(2,10000,-95);place(3,10000,95);}
 if(scenario==1){
  //block the outer road too; the three central bikes leave usable routes around them.
  for(float lane:{-285.f,-190.f,190.f,285.f}){Car c=s_racers[0].car;c.id=20+s_foreignCount;
   auto at=At(s_track,10000);c.lateral=lane;c.p=at.p+Point{at.forward.y,-at.forward.x,0}*lane;
   s_foreignTraffic[s_foreignCount++]=c;
  }
 }
 if(scenario==2 || scenario==3){s_entrants=3;place(2,scenario==2?11000:12000,-100,scenario==2?3:9,true);}
 if(scenario==4){place(0,10000,0,6);place(1,9000,0,6);}
 for(unsigned i=0;i<s_entrants;++i)for(unsigned j=i+1;j<s_entrants;++j)assert(CycleTest::CycleBodiesSeparated(s_racers[i].car,s_racers[j].car));
 float minDistance[8];unsigned backs[8]{};bool wasBack[8]{};unsigned passed=0;
 for(unsigned i=0;i<8;++i)minDistance[i]=s_racers[i].car.distance;
 while(s_time<90 && passed<riders){
  if(scenario==1 && s_time>8 && refs[2].loaded){refs[2].loaded=refs[3].loaded=false;s_foreignCount=0;}
  for(unsigned i=0;i<s_entrants;++i)refresh(i);
  for(unsigned i=1;i<s_entrants;++i)if(controlled[i]){
   auto& r=s_racers[i];auto& bank=banks[i];auto actions=AiDriveActions(&refs[i],dt);
   assert(actions.analogueSteer && !r.recover && !r.brain.recoveries && !actions.boost);
   if(r.brain.backing&&!wasBack[i])++backs[i];wasBack[i]=r.brain.backing;
   auto input=productionInput(bank,actions,dt);auto p=params;RaceCycle::ApplyEffort(p,CycleEffort(r.brain.personality));
   assert(input.brake==actions.brake && input.throttle==fabs(actions.throttle-actions.reverse));
   if(scenario==5){
    //the timed bypass case must advance all of dt despite stepframe's time cap.
    for(float left=dt;left>.00001f;){float step=std::min(left,.02f);left-=step;
     assert(StepFrame(bank.dynamics,p,productionInput(bank,actions,step)));
    }
   }else assert(StepFrame(bank.dynamics,p,input));
  }
  if(scenario==2 || scenario==3){auto& r=s_racers[2];float distance=r.car.distance-(scenario==2?3:9)*70*dt;
   auto at=At(s_track,distance);auto p=at.p+Point{at.forward.y,-at.forward.x,0}*(-100);
   banks[2].dynamics.positionX=p.x/70;banks[2].dynamics.positionY=p.y/70;banks[2].dynamics.heading=kPi/2-atan2(at.forward.x,at.forward.y)-kPi;
  }
  if(scenario==4){auto& r=s_racers[0];float speed=std::max(0.f,6-3*std::max(0.f,s_time-2));
   auto at=At(s_track,r.car.distance+speed*70*dt);auto& state=banks[0].dynamics;
   state.positionX=at.p.x/70;state.positionY=at.p.y/70;state.heading=kPi/2-atan2(at.forward.x,at.forward.y);state.forward=speed;
  }
  for(unsigned i=0;i<s_entrants;++i)refresh(i);
  passed=0;
  for(unsigned i=1;i<=riders;++i){auto& r=s_racers[i];minDistance[i]=std::min(minDistance[i],r.car.distance);
   if(r.car.distance>s_racers[0].car.distance+r.car.halfLength*2+180)++passed;
   auto at=At(s_track,r.car.distance);float angle=Angle(r.car.heading-atan2(at.forward.x,at.forward.y));
   float hull=r.car.halfWidth*fabs(cos(angle))+r.car.halfLength*fabs(sin(angle));
   if(fabs(r.car.lateral)+hull>=s_track.halfWidth)fprintf(stderr,"road exit t %.2f rider %u d %.1f lane %.1f heading %.2f\n",s_time,i,r.car.distance,r.car.lateral,angle);
   assert(fabs(r.car.lateral)+hull<s_track.halfWidth);
   for(unsigned j=0;j<s_foreignCount;++j)assert(CycleTest::CycleBodiesSeparated(r.car,s_foreignTraffic[j]));
   if(scenario==1&&s_time<8)assert(r.car.distance<10000-112);
  }
  for(unsigned i=0;i<s_entrants;++i)for(unsigned j=i+1;j<s_entrants;++j)if(refs[i].loaded&&refs[j].loaded){
   if(!CycleTest::CycleBodiesSeparated(s_racers[i].car,s_racers[j].car))fprintf(stderr,"overlap dt %.2f curve %u scenario %u t %.2f pair %u/%u d %.1f/%.1f lateral %.1f/%.1f speed %.2f/%.2f back %u/%u\n",dt,curve,scenario,s_time,i,j,s_racers[i].car.distance,s_racers[j].car.distance,s_racers[i].car.lateral,s_racers[j].car.lateral,s_racers[i].car.speed,s_racers[j].car.speed,s_racers[i].brain.backing,s_racers[j].brain.backing);
   assert(CycleTest::CycleBodiesSeparated(s_racers[i].car,s_racers[j].car));
  }
  s_time+=dt;
 }
 printf("queue dt %.2f curve %u riders %u scenario %u spacing %.0f lateral %.0f: %u passed %.2fs\n",dt,curve,riders,scenario,spacing,lateral,passed,s_time);fflush(stdout);
 if(passed<riders)for(unsigned i=1;i<=riders;++i)fprintf(stderr,"rider %u d %.1f lat %.1f speed %.2f target %.1f room %.1f backing %u backs %u tactic %u rival %u\n",i,s_racers[i].car.distance,s_racers[i].car.lateral,s_racers[i].car.speed,s_racers[i].brain.laneTarget,s_racers[i].brain.pathRoom,s_racers[i].brain.backing,backs[i],(unsigned)s_racers[i].brain.tactic,s_racers[i].brain.rival);
 assert(passed==riders);
 if(scenario==5)assert(s_time<8);
 for(unsigned i=1;i<=riders;++i)assert(backs[i]<=4);
}
void nearerBlocker(float dt,bool dnf){
 circuit(false);s_time=0;s_phase=Running;s_entrants=3;
 place(0,14000,-100,8.6f);place(1,9827,0);place(2,10000,16);
 s_racers[2].progress.dnf=dnf;
 auto& r=s_racers[1];r.brain.tactic=Tactic::Pass;r.brain.rival=1;r.brain.passSide=1;
 while(s_time<30 && r.car.distance<10300){
  for(unsigned i=0;i<3;++i)refresh(i);
  auto actions=AiDriveActions(&refs[1],dt);
  auto input=productionInput(banks[1],actions,dt);
  assert(StepFrame(banks[1].dynamics,params,input));refresh(1);
  assert(!r.recover && !r.brain.recoveries);
  assert(CycleTest::CycleBodiesSeparated(r.car,s_racers[2].car));
  assert(fabs(r.car.lateral)+r.car.halfLength<s_track.halfWidth);
  s_time+=dt;
 }
 printf("nearer blocker dt %.2f dnf %u: d %.1f speed %.2f lane %.1f target %.1f rival %u after %.2fs\n",dt,dnf,r.car.distance,r.car.speed,r.car.lateral,r.brain.laneTarget,r.brain.rival,s_time);fflush(stdout);
 assert(r.car.distance>=10300);
 s_racers[2].progress.dnf=true;refs[2].position=At(s_track,10050).p;
 updateCompleted();assert(fabs(s_racers[2].car.distance-10050)<.1f);
 refs[2].baseForm=nullptr;updateCompleted();assert(!s_racers[2].car.present);refs[2].baseForm=&base;
}
void parkedTraffic(float dt,bool curve,bool stopped,float yaw){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=8;s_foreignCount=0;s_trafficPoll=0;
 OneBody::s_hulls.clear();
 for(unsigned i=0;i<8;++i){place(i,5000-350*i,i%2?110:-110);OneBody::s_hulls[i+1]={};}
 place(1,stopped?9827:9000,0,stopped?0:6);
 auto at=At(s_track,10000);refs[8]={9,&base,at.p};refs[8].rotation.z=atan2(at.forward.x,at.forward.y)-kPi/2+yaw;
 banks[8].driving=false;OneBody::s_hulls[9]={};
 ReadForeignTraffic(1);assert(s_foreignCount==1 && s_foreignTraffic[0].id==9 && !s_foreignOverflow);
 auto obstacle=s_foreignTraffic[0];auto& r=s_racers[1];
 //the player's workshop speed setting in the failed game log was 9000 gu/s.
 banks[1].cfg.topSpeed=9000;
 unsigned backs=0;bool backing=false;
 while(s_time<30 && r.car.distance<10300){
  for(unsigned i=0;i<8;++i)refresh(i);
  ReadForeignTraffic(dt);
  auto actions=AiDriveActions(&refs[1],dt);
  auto input=productionInput(banks[1],actions,dt);
  assert(StepFrame(banks[1].dynamics,params,input));refresh(1);
  if(r.brain.backing&&!backing)++backs;backing=r.brain.backing;
  assert(!r.recover && !r.brain.recoveries);
  if(!CycleTest::CycleBodiesSeparated(r.car,obstacle))fprintf(stderr,"foreign overlap dt %.2f curve %u stopped %u yaw %.2f d %.1f lane %.1f speed %.2f\n",dt,curve,stopped,yaw,r.car.distance,r.car.lateral,r.car.speed);
  assert(CycleTest::CycleBodiesSeparated(r.car,obstacle));
  assert(fabs(r.car.lateral)+r.car.halfLength<s_track.halfWidth);
  s_time+=dt;
 }
 printf("parked traffic dt %.2f curve %u stopped %u yaw %.2f: d %.1f time %.2f backs %u\n",dt,curve,stopped,yaw,r.car.distance,s_time,backs);fflush(stdout);
 assert(r.car.distance>=10300 && backs<=2);
 //cars must also see the eighth traffic entry, beyond the seven race opponents.
 place(1,9700,0);banks[1].cfg.bicycle=false;refresh(1);r.brain={};
 auto carActions=AiDriveActions(&refs[1],dt);
 assert(r.brain.rival==9 && (fabs(carActions.steer)>0 || carActions.brake>0));
 banks[8].driving=true;banks[8].heading=atan2(at.forward.x,at.forward.y)+kPi;
 banks[8].planarMotion.fvWX=sin(banks[8].heading)*3;banks[8].planarMotion.fvWY=cos(banks[8].heading)*3;
 ReadForeignTraffic(dt);assert(s_foreignCount==1 && fabs(s_foreignTraffic[0].speed-3)<.001f);
 assert(fabs(Angle(s_foreignTraffic[0].heading-banks[8].heading))<.001f);
 banks[8].driving=false;
 refs[8].disabled=true;ReadForeignTraffic(dt);assert(s_foreignCount==0);
 refs[8].disabled=false;refs[8].loaded=false;ReadForeignTraffic(1);assert(s_foreignCount==0);
 refs[8].loaded=true;refs[8].position.z=300;ReadForeignTraffic(1);assert(s_foreignCount==0);
 refs[8].position.z=0;TESForm otherWorld;otherWorld.refID=2;Cell otherCell;otherCell.worldSpace=&otherWorld;
 refs[8].parentCell=&otherCell;ReadForeignTraffic(1);assert(s_foreignCount==0);refs[8].parentCell=&cell;
 for(unsigned id=9;id<=25;++id){refs[id-1]={id,&base,at.p};banks[id-1].driving=false;OneBody::s_hulls[id]={};}
 ReadForeignTraffic(1);assert(s_foreignCount==kForeignVehicles && s_foreignOverflow);
 auto held=AiDriveActions(&refs[1],dt);assert(held.brake==1 && held.throttle==0 && held.reverse==0);
 OneBody::s_hulls.clear();ReadForeignTraffic(1);assert(s_foreignCount==0 && !s_foreignOverflow);
}
int main(int argc,char** argv){assert(argc==2);bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  for(float dt:{.02f,.1f})for(bool curve:{false,true})for(bool stopped:{false,true})for(float yaw:{0.f,.7f,1.57f})parkedTraffic(dt,curve,stopped,yaw);
  for(float dt:{.02f,.1f})for(bool dnf:{false,true})nearerBlocker(dt,dnf);
  circuit(false);s_entrants=2;place(0,10000,0,6);place(1,9827,0);
  banks[0].driving=false;refs[0].position=At(s_track,10040).p;assert(ReadCar(s_racers[0]));
  assert(s_racers[0].car.speed==0&&s_racers[0].car.slip==0&&fabs(s_racers[0].car.distance-10040)<.1f);
  s_racers[1].roadSpeed=0;
  auto held=AiDriveActions(&refs[1],.1f);assert(held.throttle==0&&held.reverse==0&&held.brake==1&&!s_racers[1].recover);
  for(float dt:{.02f,.1f})for(bool curve:{false,true}){
   queue(dt,curve,1,0);queue(dt,curve,3,0);queue(dt,curve,7,0);queue(dt,curve,1,1);queue(dt,curve,1,2);queue(dt,curve,1,3);queue(dt,curve,1,4);queue(dt,curve,1,5);
   for(float lateral:{-121.f,121.f})for(float spacing:{116.f,140.f,230.f})queue(dt,curve,1,0,spacing,lateral);
   queue(dt,curve,7,0,140);
  }
 }
 assert(found);puts("PASS production stopped queues, curves, blocked gaps and approaching traffic");return 0;
}
'''
def run():
    out=Path(os.environ.get('CYCLE_TEST_OUT',root/'build/cycle_queue_20260915'))
    out.mkdir(parents=True,exist_ok=True)
    cpp=out/'production.cpp';exe=out/'production';cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini')],check=True)

if __name__ == "__main__":
    run()

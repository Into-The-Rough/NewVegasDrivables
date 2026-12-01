"""Exercise production race requests, assignment, cycling policy and native chooser."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
import subprocess
from tempfile import TemporaryDirectory

ROOT=Path(__file__).resolve().parents[1]
race=legacy_transition_schema((ROOT/'drivables/Racing.cpp').read_text())
core=legacy_transition_schema((ROOT/'Drivables.cpp').read_text())
menu=(ROOT/'drivables/ConfigMenu.cpp').read_text()
braking=(ROOT/'drivables/RideBraking.h').read_text()

def extract(source,signature):
    a=source.index(signature);b=source.index('{',a);depth=1
    for end in range(b+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[a:end+1]
    raise AssertionError(signature)

def between(source,start,end):
    a=source.index(start);return source[a:source.index(end,a)]

gait=between((ROOT/'drivables/HorseGaitPolicy.h').read_text(),'constexpr unsigned kRungs','\n\t//the run clip').replace('Drivables::Config','Config')

fixture=r'''
#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "drivables/Racing.h"
#include "dynamics/RaceStrike.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/RaceCycle.h"
#include "dynamics/RaceFinish.h"
#include "drivables/VehicleServicePolicy.h"
#include "drivables/RepconnArenaRace.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/RoadWetness.h"
#include "drivables/RaceConditions.h"
#include "dynamics/RaceMount.h"
#include "dynamics/RaceFence.h"
#include "dynamics/CarRaceNavigation.h"
#include "dynamics/RaceContactPolicy.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <thread>
#include <vector>
#include <string>
#include <strings.h>
using UInt32=unsigned;
using LONG=int;
constexpr int _TRUNCATE=-1;
#define _stricmp strcasecmp
LONG InterlockedExchange(volatile LONG* p,LONG v){LONG old=*p;*p=v;return old;}
template<size_t N>void strcpy_s(char(&out)[N],const char* text){snprintf(out,N,"%s",text);}
template<size_t N>void strncpy_s(char(&out)[N],const char* text,int){snprintf(out,N,"%s",text);}
template<size_t N,typename...A>void sprintf_s(char(&out)[N],const char* fmt,A...a){snprintf(out,N,fmt,a...);}
namespace Drivables {
using namespace RaceCore;
using RaceCore::Clamp;
struct Config {
 bool fixedWing=false,oneBody=true,havokDrive=true,bicycle=false,motorcycle=false,boat=false,livingMount=false,deckPropulsion=false;
 bool hoverRigidFlight=false,hoverBike=false,humanPowered=false,standingRider=false; unsigned bodyIdleLow=1;
 float topSpeed=2000,dynamicsHalfTrack=80,front=100,rear=100;
 float steerLateralG=.45f,lateralGripScale=1,steerHighSpeedG=.45f,steerBlendStart=8,steerBlendEnd=25,steerHighSpeedRate=1;
 float mountAccel=0,animSpeedBase=0,jumpVelocity=0,mountRunAnimSpeed=0,mountCanterAnimSpeed=0,mountGallopAnimSpeed=0;
 float mountCanterThreshold=0,mountGallopThreshold=0,mountSprintThreshold=0;
 bool fuelOn=false;float fuelCap=0;
 char promptText[64]="Drive vehicle";
};
struct {bool horseGaitLadder=false;} s_cfgGlobal;
'''+extract(braking,'inline float PlanningBraking(')+r'''
namespace HorseGaitPolicy {
'''+gait+r'''
}
Config profiles[4];
struct TESForm {
 unsigned refID=0;bool reference=false,bound=true;unsigned typeID=0;
 bool GetIsReference(){return reference;}bool IsBoundObject(){return bound;}
 const char* GetName(){return refID==1 ? "Car" : "Bicycle";}
};
TESForm bases[4];
TESForm* LookupForm(unsigned id){return id && id<4 ? &bases[id] : nullptr;}
Config* ProfileForForm(unsigned id){return id && id<4 ? &profiles[id] : nullptr;}
float EffectiveDynamicsFrontDistance(const Config& c){return c.front;}
float EffectiveDynamicsRearDistance(const Config& c){return c.rear;}
struct TESObjectREFR {unsigned refID=0;TESForm* baseForm=nullptr;Point position;};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();};
PlayerCharacter player;PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
std::string notice;void CornerMessage(const char* s){notice=s;}
template<class...A>void Log(const char*,A...){}
struct LogScope{};
unsigned GetTickCount(){return 123;}
unsigned playerVehicle=0,currentWorld=42;
unsigned GetPlayerVehicle(){return playerVehicle;}
TESObjectREFR refs[8];
TESObjectREFR* Ref(unsigned id){for(auto& ref:refs)if(ref.refID==id)return &ref;return nullptr;}
Point Position(TESObjectREFR* ref){return ref ? ref->position : Point{};}
namespace ConfigMenu {
 struct VehicleProfile {unsigned formID=0;char name[64]{};};
 unsigned closes=0;
 void Close(){++closes;}
 unsigned GetRiddenProfile(){auto* ref=Ref(playerVehicle);return ref && ref->baseForm ? ref->baseForm->refID : 0;}
 unsigned GetProfileCount(){return 3;}
 bool GetProfile(unsigned i,VehicleProfile& profile){if(i>=3)return false;profile.formID=i+1;strcpy_s(profile.name,i ? "Bicycle" : "Car");return true;}
 void SetRaceResults(const RaceFinish::Board&,bool){}
}
}
'''
config=(ROOT/'drivables/Config.h').read_text()
fixture+= '\nnamespace Drivables {\n'+extract(config,'inline bool IsPedalBike(')+extract(config,'inline bool HasExposedRider(')+extract((ROOT/'drivables/VehicleServiceSnapshot.cpp').read_text(),'VehicleServicePolicy::VehicleClass VehicleClassFor(')+extract(core,'bool Racing::CanSlipstream(')+extract(core,'Racing::VehicleKind Racing::VehicleForBase(')+'\n}\n'
fixture+=r'''
namespace Drivables::Racing {
using namespace RaceCore;
constexpr unsigned kEntrants=8;
unsigned s_foreignCount=0;bool s_foreignOverflow=false;float s_trafficPoll=0;
'''+extract(race,'struct Racer {')+r''';
Racer s_racers[8];
enum Phase {Idle,Preparing,Countdown,Running,Results};
Phase s_phase=Idle;
bool s_kickRequested=false;
unsigned s_kickGeneration=0,s_kickEffectCount=0;
int s_kickSide=0;
float s_kickPoll=0;
unsigned s_courseIndex=2,s_world=42,s_vehicleCount=2,s_vehicles[16]{1,2},s_playerVehicle=2;
unsigned s_driverCount=7,s_drivers[16]{11,12,13,14,15,16,17},s_opponents=7,s_entrants=8;
char s_driverNames[16][48]{"Pete","Sunny","Chet","Trudy","Doc","Boone","Cass"};
unsigned s_requestedLaps=0,s_defaultLaps=5,s_settingLaps=2,s_laps=0;
unsigned s_obstacleLevel=2,s_raiderLevel=2,s_raceObstacles=0,s_raceRaiders=0;bool s_raceJumps=false;
unsigned s_aiCornerPercent=115,s_rivalCornerPercent=125;
unsigned s_navigationOwner=0,s_navigationAfter=0,s_navigationCasts=0;float s_navigationMicros=0,s_navigationCredit=0;
bool s_loaded=true,s_loadRoad=false,s_raceRoad=false,s_catchup=true;
'''+between(race,'struct Course {','\n\tstatic unsigned s_courseIndex')+r'''
struct PlayerCar {const char* name;};constexpr PlayerCar kPlayerCars[]={{"Car"}};unsigned s_playerCar=0;
std::mutex s_requestMutex;volatile LONG s_request=0;StartRequest s_start,s_queuedStart;
struct VehicleSessionState {bool driving=false,driveActive=true;unsigned mountPhase=0;Config cfg;float trueWX=0,trueWY=0,heading=kPi/2;struct {float fvWX=0,fvWY=0;} planarMotion;} s_aiSessions[8],s_playerSession;
unsigned s_aiSessionCap=8;
Track s_track;
float s_time=0,s_phaseTime=0,s_hudTime=0,s_playerDoneTime=-1,s_speechPoll=0,s_speechAfter=0,s_hoverReportWait=0,s_hoverPoll=0;
unsigned s_gateIndex=0,s_speechVehicle=0,s_speechTopic=0,s_hoverReports=0;
bool s_resultsOpen=false,s_resultsOffered=false;
RaceFinish::Board s_results;RaceFinish::PromptInput s_finishInput;RaceFinish::Action s_finishRequest=RaceFinish::None;
std::uint32_t s_rng=1;char s_notice[128]{};
struct Graphic{} s_gate,s_flash;void HideGraphic(Graphic&){}
struct Hover{} s_hoverLabels[8];
unsigned courseCalls=0,spawnCalls=0;bool failCourse=false;
bool InWorld(){return currentWorld==s_world;}bool LoadTrack(){return s_loaded;}
unsigned LoanCarBase(){return 1;}
UInt32 Resolve(const char*,unsigned){return 0;}
bool SelectCourseForKind(VehicleKind){return false;}
float MountStaminaFraction(unsigned){return -1;}
struct Persisted {float fuel=0;};Persisted& Persist(unsigned,const Config&){static Persisted p;return p;}
namespace RaceTravel {unsigned begins=0;bool Begin(unsigned,const StartRequest&){++begins;return true;}}
namespace RacePresentation {void Reset(){}}
namespace RaceGridRevs {void Reset(){}}
namespace RacePodium {unsigned releases=0;void Release(){++releases;}}
namespace OneBody {bool hulls=true;bool IsHull(unsigned id){return hulls&&Ref(id)!=nullptr;}}
bool IsLivingMountActor(TESObjectREFR* ref){return ref&&!OneBody::hulls;}
namespace RaceWeapons {bool InitHooks(){return true;}void Set(unsigned,unsigned*,unsigned){}}
namespace RaceRoad {bool Begin(unsigned,const Track&){return true;}}
namespace RaceAudio {void Start(){}}
namespace RaceAnnouncerCore { enum class Moment { Kick, Fence, Dynamite, Record }; }
namespace RaceAnnouncer { void Moment(RaceAnnouncerCore::Moment, unsigned) {} void Reset() {} void ReloadSettings(const char*) {} }
static const char* FormFullName(TESForm* form) { return form ? form->GetName() : nullptr; }
bool ApplyCourse(){++courseCalls;return !failCourse;}
void ClearDraft(){}
void RetireCar(Racer&){}
void ReadCar(Racer& r){r.car.p=Ref(r.vehicle)->position;r.car.heading=s_playerSession.heading;}
bool Spawn(Racer& r){auto& ref=refs[spawnCalls];ref={100+spawnCalls,LookupForm(r.base),r.car.p};++spawnCalls;r.vehicle=ref.refID;r.owned=true;return true;}
void Stop(const char* s){s_phase=Results;notice=s;}
'''
fixture+='\n'.join(extract(race,s) for s in ['static bool RouteDefaults(', 'bool CourseIsKart(', 'static void BankVelocity(', 'static bool CycleFinish(const Racer& r)\n\t{', 'static bool WantsCycleSprint(const Racer& r)\n\t{', 'bool StepCycleSprint(', 'float PedalEffortScale(', 'bool Active()', 'bool QueueSetup(', 'bool QueueStart(', 'void QueueEnd()', 'unsigned GetVehiclePool(', 'bool CanOpenSetup()', 'bool GetStartDefaults(', 'static void ConfigureCar('])
fixture+='\n'+between(race,'struct MountScales {','\n\tstatic bool NavigationReady(')+'\n'+extract(race,'static void Start()')
a=race.index('\n\t\tPoint before = r.car.p;',race.index('static void Remote('))
b=race.index('\n\t\tr.progress.distance +=',a)
fixture+='\nstatic void RemoteMotion(Racer& r,float dt){'+race[a:b]+'\n}\n'
fixture+='\nvoid CatchupTick(Racer& r,unsigned i,float dt){'+race[race.index('if (i) r.brain.catchup = s_catchup'):race.index(';',race.index('if (i) r.brain.catchup = s_catchup'))+1]+'}\n'
fixture+=r'''
void reset(){
 s_phase=Idle;s_start={};s_queuedStart={};s_request=0;courseCalls=spawnCalls=ConfigMenu::closes=0;failCourse=false;
 s_courseIndex=2;s_world=currentWorld=42;s_vehicleCount=2;s_vehicles[0]=1;s_vehicles[1]=2;s_playerVehicle=2;playerVehicle=0;
 s_requestedLaps=0;s_settingLaps=2;s_defaultLaps=5;s_loadRoad=false;s_opponents=7;s_aiSessionCap=8;OneBody::hulls=true;
 s_playerSession={};for(auto& bank:s_aiSessions)bank={};for(auto& racer:s_racers)racer={};for(auto& ref:refs)ref={};
 for(unsigned i=1;i<4;++i){profiles[i]={};bases[i]={i};}
 for(unsigned i=2;i<4;++i){profiles[i].bicycle=true;profiles[i].topSpeed=690;profiles[i].front=profiles[i].rear=43.029f;profiles[i].dynamicsHalfTrack=0;}
 s_track={};s_track.count=4;s_track.length=40000;s_track.halfWidth=420;
 s_track.points[0]={0,0,0};s_track.points[1]={10000,0,0};s_track.points[2]={10000,10000,0};s_track.points[3]={0,10000,0};
 s_track.gateCount=4;s_track.gates[0].p=s_track.points[0];player.refID=20;player.position={0,0,0};
}
void consume(){std::lock_guard<std::mutex> lock(s_requestMutex);s_requestedLaps=s_queuedStart.laps;s_start=s_queuedStart;s_queuedStart={};s_request=0;}
void catchupTests(){
 reset();s_entrants=2;s_time=20;s_track.gates[1].distance=10000;
 auto& r=s_racers[1];auto& player=s_racers[0];r.progress.started=player.progress.started=true;r.progress.next=player.progress.next=1;
 r.progress.distance=1000;player.progress.distance=5200;r.car.cycle=true;
 for(unsigned i=0;i<80;++i)CatchupTick(r,1,.1f);assert(std::fabs(r.brain.catchup-.06f)<.000001f);
 r.vehicle=101;s_phase=Running;float physical=0;PedalEffortScale(UInt32(101),physical);assert(physical==r.brain.catchup);
 player.progress.distance=500;for(unsigned i=0;i<20;++i)CatchupTick(r,1,.1f);assert(r.brain.catchup<.000001f);
 player.progress.distance=5200;
 r.brain.catchup=0;r.car.cycle=false;CatchupTick(r,1,.1f);assert(r.brain.catchup==0);
 r.car.cycle=true;s_time=5;CatchupTick(r,1,.1f);assert(r.brain.catchup==0);
 s_time=20;s_catchup=false;CatchupTick(r,1,.1f);assert(r.brain.catchup==0);s_catchup=true;
 puts("PASS production catch-up wiring uses bicycle threshold and preserves startup delay/toggle");
}
void sprintTests(){
 reset();s_phase=Running;s_entrants=2;s_laps=5;s_time=20;
 auto& r=s_racers[1];r.vehicle=101;r.car.cycle=true;r.car.topSpeed=9.85f;
 r.car.distance=39000;r.progress.started=true;r.progress.laps=0;r.brain.personality={.5f,.5f,.5f,.5f};s_racers[0].car.distance=38000;
 assert(!CycleFinish(r)&&WantsCycleSprint(r));r.progress.laps=4;assert(CycleFinish(r)&&WantsCycleSprint(r));
 r.progress.laps=0;r.car.distance=15000;
 for(float gap:{-12000.f,-5000.f,0.f,500.f,4200.f,12000.f}){
  s_racers[0].car.distance=r.car.distance+gap;
  assert(WantsCycleSprint(r));
 }
 s_time=1;assert(!WantsCycleSprint(r));s_time=20;
 r.progress.laps=0;r.car.distance=1000;s_racers[0].car.distance=3000;assert(WantsCycleSprint(r));
 bool boost=false;float initial=r.energy.reserve;assert(StepCycleSprint(UInt32(101),.1f,true,true,boost)&&boost&&r.energy.reserve<initial);
 r.motionReady=true;r.motionParams.bicycle=true;r.remote=true;float remaining=r.energy.reserve;RemoteMotion(r,.1f);assert(std::fabs(r.energy.reserve-(remaining-1.8f))<.001f);r.remote=false;
 assert(!StepCycleSprint(UInt32(0),.1f,true,true,boost)&&!StepCycleSprint(UInt32(100),.1f,true,true,boost));
 unsigned bursts=0;bool was=false;float sprintSeconds=0;
 for(unsigned i=0;i<1200;++i){StepCycleSprint(UInt32(101),.1f,true,WantsCycleSprint(r),boost);if(boost&&!was)++bursts;was=boost;if(boost)sprintSeconds+=.1f;assert(r.energy.reserve>=0&&r.energy.reserve<=100);}
 assert(bursts>1&&bursts<15);
 assert(sprintSeconds>20 && sprintSeconds<45);
 printf("NPC sustained race effort: %u bursts, %.1f sprint seconds in 120 seconds\n",bursts,sprintSeconds);
 StepCycleSprint(UInt32(101),.1f,false,true,boost);assert(!boost&&!r.energy.active);
 r.energy={};r.energy.reserve=0;for(unsigned i=0;i<10;++i)StepCycleSprint(UInt32(101),.1f,true,true,boost);assert(!boost&&std::fabs(r.energy.reserve-6)<.001f);
 r.energy={};r.energy.reserve=9;StepCycleSprint(UInt32(101),.1f,true,true,boost);assert(!boost);
 r.energy={};r.energy.rest=1;assert(!WantsCycleSprint(r));r.energy.rest=0;r.knockedOff=true;assert(!WantsCycleSprint(r));
 r.knockedOff=false;r.car.cycle=false;assert(!WantsCycleSprint(r));r.car.cycle=true;r.progress.finished=true;assert(!WantsCycleSprint(r));
 puts("PASS production NPC sprint bursts, stamina drain/recovery, player exclusion, finish-lap gating and disabled racers");
}
void buggyTests(){
 reset();s_courseIndex=kIvanpahBuggyCourse;s_playerVehicle=1;s_defaultLaps=3;
 StartRequest defaults;assert(GetStartDefaults(defaults));
 assert(defaults.playerBase==1 && defaults.opponents==3 && defaults.laps==3);
 assert(defaults.count==1 && defaults.vehicles[0]==1 && !defaults.obstacles && !defaults.raiders);
 assert(QueueSetup(defaults));consume();Start();
 assert(s_phase==Preparing && spawnCalls==4 && s_entrants==4 && s_laps==3);
 for(unsigned i=0;i<4;++i){
  assert(s_racers[i].base==1 && std::fabs(s_racers[i].car.lateral)==150);
  assert(s_racers[i].progress.distance==-650 || s_racers[i].progress.distance==-1300);
  for(unsigned j=0;j<i;++j)
   assert(Distance(s_racers[i].car.p,s_racers[j].car.p)>=299);
 }
 reset();s_courseIndex=kIvanpahBuggyCourse;s_playerVehicle=1;s_defaultLaps=3;
 assert(QueueStart());consume();Start();assert(spawnCalls==4 && s_laps==3);
 for(unsigned i=0;i<4;++i)assert(s_racers[i].base==1);
 reset();s_courseIndex=kIvanpahBuggyCourse;s_playerVehicle=1;s_defaultLaps=3;
 assert(QueueStart(5));consume();Start();assert(spawnCalls==4 && s_laps==5);
 for(bool hull:{false,true})for(bool wrong:{false,true}){
  reset();s_courseIndex=kIvanpahBuggyCourse;s_playerVehicle=1;s_defaultLaps=3;OneBody::hulls=hull;
  s_track.count=128;
  for(unsigned i=0;i<128;++i){
   float s=i*312.5f;Point p=s<10000?Point{s,0,0}:s<20000?Point{10000,s-10000,0}
    :s<30000?Point{30000-s,10000,0}:Point{0,40000-s,0};
   s_track.points[i]={-53000+.70710678f*(p.x-p.y),-84000+.70710678f*(p.x+p.y),0};
  }
  s_track.gates[0].p=s_track.points[0];
  auto grid=At(s_track,-650);refs[0]={999,&bases[1],grid.p};playerVehicle=999;
  s_playerSession.heading=std::atan2(grid.forward.x,grid.forward.y)+(wrong?kPi:0);
  assert(QueueStart());consume();Start();
  if(hull)assert(spawnCalls==3 && s_phase==Preparing && s_racers[0].vehicle==999 && !s_racers[0].positioned);
  else assert(wrong ? !spawnCalls && s_phase==Idle : spawnCalls==3 && s_phase==Preparing && s_racers[0].positioned);
 }
 puts("PASS four buggy defaults, identical field, compact grid, console starts, lap override and rotated-grid heading");
}
void apiTests(){
 reset();assert(VehicleForBase(1)==Cars && VehicleForBase(2)==Bicycles && VehicleForBase(0)==InvalidVehicle);
 bases[2].reference=true;assert(VehicleForBase(2)==InvalidVehicle);bases[2].reference=false;
 bases[2].bound=false;assert(VehicleForBase(2)==InvalidVehicle);bases[2].bound=true;
 profiles[2].boat=true;assert(VehicleForBase(2)==InvalidVehicle);profiles[2].boat=false;
 profiles[2].bodyIdleLow=0;assert(VehicleForBase(2)==InvalidVehicle);profiles[2].bodyIdleLow=1;
 profiles[2].topSpeed=NAN;assert(VehicleForBase(2)==InvalidVehicle);profiles[2].topSpeed=690;
 profiles[2].deckPropulsion=true;assert(VehicleForBase(2)==InvalidVehicle);profiles[2].deckPropulsion=false;
 assert(CanSlipstream(profiles[1])&&!CanSlipstream(profiles[2]));profiles[1].boat=true;assert(!CanSlipstream(profiles[1]));profiles[1].boat=false;
 profiles[1].livingMount=true;assert(!CanSlipstream(profiles[1]));profiles[1].livingMount=false;
 profiles[1].deckPropulsion=true;assert(!CanSlipstream(profiles[1]));profiles[1].deckPropulsion=false;
 Car car;ConfigureCar(car,profiles[2]);assert(car.cycle&&!car.allowDraft&&!car.allowContact&&car.topSpeed<12&&std::fabs(car.topSpeed-690.f/70)<.001f&&car.halfWidth==35);
 ConfigureCar(car,profiles[1]);assert(!car.cycle&&car.allowContact&&car.topSpeed==2000.f/70&&car.halfLength>=150);
 Racer remote;remote.car.cycle=true;remote.car.topSpeed=9.85f;remote.car.braking=3;remote.car.speed=8;
 RemoteMotion(remote,.02f);assert(remote.car.speed==0);
 remote.motionReady=true;for(const auto& profile:ReadProfiles("'''+str(ROOT/'config/NewVegasDrivables.ini')+r'''"))if(profile.section=="Vehicle3")remote.motionParams=BuildParameters(profile);
 assert(remote.motionParams.bicycle&&remote.motionParams.engineIdleRPM==0);
 DrivingDynamics::Reset(remote.motion,remote.motionParams);
 Racer baselineRemote=remote;
 for(unsigned i=0;i<500;++i){RemoteMotion(remote,.02f);assert(std::isfinite(remote.car.speed)&&remote.car.speed>=0&&remote.car.speed<=9.85f);}
 assert(remote.car.speed>1&&remote.motion.patch[1].support==0&&remote.motion.patch[3].support==0);
 s_phase=Running;s_entrants=2;s_racers[1]=baselineRemote;s_racers[1].vehicle=101;s_racers[1].brain.personality={1,1,1,1};
 float catchup=0;assert(PedalEffortScale(UInt32(101),catchup)==1.04f && catchup==0);
 for(unsigned i=0;i<500;++i)RemoteMotion(s_racers[1],.02f);
 assert(s_racers[1].car.speed>remote.car.speed && s_racers[1].motionParams.engineTorque==baselineRemote.motionParams.engineTorque && s_racers[1].motionParams.engineMaxRPM==baselineRemote.motionParams.engineMaxRPM);
 reset();
 StartRequest request;request.playerBase=2;request.count=2;request.vehicles[0]=2;request.vehicles[1]=3;request.laps=3;
 unsigned podiumReleases=RacePodium::releases;
 assert(QueueSetup(request));request.vehicles[0]=1;assert(s_queuedStart.vehicles[0]==2);consume();Start();
 assert(s_phase==Preparing&&spawnCalls==8&&courseCalls==1&&ConfigMenu::closes==1&&s_laps==3);
 //a new race drops the last race's podium
 assert(RacePodium::releases==podiumReleases+1);
 assert(s_racers[0].base==2);for(unsigned i=1;i<8;++i)assert(s_racers[i].base==(i%2 ? 2 : 3));
 assert(s_raceObstacles==0&&s_raceRaiders==0);
 reset();assert(QueueStart());consume();Start();assert(s_phase==Preparing&&s_laps==5&&s_racers[0].base==2);for(auto& r:s_racers)assert(r.base==2);
 reset();s_courseIndex=0;assert(QueueStart(2));consume();Start();assert(s_phase==Preparing&&s_laps==2&&s_racers[0].base==1);for(auto& r:s_racers)assert(r.base==1);
 reset();request={};request.setup=true;request.playerBase=2;request.count=1;request.vehicles[0]=2;request.opponents=3;request.laps=4;request.obstacles=1;request.raiders=3;
 assert(QueueSetup(request));consume();Start();assert(spawnCalls==4&&s_laps==4&&s_raceObstacles==1&&s_raceRaiders==3&&s_opponents==7&&s_obstacleLevel==2);
 reset();request={};request.playerBase=2;request.count=1;request.vehicles[0]=1;assert(QueueSetup(request));consume();Start();assert(s_phase==Preparing);
 assert(std::fabs(s_racers[0].progress.distance-s_racers[2].progress.distance)>=1200);
 reset();request={};request.count=17;assert(!QueueSetup(request));request={};request.count=1;request.vehicles[0]=0;assert(!QueueSetup(request));
 request={};request.laps=11;assert(!QueueSetup(request));request={};request.setup=true;request.opponents=8;assert(!QueueSetup(request));
 reset();request={};request.playerBase=2;assert(QueueSetup(request));profiles[2].havokDrive=false;consume();Start();assert(!courseCalls&&!spawnCalls&&s_phase==Idle);
 reset();request={};request.playerBase=2;request.world=999;assert(QueueSetup(request));consume();Start();assert(!courseCalls&&!spawnCalls&&s_phase==Idle);
 reset();request={};request.playerBase=1;refs[0]={999,&bases[2],At(s_track,-1000).p};playerVehicle=999;assert(QueueSetup(request));consume();Start();assert(spawnCalls==7&&courseCalls==1&&s_phase==Preparing&&s_racers[0].vehicle==999&&s_racers[0].base==2&&!s_racers[0].positioned);
 reset();OneBody::hulls=false;request={};request.playerBase=1;refs[0]={999,&bases[2],At(s_track,-1000).p};playerVehicle=999;assert(QueueSetup(request));consume();Start();assert(!spawnCalls&&!courseCalls&&s_phase==Idle);
 reset();request={};request.playerBase=2;request.count=1;request.vehicles[0]=2;assert(QueueSetup(request));QueueEnd();assert(s_request==-1&&!s_queuedStart.count);
 assert(QueueStart(1)&&s_request==2&&!s_queuedStart.count&&!s_queuedStart.playerBase);
 reset();unsigned pool[16];assert(GetVehiclePool(pool,16,Bicycles)==1&&pool[0]==2);s_vehicleCount=1;assert(GetVehiclePool(pool,16,Bicycles)==2&&pool[0]==2&&pool[1]==3);
 StartRequest defaults;assert(GetStartDefaults(defaults)&&defaults.playerBase==2&&defaults.laps==5&&defaults.world==42&&defaults.obstacles==0);
 s_phase=Running;assert(!GetStartDefaults(defaults));
 reset();std::vector<std::thread> writers;
 for(unsigned i=0;i<4;++i)writers.emplace_back([i]{for(unsigned n=0;n<1000;++n){StartRequest r;r.laps=i+1;r.playerBase=2;r.count=i+1;for(unsigned j=0;j<r.count;++j)r.vehicles[j]=2;assert(QueueSetup(r));}});
 for(auto& thread:writers)thread.join();assert(s_queuedStart.count==s_queuedStart.laps&&s_request==(int)s_queuedStart.laps+1);
}
}
'''
#the actual chooser edits and queue are values-only; engine work happens in ProcessPending
state=menu[menu.index('bool s_raceSetupRequested='):menu.index('RaceSettings::Values s_racePreview')]
fixture+=r'''
namespace Drivables::Racing {
unsigned CourseCount(){return 3;}
unsigned CourseWorld(unsigned course){return course==1?0:42;}
}
namespace Drivables::RaceConditions {
unsigned chosenWorld=0;Choice chosen;
void Choose(unsigned world,const Choice& choice){chosenWorld=world;chosen=choice;}
unsigned WeatherCount(){return 3;}
unsigned WeatherForm(unsigned index){return index<3?index*16:0;}
unsigned WeatherIndex(unsigned form){return form==16?1:form==32?2:0;}
}
namespace Drivables::RaceTravel {
bool CourseDefaults(unsigned course,Racing::StartRequest& out){
 if(course==1)return false;
 out={};out.playerBase=course==0?1:2;out.laps=course==0?2:5;out.opponents=7;out.world=42;return true;
}
}
'''
fixture+='\nnamespace Drivables::ConfigMenu {\n'+state+'\nbool s_raceAfterChoice=false;static bool tipsUnasked=false;bool AskTipsFirst(){return tipsUnasked;}\n'+ '\n'.join(extract(menu,s) for s in ['const char* RaceVehicleName(', 'unsigned NextRaceVehicle(', 'void ApplyRaceCourse()', 'void EditRaceSetup(', 'void QueueRaceStart()'])
fixture+=r'''
void menuTests(){
 s_raceChoiceCount=3;s_raceChoices[0].base=1;s_raceChoices[0].kind=Racing::Cars;strcpy_s(s_raceChoices[0].name,"Car");
 for(unsigned i=1;i<3;++i){s_raceChoices[i].base=i+1;s_raceChoices[i].kind=Racing::Bicycles;strcpy_s(s_raceChoices[i].name,"Bicycle");}
 s_raceKind=Racing::Bicycles;s_raceSetup={};s_raceSetup.setup=true;s_raceSetup.playerBase=2;s_raceCourse=2;
 assert(NextRaceVehicle(2,1)==3&&NextRaceVehicle(3,1)==2&&NextRaceVehicle(2,-1)==3&&NextRaceVehicle(0,1)==2);
 EditRaceSetup(1,1);assert(s_raceSetup.playerBase==3);EditRaceSetup(0,1);assert(s_raceCourse==0&&s_raceKindPending&&s_raceKind==Racing::Cars&&s_raceSetup.playerBase==1&&s_raceSetup.laps==2);
 s_raceKindPending=false;EditRaceSetup(0,1);assert(s_raceCourse==2&&s_raceKindPending&&s_raceKind==Racing::Bicycles&&s_raceSetup.playerBase==2&&s_raceSetup.laps==5);
 for(unsigned i=0;i<20;++i)EditRaceSetup(4,1);assert(s_raceSetup.opponents==7);
 for(unsigned i=0;i<20;++i)EditRaceSetup(3,1);assert(s_raceSetup.laps==10);
 s_raceMode=1;QueueRaceStart();assert(s_raceStartPending&&s_pendingStart.count==1&&s_pendingStart.vehicles[0]==2);
 EditRaceSetup(1,1);assert(s_raceSetup.playerBase==2);
 s_raceStartPending=false;s_raceMode=2;EditRaceSetup(kRaceSetupRows,1);assert(s_raceRoster[0]==3);QueueRaceStart();
 //the weather row walks the listed forms and wraps to the course's own, the hour row walks its presets
 s_raceStartPending=false;EditRaceSetup(7,1);assert(s_raceSetup.weather==16);EditRaceSetup(7,1);EditRaceSetup(7,1);assert(s_raceSetup.weather==0);EditRaceSetup(7,-1);assert(s_raceSetup.weather==32);
 EditRaceSetup(8,-1);assert(s_raceSetup.hour==RaceConditions::Night);EditRaceSetup(8,1);assert(s_raceSetup.hour==RaceConditions::CourseHour);
 assert(s_raceRoster[0]==3&&s_pendingStart.weather==0);QueueRaceStart();assert(s_pendingStart.weather==32&&s_pendingStart.hour==RaceConditions::CourseHour);
 assert(s_pendingStart.count==7&&s_pendingStart.vehicles[0]==3&&s_pendingStart.vehicles[1]==2);
 s_raceStartPending=false;s_raceMode=0;QueueRaceStart();assert(s_pendingStart.count==0);
 //an unanswered tips question holds the start until the question closes
 s_raceStartPending=false;tipsUnasked=true;QueueRaceStart();assert(!s_raceStartPending&&s_raceAfterChoice);tipsUnasked=false;s_raceAfterChoice=false;
}
}

'''
commands=(ROOT/'commands/DrvCommands.cpp').read_text()
sdk=(ROOT/'nvse/CommandTable.h').read_text()
fixture+='\n'+ '\n'.join(line for line in sdk.splitlines() if line.split()[:2] in [['#define','COMMAND_ARGS'],['#define','EXTRACT_ARGS_EX']])+'\n'
fixture+=r"""
namespace Drivables {
struct ParamInfo {};using UInt8=unsigned char;struct Script {};struct ScriptLocals {};
enum {kFormType_BGSListForm=99};
struct BGSListForm:TESForm {std::vector<TESForm*> items;unsigned Count(){return items.size();}TESForm* GetNthForm(unsigned i){return items[i];}};
struct Extractor {
 bool ok=true;unsigned laps=0;TESForm *player=nullptr,*opponents=nullptr;
 bool ExtractArgsEx(ParamInfo*,UInt8*,UInt32*,Script*,ScriptLocals*,unsigned* l,TESForm** p,TESForm** o){*l=laps;*p=player;*o=opponents;return ok;}
} extractor,*s_script=&extractor;
"""+extract(commands,'bool Cmd_DrvStartRace_Execute(')+r"""
void commandTests(){
 Racing::reset();extractor={};double result=-1;
 auto run=[&]{assert(Cmd_DrvStartRace_Execute(nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,&result,nullptr));return result;};
 assert(run()==1&&!Racing::s_queuedStart.count);
 BGSListForm list;list.typeID=kFormType_BGSListForm;list.items={&bases[2],&bases[3]};
 extractor.player=&bases[2];extractor.opponents=&list;extractor.laps=4;
 assert(run()==1&&Racing::s_queuedStart.playerBase==2&&Racing::s_queuedStart.count==2&&Racing::s_queuedStart.laps==4);
 list.items[0]=&bases[1];assert(Racing::s_queuedStart.vehicles[0]==2);
 extractor.ok=false;assert(run()==0);extractor.ok=true;
 list.items.clear();assert(run()==0);list.items.resize(17,&bases[2]);assert(run()==0);
 list.items={nullptr};assert(run()==0);list.items={&bases[2]};list.typeID=0;assert(run()==0);list.typeID=kFormType_BGSListForm;
 bases[2].reference=true;assert(run()==0);bases[2].reference=false;
 profiles[2].livingMount=true;assert(run()==1&&Racing::s_queuedStart.vehicles[0]==2&&Racing::VehicleForBase(2)==Racing::Horses);profiles[2].livingMount=false;
 profiles[2].deckPropulsion=true;assert(run()==0);profiles[2].deckPropulsion=false;
 extractor.player=nullptr;list.items={&bases[1],&bases[2]};assert(run()==1&&Racing::s_queuedStart.vehicles[1]==2);
 s_script=nullptr;assert(run()==0);s_script=&extractor;
}
}
int main(){Drivables::Racing::catchupTests();Drivables::Racing::sprintTests();Drivables::Racing::apiTests();Drivables::Racing::buggyTests();Drivables::ConfigMenu::menuTests();Drivables::commandTests();puts("PASS production command parsing, race snapshots, cancellation, validation, assignments, one-shot settings, cycling grid, old starts, pools and chooser edits");}
"""
with TemporaryDirectory(prefix='cycle-race-') as directory:
    cpp=Path(directory)/'test.cpp';exe=Path(directory)/'test'
    cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-O1','-g','-pthread','-fsanitize=address,undefined',
        '-fno-omit-frame-pointer','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

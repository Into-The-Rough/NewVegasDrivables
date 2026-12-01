"""Queued player travel holds a ride and follows on arrival, a far seat never pulls the rider back,
and horse gates read their arrival side from position, including the Strip's same-world gates."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import DrivingPauseFixture

root = Path(__file__).resolve().parents[1]


def body(name):
    source = (root / name).read_text()
    return '\n'.join(line for line in source.splitlines() if not line.startswith(('#include', '#pragma')))


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <string>
#include <vector>

#include "drivables/Config.h"
#include "audio/PostLoadFade.h"
using UInt8 = unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {};
struct TESForm {unsigned refID=0;bool actor=false;bool IsActor(){return actor;}};
struct TESWorldSpace:TESForm {};
struct TESObjectCELL:TESForm {enum {kState_Attached=6};unsigned char loadingStage=6;};
struct BaseProcess {unsigned processLevel=0;};
struct TESObjectREFR:TESForm {NiVector3 position;TESObjectCELL* parentCell=nullptr;bool has3d=true;NiNode* GetRefNiNode(){static NiNode n;return has3d?&n:nullptr;}};
struct Actor:TESObjectREFR {};
struct PositionRequest {TESWorldSpace* worldSpace=nullptr;TESObjectCELL* cell=nullptr;NiVector3 position;void* callback=nullptr;TESObjectREFR* destRef=nullptr;TESObjectREFR* fastTravelRef=nullptr;};
struct PlayerCharacter:Actor {BaseProcess* baseProcess=nullptr;PositionRequest* posRequest=nullptr;bool third=true;unsigned char raw[0x700]={};bool IsThirdPerson(){return third;}};
struct Menu {unsigned id=0;};
struct InterfaceManager {unsigned currentMode=1,pipBoyMode=0;Menu* activeMenu=nullptr;};
#include "tests/DrivingPausePhysicsFixture.h"
''' + DrivingPauseFixture.world_clock() + r'''
std::vector<std::string> trace;
static std::string Squash(const char* text){std::string out;for(const char* c=text;*c;++c)if(*c!=' '&&*c!='\t'&&*c!='\n'&&*c!='\r')out+=*c;return out;}
static int Count(const char* prefix){int n=0;for(auto&s:trace)if(s.rfind(prefix,0)==0)++n;return n;}
namespace VehicleAudio {void UpdatePaused(float){}}
namespace Drivables {
 namespace NpcEngineAudio {unsigned pauses=0;void Pause(unsigned id,float dt){assert(id&&dt>0);++pauses;}}
 namespace ArenaLoans {bool allowFollow=true;bool MayFollow(unsigned,PlayerCharacter*){return allowFollow;}}
 void Log(const char* f,...){char b[400];va_list a;va_start(a,f);vsnprintf(b,sizeof b,f,a);va_end(a);trace.emplace_back(b);}
 TESObjectREFR vehicle;bool bindExposed=false;std::vector<TESForm*> forms;
 TESForm* LookupForm(unsigned id){for(auto*f:forms)if(f->refID==id)return f;return nullptr;}
 TESObjectREFR* ResolveVehicleRef(unsigned){return &vehicle;}
 void ResetAfterPlayerTravel(TESObjectREFR*,PlayerCharacter*){trace.emplace_back("follow");}
 bool ExposedRiderPosition(Actor*,TESObjectREFR*,NiVector3&){return false;}
 bool SealedRiderPosition(TESObjectREFR*,NiVector3&){return false;}
 namespace MountProxyPair {bool BindVehicle(Actor*,TESObjectREFR*,unsigned){return bindExposed;}}
 namespace SteadyFrame {float RiderLift(){return 0;}}
 namespace DrivingPauseAccess {
  void HoldStill(bool begin,float){
   trace.emplace_back(begin?"hold begin":"hold");
   if(pausePhysics && s_hkBody){auto* body=static_cast<hkpRigidBody*>(s_hkBody);body->motion.linVelocity={};body->motion.angVelocity={};}
  }
  void Becalm(TESObjectREFR*){}
  void TrackTravel(TESObjectREFR*){}
  void BeginTravel(){trace.emplace_back("begin travel");}
  void VehicleMissing(){trace.emplace_back("missing");}
 }
 namespace HorseFalls {void SetRidden(unsigned){}}
 namespace VehicleRadio {void DisarmInput(){}}
 namespace HorseGateTransit {void ObserveTravel(PlayerCharacter*,Actor* horse){trace.emplace_back("horse observe");(void)horse;}}
 namespace HorseFastTravel {void Observe(PlayerCharacter*,bool){}}
 namespace HopperGateTransit {bool active=false;bool Active(){return active;}}
}
'''

tests = r'''
using namespace Drivables;
static PlayerCharacter pc;static BaseProcess process;static TESObjectCELL origin,arrival;static TESWorldSpace mojave;
static InterfaceManager ui;static VehicleAudio::PostLoadFade fade;static PositionRequest request;
static bool Frame(bool ai=false,unsigned vehicle=0x2A95,bool living=false)
{
 RideTravelWatch::Observe(&pc,vehicle,living);
 return DrivingPause::Prepare(0.05f,&pc,&ui,{ai,living,vehicle},fade);
}
static void Travel()
{
 //pip-boy map open, the fast travel request is queued from the menu
 trace.clear();ui.pipBoyMode=1;assert(!Frame());
 request.position={9217,94979,4175};pc.posRequest=&request;assert(!Frame());
 //the pip-boy closes before the engine runs the move, the ride must stay held
 ui.pipBoyMode=0;for(int i=0;i<6;++i)assert(!Frame());
 assert(Count("sim: menu resume")==0&&Count("hold")>=6);
 //an ai ride keeps running through the player's hold
 assert(DrivingPause::Prepare(0.05f,&pc,&ui,{true,false,7},fade));
 //the engine moves the player and clears the request
 pc.posRequest=nullptr;pc.position={9217,94979,4200};pc.parentCell=&arrival;
 arrival.loadingStage=3;
 for(int i=0;i<40&&!Count("follow");++i){assert(!Frame());if(i==20)arrival.loadingStage=6;}
 assert(Count("begin travel")==1&&Count("follow")==1&&Count("sim: player travelled")==1);
 assert(Frame());
}
static void MomentumCases()
{
 auto prepare=[&](unsigned id=0x2A95,bool ai=false,bool living=false){
  return DrivingPause::Prepare(.05f,&pc,&ui,{ai,living,id},fade);
 };
 auto start=[&]{
  DrivingPause::ClearPause();DrivingPause::CancelTravel();
  pc.posRequest=nullptr;pc.parentCell=&origin;pc.position={10,20,30};
  pausePhysics=pauseHull=true;s_hkBody=&pauseBody;
  pauseBody.motion.linVelocity={30,-12,4,0};pauseBody.motion.angVelocity={.2f,-.5f,.8f,0};pauseBody.motion.writes=0;
  ui.currentMode=1;ui.pipBoyMode=1;
 };
 auto close=[&](unsigned id=0x2A95){ui.currentMode=1;ui.pipBoyMode=0;return prepare(id);};
 start();assert(!prepare());
 assert(pauseBody.motion.linVelocity.x==0 && pauseBody.motion.angVelocity.z==0);
 ui.pipBoyMode=2;assert(!prepare());
 ui.currentMode=2;ui.pipBoyMode=3;for(int i=0;i<20;++i)assert(!prepare());
 ui.currentMode=1;ui.pipBoyMode=4;assert(!prepare());ui.pipBoyMode=5;assert(!prepare());
 ui.pipBoyMode=0;assert(prepare(7,true));assert(!pauseBody.motion.writes);
 assert(close());
 assert(pauseBody.motion.linVelocity.x==30 && pauseBody.motion.linVelocity.y==-12 && pauseBody.motion.linVelocity.z==4);
 assert(pauseBody.motion.angVelocity.x==.2f && pauseBody.motion.angVelocity.y==-.5f && pauseBody.motion.angVelocity.z==.8f);
 assert(pauseBody.motion.writes==2);
 pauseBody.motion.linVelocity.x=8;assert(prepare());assert(pauseBody.motion.linVelocity.x==8 && pauseBody.motion.writes==2);
 //instant-open menus still capture before the closing animation holds the hull
 start();ui.currentMode=2;ui.pipBoyMode=3;assert(!prepare());
 ui.currentMode=1;ui.pipBoyMode=4;assert(!prepare());assert(close());assert(pauseBody.motion.linVelocity.x==30);
 for(int reason=0;reason<9;++reason){
  start();assert(!prepare());
  switch(reason){
   case 0:s_hkBody=&replacementBody;break;
   case 1:++pauseWorld;break;
   case 2:DrivingPause::ClearPause();break;
   case 3:DrivingPause::CancelTravel();break;
   case 4:DrivingPause::HoldForTravel(true);DrivingPause::HoldForTravel(false);break;
   case 5:pc.parentCell=&arrival;break;
   case 6:s_hkBody=nullptr;break;
   case 7:pausePhysics=false;break;
   case 8:break;
  }
  close(reason==8?0x999:0x2A95);
  assert(!pauseBody.motion.writes && !replacementBody.motion.writes);
 }
 //ordinary menus, horses, legacy bodies and invalid velocities never acquire a snapshot
 for(int reason=0;reason<5;++reason){
  start();
  if(reason==0){ui.pipBoyMode=0;ui.currentMode=2;}
  if(reason==1)pauseHull=false;
  if(reason==3)pauseBody.motion.linVelocity.x=NAN;
  if(reason==4)pauseBody.motion.angVelocity.z=INFINITY;
  assert(!prepare(0x2A95,false,reason==2));close();assert(!pauseBody.motion.writes);
 }
 start();assert(!prepare());DrivingPause::FollowRider(&pc,vehicle.position);close();assert(!pauseBody.motion.writes);
 DrivingPause::ClearPause();DrivingPause::CancelTravel();pausePhysics=false;s_hkBody=&pauseBody;
 puts("pip-boy momentum: linear/angular preservation, one-shot resume, AI isolation, all native phases, travel/load/body/ride invalidation PASS");
}
int main()
{
 pc.refID=0x14;pc.baseProcess=&process;origin.refID=0x10;arrival.refID=0x20;pc.parentCell=&origin;
 MomentumCases();
 pc.position={-37363,106431,4365};ui.currentMode=1;Menu menu;ui.activeMenu=&menu;
 ui.currentMode=2;assert(!Frame(true));assert(NpcEngineAudio::pauses==1);ui.currentMode=1;
 Travel();
 //an arena loan ends the ride at arrival without moving its hull out of the arena
 ArenaLoans::allowFollow=false;trace.clear();DrivingPause::FollowRider(&pc,vehicle.position);
 for(int i=0;i<20&&!Count("missing");++i)Frame();
 assert(Count("missing")==1&&!Count("follow"));ArenaLoans::allowFollow=true;
 //a request that leaves the player in place releases the hold without a follow
 trace.clear();pc.posRequest=&request;assert(!Frame());pc.posRequest=nullptr;assert(Frame());
 assert(Count("sim: menu resume")==1&&!Count("follow")&&!Count("begin travel"));
 //a hopper gate owns its request, a horse keeps its own transit, no ride clears the hold
 HopperGateTransit::active=true;pc.posRequest=&request;trace.clear();assert(Frame());HopperGateTransit::active=false;
 Actor horse;horse.refID=0x29F3;horse.actor=true;forms.push_back(&horse);
 trace.clear();assert(Frame(false,0x29F3,true)&&Count("horse observe")==1&&!Count("travel:"));
 auto prepare=[&]{return DrivingPause::Prepare(0.05f,&pc,&ui,{false,false,0x2A95},fade);};
 trace.clear();assert(!Frame());RideTravelWatch::Observe(&pc,0,false);assert(prepare());
 //a script's moveto leaves the ride behind: no hold, no follow, a horse the same, a door or the map never
 TESObjectREFR marker;marker.refID=0x15A2B1;PositionRequest summons;summons.destRef=&marker;summons.cell=&arrival;
 pc.posRequest=&summons;trace.clear();
 assert(RideTravelWatch::Observe(&pc,0x2A95,false)&&Count("travel: a script moves")==1&&prepare());
 assert(RideTravelWatch::Observe(&pc,0x29F3,true)&&!Count("horse observe"));
 assert(!RideTravelWatch::Observe(&pc,0,false));
 HopperGateTransit::active=true;assert(!RideTravelWatch::Observe(&pc,0x2A95,false));HopperGateTransit::active=false;
 summons.callback=&summons;assert(!RideTravelWatch::Observe(&pc,0x2A95,false));summons.callback=nullptr;
 summons.fastTravelRef=&marker;assert(!RideTravelWatch::Observe(&pc,0x2A95,false));summons.fastTravelRef=nullptr;
 RideTravelWatch::Observe(&pc,0,false);pc.posRequest=&request;
 //ride end cancels a pending hold
 assert(!Frame());DrivingPause::ClearPause();DrivingPause::CancelTravel();assert(prepare());pc.posRequest=nullptr;

 //seat backstop
 Config cfg;cfg.bicycle=true;cfg.seatFwdOffset=0;cfg.seatZOffset=100;cfg.seat1stFwd=0;cfg.seat1stZ=90;
 DrivingSeat::State seat;bool (*physics)()=[]{return false;};
 vehicle.position={0,0,0};pc.position={0,0,0};
 auto place=[&](float heading=0){return DrivingSeat::Place(seat,&pc,&vehicle,cfg,{heading,false,0,physics});};
 auto p=place();assert(!p.riderMoved&&seat.hasSeated&&p.position.z==100);pc.position=p.position;
 //a fast hull carries the rider whatever the jump, the rider has not left his seat
 vehicle.position={3000,0,0};p=place();assert(!p.riderMoved);pc.position=p.position;
 //the engine moved the rider, the seat behind him is refused and kept
 pc.position={60000,0,0};p=place();assert(p.riderMoved&&seat.seated.x==3000);
 p=place();assert(p.riderMoved);
 trace.clear();DrivingPause::FollowRider(&pc,p.position);DrivingPause::FollowRider(&pc,p.position);
 assert(Count("begin travel")==1&&Count("sim: rider at")==1);
 for(int i=0;i<20&&!Count("follow");++i)Frame();
 assert(Count("follow")==1);
 //the follow brought the hull under the rider
 vehicle.position={60000,0,0};p=place();assert(!p.riderMoved&&seat.seated.x==60000);
 //the engine leaves the rider high above a floor below zero, the follow lands the hull on it: with the old seat
 //remembered he reads as moved again and the follow never ends, with the seat forgotten he is put on it
 seat=DrivingSeat::State();vehicle.position={0,0,0};pc.position={0,0,100};p=place();assert(!p.riderMoved);
 vehicle.position={60000,0,-1820};pc.position={60000,0,0};p=place();assert(p.riderMoved);p=place();assert(p.riderMoved);
 seat=DrivingSeat::State();p=place();assert(!p.riderMoved&&p.position.z==-1720&&seat.hasSeated);
 pc.position=p.position;p=place();assert(!p.riderMoved);
 {
  std::string recovery=Squash(R"SRC(__RECOVERY__)SRC");
  size_t follow=recovery.find("voidResetAfterPlayerTravel(TESObjectREFR*veh,PlayerCharacter*pc){");
  assert(follow!=std::string::npos&&recovery.find("s_cur->riderSeat=DrivingSeat::State();",follow)!=std::string::npos);
 }
 //a rider who walked up to a far vehicle starts a ride with no seat memory
 seat=DrivingSeat::State();vehicle.position={0,0,0};p=place();assert(!p.riderMoved);
 //nan positions never trigger the follow
 pc.position.x=NAN;p=place();assert(!p.riderMoved);

 //horse gate sides, VStripDoorMiddle1 0016A14D -> VStripDoorNorth 0016A14E share TheStripWorldNew 0013B308
 using namespace HorseGateTransitPolicy;
 const unsigned strip=0x13B308,freeside=0x10C3D7;
 NiVector3 middleLanding={-233.13f,4417.84f,1023.87f},northLanding={-208,5416,1024};
 NiVector3 northSide={-120,5600,1030},atDoor={-40,5300,1010};
 assert(Locate(northSide,strip,northSide,strip,middleLanding,strip)==Side::Source);
 //pressed at the door itself, both ranges cover the rider, the nearer end wins
 assert(DistanceSquared(atDoor,middleLanding)<kArrivalRange*kArrivalRange);
 assert(Locate(atDoor,strip,atDoor,strip,middleLanding,strip)==Side::Source);
 assert(Locate(middleLanding,strip,atDoor,strip,middleLanding,strip)==Side::Destination);
 NiVector3 landed={-233,4258,1030};
 assert(Locate(landed,strip,northSide,strip,middleLanding,strip)==Side::Destination);
 NiVector3 southSide={-60,4400,1012};
 assert(Locate(northLanding,strip,southSide,strip,northLanding,strip)==Side::Destination);
 assert(Locate(southSide,strip,southSide,strip,northLanding,strip)==Side::Source);
 //a world change at matching coordinates is still an arrival, another world is not
 assert(Locate(northSide,strip,northSide,freeside,northSide,strip)==Side::Destination);
 assert(Locate(northSide,0x999,northSide,freeside,northSide,strip)==Side::Elsewhere);
 assert(Locate(NiVector3{50000,0,0},strip,northSide,strip,middleLanding,strip)==Side::Elsewhere);
 assert(Locate(NiVector3{NAN,0,0},strip,northSide,strip,middleLanding,strip)==Side::Elsewhere);
 assert(Locate(northSide,0,northSide,0,middleLanding,0)==Side::Elsewhere);
 puts("ride travel: queued travel hold, follow on arrival, scripted move leaves the ride, seat backstop, floor follow seats the rider, strip gate sides PASS");
}
'''

code = fixture
code += body('drivables/HorseGateTransitPolicy.h') + '\n'
code += body('drivables/DrivingSeat.h') + '\n' + body('drivables/DrivingSeat.cpp') + '\n'
code += body('drivables/DrivingPause.h') + '\n' + DrivingPauseFixture.pause_source() + '\n'
code += body('drivables/RideTravelWatch.h') + '\n' + body('drivables/RideTravelWatch.cpp') + '\n'
code += tests.replace('__RECOVERY__', (root / 'drivables/VehicleRecovery.cpp').read_text())
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'travel.cpp'
    cpp.write_text(code)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        exe = Path(folder) / 'travel'
        subprocess.run(['g++', '-std=c++17', *flags,
                        '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

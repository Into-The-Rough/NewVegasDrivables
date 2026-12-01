"""Replay the production handover of a horse an npc is riding: the activation gate takes the
restrained horse, the request becomes the ride's end reason inside the ai living-mount frame,
the rider steps off and the player mounts once the step off completes. Companion horses keep
their rider, a race keeps its rides, and the request never outlives the ride it was made on."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
import RideStopFixture

root = Path(__file__).resolve().parents[1]
core = (root / 'Drivables.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


available = block(core, 'static bool LivingMountAvailable(Actor* mount)')
start_state = block(core, 'static bool LivingMountStartStateSupported(Actor* mount)')
takeable = block(core, 'static bool LivingMountTakeable(Actor* mount)')
hands_over = block(core, 'bool AiRideHandsOver(UInt32 vehicleID)')
defer = block(core, 'bool DeferAiHandover(TESObjectREFR* veh, const Config* mountConfig)')
hand = block(core, 'static void HandRideToPlayer(UInt32 vehicleID, UInt32 robbedRiderID)')
stop = block(core, 'static void StopAiRide(bool careen = false)')
claim = block(core, 'static bool ClaimAiHandover()')
consume = block(core, 'static bool ConsumeAiEndReason(bool canStepOff)')
can_step_off = block(core, 'static bool AiRideCanStepOff(VehicleSessionState* bank, bool pullingUp)\n\t{')
seat_hold = block(core, 'static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)\n\t{')
drive = block(core, 'static DriveActions AiDriveActions(TESObjectREFR* veh, float dt)')
update = block(core, 'static void UpdateAiLivingMount(')
start = update.index('\t\tUInt32 index = IsAiBank(s_cur)')
end = update.rindex('\n\t\tif (s_cur->rideSource == kRide_Companion)', start, update.index('s_actions.boost', start))
dispatch = update[start:end]
complete = re.search(r'constexpr UInt8 kAiDismountComplete = [^;]+;', core)[0]

#every gate the player reaches a ridden horse through takes it by the same rule
hook = core[core.index('else if (IsLivingMountActor(target)) {'):]
hook = hook[:hook.index('else if (IsRegisteredVehicleActor(target)) {')]
assert hook.count('LivingMountTakeable(mount)') == 1 and 'LivingMountAvailable(mount) && !tethered' not in hook
assert hook.index('LivingMountTakeable(mount)') < hook.index('BeginMount(mount)')
#a second activation while the rider steps off for the player opens no second theft prompt
assert hook.index('if (RideClaims::HandoverPending(mount->refID)) return 1;') < hook.index('HorseOwnership::RequestMount(mount)')
approved = core[core.index('if (UInt32 approved = HorseOwnership::TakeApprovedMount())'):]
approved = approved[:approved.index('float dt = TimeGlobal::Get()->secondsPassed;')]
assert approved.count('LivingMountTakeable(mount)') == 2 and 'LivingMountAvailable' not in approved
assert '!VehicleInteractionAccess::AiRideHandsOver(mount->refID)' in approved
wheel = block(core, 'bool BeginHorseCommandMount(UInt32 refID)')
assert 'LivingMountTakeable(horse)' in wheel and '!VehicleInteractionAccess::AiRideHandsOver(refID)' in wheel
#the ride owns its request: cleared before the living-mount teardown returns and at every ai start
stop_driving = block(core, 'static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,')
assert stop_driving.index('s_aiHandoverMountID = 0;') < stop_driving.index('if (s_cfg.livingMount) {')
assert core.count('s_aiEndReason = nullptr;\n\t\ts_aiHandoverMountID = 0;\n\t\ts_cur->aiHandoverRob = false;') == 2
#cars and horses consume the request through the same claim and stop
car = core[core.index('\t\t\tif (s_aiHandoverMountID) {'):]
car = car[:car.index('\t\t\t}') + 4]
assert 'ClaimAiHandover()' in car and 'StopAiRide(' in car and 'BeginMount' not in car
assert core.count('BeginMount(ride);') == 1 and 'StopDriving' not in consume

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "drivables/AiRideEnd.h"
#include "drivables/RideStop.h"
#include <cstdint>
using UInt32=unsigned; using UInt8=unsigned char;
namespace Drivables {
constexpr unsigned kMaxAiSessions=8;
constexpr unsigned kFormType_TESObjectREFR=0x3A;
enum { kRide_Hotkey=0, kRide_Script=1, kRide_Traffic=2, kRide_Race=3, kRide_Companion=4, kRide_Traveller=5 };
enum { kNav_Route=0, kNav_Wander=1, kNav_Destination=2, kNav_Hold=3 };
enum { kEnd_Arrived=0, kEnd_Aborted, kEnd_Stopped, kEnd_DriverLost, kEnd_Wrecked, kEnd_Handover,
	kEnd_WorldReset, kEnd_Robbed };
namespace AiSteering { enum Phase { kDriving, kDone, kAborted }; struct PursuitState { Phase phase=kDriving; }; }
namespace HuntRouting { struct Haul {}; struct Sight {}; }
namespace WanderSteer { enum Phase { kDriving, kDone, kAborted }; struct State { Phase phase=kDriving; unsigned rng=0; }; }
struct Vec { float x=0,y=0,z=0; };
struct TESForm { unsigned typeID=0; bool actor=true; bool IsActor() const { return actor; } };
struct TESObjectREFR : TESForm { unsigned refID=0; void* parentCell=(void*)1; Vec position; };
struct Actor : TESObjectREFR {
	static constexpr unsigned kLifeState_Alive=0, kLifeState_Restrained=4;
	unsigned lifeState=kLifeState_Alive; bool dead=false, knocked=false; Vec rotation; @CONFIDENCE@
	bool GetDead() const { return dead; } bool GetHasKnockedState() const { return knocked; }
};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); };
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){ return &player; }
Actor horse, rider;
bool riderAlive=true, inWater=false;
struct Npc { unsigned id=0x30; Actor* Resolve() const { return riderAlive ? &rider : nullptr; } Actor* OwnedActor() const { return Resolve(); } unsigned RefID() const { return id; } };
struct Config { bool livingMount=true, havokDrive=false; float topSpeed=700; @CONFIG@ };
struct { float aiAirSpeedScale=1, aiCruise=10, aiAirLeash=3000, chaseLeash=3000; bool horseGaitLadder=true; } s_cfgGlobal;
struct Navigation { struct { AiSteering::Phase phase=AiSteering::kDriving; } route; WanderSteer::State wander;
	bool holdAtDestination=false; unsigned mode=kNav_Wander; unsigned leaderID=0, chaseTargetID=0; float leashOverride=0; HuntRouting::Haul haul; HuntRouting::Sight sight; AiSteering::PursuitState pursuit; };
struct DriveActions { bool analogueSteer=false; float brake=0, throttle=0, steer=0, handbrake=0; };
namespace CompanionMountCatchup { struct State {}; bool Update(State&, const Config&, unsigned, Actor*, Actor*, bool, float){ return false; } }
namespace RideContinuation { struct Token {}; Token Capture(Actor* = nullptr){ return {}; } bool Current(const Token&){ return true; } }
struct VehicleSessionState {
	bool driving=true; unsigned vehRefID=0x20; Config cfg; Npc aiNpc;
	unsigned rideSource=kRide_Traffic; unsigned char rideEndReason=kEnd_Stopped;
	@BANK@ const char* aiEndReason=nullptr;
	UInt32 aiHandoverMountID=0; bool aiHandoverRob=false; bool aiMountRight=false; bool lent=false;
	Navigation navigation; CompanionMountCatchup::State companionCatchup;
	struct { bool enabled=true; } intent;
	struct { float speed=0, fvWX=0, fvWY=0; } planarMotion;
};
VehicleSessionState s_aiSessions[kMaxAiSessions];
VehicleSessionState s_playerSession;
VehicleSessionState* s_cur=&s_aiSessions[0];
struct BankScope { VehicleSessionState* prev; explicit BankScope(VehicleSessionState* b):prev(s_cur){ s_cur=b; } ~BankScope(){ s_cur=prev; } };
#define s_aiEndReason (s_cur->aiEndReason)
#define s_vehRefID (s_cur->vehRefID)
#define s_aiNpc (s_cur->aiNpc)
#define s_cfg (s_cur->cfg)
#define s_aiHandoverMountID (s_cur->aiHandoverMountID)
DriveActions s_actions;
float s_heading=0;
float s_fLastX=0,s_fLastY=0,s_fLastZ=0,s_trueHorizMS=0,s_trueVzMS=0,s_trueWX=0,s_trueWY=0;
bool IsAiBank(VehicleSessionState* b){ return b>=s_aiSessions && b<s_aiSessions+kMaxAiSessions; }
VehicleSessionState* SessionForVehicle(unsigned id){ return id==0x20 && s_aiSessions[0].driving ? &s_aiSessions[0] : nullptr; }
TESForm* LookupForm(unsigned id){ return id==0x20 ? &horse : nullptr; }
bool ActorInWater(Actor* a){ return a==&horse && inWater; }
namespace HorseFalls { bool Holds(unsigned){ return false; } }
namespace HorseMount {
 bool seated=true, climbing=false, stepping=false;
 unsigned requests=0;
 bool AiActive(unsigned){ return seated; }
 bool AiReady(unsigned, Actor*, Actor*){ return seated; }
 bool AiMountClipActive(unsigned){ return climbing; }
 bool AiDismountClipActive(unsigned){ return stepping; }
 bool AiActionActive(unsigned){ return false; }
 bool side=false; float AiBeginDismountClip(unsigned, bool right){ side=right; ++requests; stepping=true; return 1.73f; }
}
namespace RiderBrain { unsigned parked=0; void NoteParked(unsigned,unsigned){ ++parked; } }
namespace HorseTakeover { bool Request(TESObjectREFR*, unsigned){ return false; } }
namespace Racing { bool raceOwned=false; bool MayUse(unsigned, unsigned){ return !raceOwned; } }
const char* navReason=nullptr; WanderSteer::Phase navPhase=WanderSteer::kDriving;
unsigned stops=0, mounts=0, robs=0; unsigned char endedWith=255; const char* corner=nullptr;
bool mountedInPlayerBank=false, handoverAtStop=false; unsigned stepsAtMount=0;
TESObjectREFR* ResolveVehicleRef(){ return s_cur->vehRefID==0x20 ? &horse : nullptr; }
namespace AiRideEnd { Claimant playerClaim; Claimant ReadClaimant(unsigned long id){ assert(id==0x20); return playerClaim; }
 bool playerOnRight=false, measurable=true;
 void HoldMountRestrained(Actor* m){ m->lifeState=Actor::kLifeState_Restrained; }
 bool HandoverStepOffRight(TESObjectREFR* m, const Config&, bool climbed){ assert(m==&horse); return measurable ? StepOffRight(climbed, true, playerOnRight) : climbed; } }
void Log(const char*,...){}
void ClearMountHeadTrack(Actor*){}
void PlayerMessage(const char*){}
namespace PlayerSeat { unsigned carried=0; unsigned Vehicle(){ return carried; } }
enum { kVev_Arrive=5 };
unsigned arrivals=0; void QueueVehicleEvent(unsigned, unsigned, unsigned char kind){ if(kind==kVev_Arrive) ++arrivals; }
void CornerMessage(const char* m){ corner=m; }
bool RobbableProfile(const Config& c){ return !c.livingMount; }
void AiBrainFrame(Actor*,float){}
bool IsVtolAircraft(const Config& c){ return c.vtol; }
bool AiVehicleAlive(TESObjectREFR* r){ return r==&horse && !horse.dead; }
void RobRider(unsigned, TESObjectREFR*){ ++robs; }
void BeginMount(TESObjectREFR* r, bool=false, bool=false){
 assert(r==&horse); ++mounts; mountedInPlayerBank=s_cur==&s_playerSession; stepsAtMount=HorseMount::requests;
 assert(!s_aiSessions[0].driving);
}
namespace RideNavigation {
 struct Ride { unsigned source, stage, index; };
 struct Kinematics { float heading, speed, measured; };
 struct Tuning { float cruise, leash; bool gaitLadder; };
 DriveActions Controls(Navigation&, TESObjectREFR*, const Config&, Ride, Kinematics, Tuning,
  const char*& end, float){
  if(navReason){ end=navReason; s_cur->navigation.wander.phase=navPhase; }
  return {};
 }
}
namespace AirChase { bool HaulBack(TESObjectREFR*, Navigation&, float, const char*&){ return false; } }
namespace RideNavigationAccess { struct Drive { bool grounded[4]={true,true,true,true}; }; Drive ReadDrive(){ return {}; } }
namespace HuntRouting {
 bool GroundHunter(const Config&){ return false; }
 bool HaulBack(Haul&,TESObjectREFR*,unsigned,float,const bool*,float){ return false; }
}
namespace AiUnstick { void Frame(TESObjectREFR*, const Config&, unsigned, Navigation&, const DriveActions&, float, const char*&, bool){} }

//mirrors the head of the production teardown, checked above to clear before the living-mount return
bool careened=false;
void StopDriving(bool place, bool=false, bool=false, bool careen=false){
 assert(!place && s_cur->driving);
 careened=careen;
 handoverAtStop=s_cur->aiHandoverMountID!=0;
 s_cur->aiHandoverMountID=0; s_cur->aiHandoverRob=false;
 ++stops; endedWith=s_cur->rideEndReason; s_cur->driving=false;
 horse.lifeState=Actor::kLifeState_Alive;
}
'''

tests = r'''
using namespace Drivables;
void Reset(){
 s_aiSessions[0]=VehicleSessionState(); s_playerSession=VehicleSessionState(); s_playerSession.driving=false;
 s_cur=&s_aiSessions[0];
 horse=Drivables::Actor(); horse.refID=0x20; horse.lifeState=Drivables::Actor::kLifeState_Restrained; rider=Drivables::Actor();
 riderAlive=true; inWater=false; Racing::raceOwned=false;
 AiRideEnd::playerClaim={ true, true, false, false, true, 150.0f };
 AiRideEnd::playerOnRight=false; AiRideEnd::measurable=true; HorseMount::side=false;
 HorseMount::seated=true; HorseMount::climbing=HorseMount::stepping=false; HorseMount::requests=0;
 RiderBrain::parked=0; navReason=nullptr; navPhase=WanderSteer::kDriving;
 stops=mounts=robs=stepsAtMount=0; endedWith=255; corner=nullptr; mountedInPlayerBank=handoverAtStop=careened=false;
}
void Run(unsigned frames, unsigned clipFrames=40){
 for(unsigned f=0; f<frames && s_aiSessions[0].driving; ++f){
  BankScope bank(&s_aiSessions[0]);
  if(HorseMount::stepping && f>=clipFrames) HorseMount::stepping=false;
  s_cur->planarMotion.speed*=0.8f;
  Frame(&horse, 1.0f/60.0f);
 }
}
bool Activate(){
 BankScope player(&s_playerSession);
 return VehicleInteractionAccess::DeferAiHandover(&horse, &s_aiSessions[0].cfg);
}
int main(){
 //the ride restrains its horse every frame, the activation gate still takes it from an npc
 Reset();
 assert(!LivingMountAvailable(&horse) && LivingMountTakeable(&horse));
 s_aiSessions[0].rideSource=kRide_Companion; assert(!LivingMountTakeable(&horse));
 s_aiSessions[0].rideSource=kRide_Race; assert(!LivingMountTakeable(&horse));
 Reset(); s_aiSessions[0].driving=false; assert(!LivingMountTakeable(&horse));
 Reset(); s_aiSessions[0].aiNpc.id=0; assert(!LivingMountTakeable(&horse));
 Reset(); horse.knocked=true; assert(!LivingMountTakeable(&horse));
 Reset(); horse.lifeState=Drivables::Actor::kLifeState_Alive; s_aiSessions[0].driving=false; assert(LivingMountTakeable(&horse));

 //the rider steps off with the clip, the player mounts once it completes
 Reset(); s_aiSessions[0].planarMotion.speed=300;
 assert(Activate() && corner && !strcmp(corner, "The rider dismounts."));
 assert(s_aiSessions[0].aiHandoverMountID==0x20 && !s_aiSessions[0].aiHandoverRob && mounts==0);
 Run(40);
 assert(s_aiSessions[0].driving && s_aiSessions[0].aiDismountStage && HorseMount::requests==1 && mounts==0);
 Run(600);
 assert(stops==1 && handoverAtStop && endedWith==kEnd_Handover && mounts==1 && mountedInPlayerBank);
 assert(stepsAtMount==1 && robs==0 && RiderBrain::parked==0 && s_aiSessions[0].aiHandoverMountID==0);

 //the rider steps off on the side the player does not mount from, the clip and the release read one flag,
 //the side follows the player round the horse until the clip starts
 for(int climbed=0; climbed<2; ++climbed) for(int onRight=0; onRight<2; ++onRight){
  Reset(); s_aiSessions[0].aiMountRight=climbed; AiRideEnd::playerOnRight=!onRight;
  s_aiSessions[0].planarMotion.speed=300; assert(Activate());
  Run(5); AiRideEnd::playerOnRight=onRight;
  Run(40);
  assert(HorseMount::requests==1 && HorseMount::side==!onRight && s_aiSessions[0].aiMountRight==!onRight);
  AiRideEnd::playerOnRight=!onRight; Run(600);
  assert(mounts==1 && HorseMount::side==!onRight);
 }
 //a package step off keeps the side the rider climbed on
 Reset(); s_aiSessions[0].aiMountRight=true; AiRideEnd::playerOnRight=true; s_aiSessions[0].aiDismountStage=1; Run(600);
 assert(HorseMount::requests==1 && HorseMount::side && mounts==0);
 //unmeasurable sides keep the climb side
 Reset(); s_aiSessions[0].aiMountRight=true; AiRideEnd::measurable=false; assert(Activate()); Run(600);
 assert(HorseMount::side && mounts==1);

 //a rider who cannot step off is released at once and the player mounts the same frame
 Reset(); HorseMount::climbing=true; assert(Activate());
 Run(1);
 assert(stops==1 && endedWith==kEnd_Handover && mounts==1 && HorseMount::requests==0);
 Reset(); inWater=true; assert(Activate());
 Run(1);
 assert(stops==1 && mounts==1 && HorseMount::requests==0);

 //an arrival the package would hold at never swallows the handover
 Reset(); s_aiSessions[0].navigation.holdAtDestination=true;
 navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone; assert(Activate());
 Run(600);
 assert(stops==1 && endedWith==kEnd_Handover && mounts==1 && s_aiSessions[0].navigation.mode!=kNav_Hold);

 //a step off already under way for the package hands the horse over when it lands
 Reset(); s_aiSessions[0].aiDismountStage=1; Run(10); assert(Activate());
 Run(600);
 assert(stops==1 && endedWith==kEnd_Handover && mounts==1 && RiderBrain::parked==0 && HorseMount::requests==1);

 //a race keeps its riders, the request is dropped and the ride goes on
 Reset(); assert(Activate()); Racing::raceOwned=true;
 Run(30);
 assert(stops==0 && mounts==0 && s_aiSessions[0].driving && s_aiSessions[0].aiHandoverMountID==0);

 //a lost driver's ride ends with that reason, stopped rather than careening, and the player mounts it
 Reset(); assert(Activate()); riderAlive=false; s_aiSessions[0].rideEndReason=kEnd_DriverLost;
 s_aiSessions[0].aiEndReason="driver lost";
 Run(1);
 assert(stops==1 && endedWith==kEnd_DriverLost && mounts==1 && !careened);
 //with nobody claiming it a lost driver's ride careens on
 Reset(); riderAlive=false; s_aiSessions[0].rideEndReason=kEnd_DriverLost;
 s_aiSessions[0].aiEndReason="driver lost";
 Run(1);
 assert(stops==1 && mounts==0 && careened);

 //the handover is checked when it fires: a player who drove off, started mounting another ride,
 //died, left the worldspace or walked out of reach is not mounted, the horse is left standing
 for(int lapse=0; lapse<5; ++lapse){
  Reset(); assert(Activate());
  Run(40);
  AiRideEnd::Claimant& p=AiRideEnd::playerClaim;
  if(lapse==0) p.riding=true; else if(lapse==1) p.mounting=true; else if(lapse==2) p.alive=false;
  else if(lapse==3) p.sameSpace=false; else p.distance=AiRideEnd::kHandoverReach+1;
  Run(600);
  assert(stops==1 && handoverAtStop && endedWith==kEnd_Handover && mounts==0 && robs==0 && !careened);
  assert(HorseMount::requests==1 && !s_aiSessions[0].driving);
 }
 //a lapsed claim on a lost driver's ride leaves it careening as if nobody had asked
 Reset(); assert(Activate()); riderAlive=false; s_aiSessions[0].rideEndReason=kEnd_DriverLost;
 s_aiSessions[0].aiEndReason="driver lost"; AiRideEnd::playerClaim.riding=true;
 Run(1);
 assert(stops==1 && mounts==0 && careened);

 //a companion keeps its temporary horse: no request, no message, nothing to go stale
 Reset(); s_aiSessions[0].rideSource=kRide_Companion;
 assert(Activate() && !corner && s_aiSessions[0].aiHandoverMountID==0);
 Run(120);
 assert(stops==0 && mounts==0);

 //the teardown drops a request, nothing reaches the bank's next ride
 Reset(); assert(Activate()); { BankScope bank(&s_aiSessions[0]); StopDriving(false); }
 assert(s_aiSessions[0].aiHandoverMountID==0 && !s_aiSessions[0].aiHandoverRob);
 std::puts("horse handover: restrained npc horse taken, step off then mount, step off side away from the player, immediate release, hold, package step off, race, lost driver stopped for the player, lapsed claims, companion and teardown passed");
}
'''

with TemporaryDirectory(prefix="horse-handover-") as directory:
    path = Path(directory)
    stubbed = fixture.replace('@BANK@', RideStopFixture.BANK).replace('@CONFIG@', RideStopFixture.CONFIG)
    stubbed = stubbed.replace('@CONFIDENCE@', RideStopFixture.CONFIDENCE)
    code = stubbed + RideStopFixture.SHIMS + RideStopFixture.runtime() + '\n' + complete + '\n' + available + '\n' + start_state + '\n'
    code += 'namespace VehicleInteractionAccess {\n' + hands_over + '\n}\n' + takeable + '\n'
    code += drive + '\n' + can_step_off + '\n' + hand + '\n' + stop + '\n' + claim + '\n'
    code += consume + '\n' + seat_hold + '\n'
    code += 'void Frame(Actor* mount,float dt){\n' + dispatch + '\n}\n'
    code += 'namespace VehicleInteractionAccess {\n' + defer + '\n}\n}\n' + tests
    (path / 'test.cpp').write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', *flags,
                        '-I', str(root), str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
print('PASS horse handover replay')

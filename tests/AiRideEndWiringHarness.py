"""Replay the AI living-mount frame against every navigation end reason."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
import RideStopFixture

root = Path(__file__).resolve().parents[1]
source = (root / 'Drivables.cpp').read_text()
traffic = (root / 'drivables' / 'Traffic.cpp').read_text()


def block(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


can_step_off = block(source, 'static bool AiRideCanStepOff(VehicleSessionState* bank, bool pullingUp)\n\t{')
drive = block(source, 'static DriveActions AiDriveActions(TESObjectREFR* veh, float dt)')
consume = block(source, 'static bool ConsumeAiEndReason(bool canStepOff)')
stop_ride = block(source, 'static void StopAiRide(bool careen = false)')
hold = block(source, 'static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)\n\t{')
request = block(source, 'bool RequestRideDismount(UInt32 vehRefID, RideStop::Reason reason)')
update = block(source, 'static void UpdateAiLivingMount(')
start = update.index('\t\tif (ActorInWater(mount)) s_aiEndReason = "submerged";')
end = update.index('\t\t//a race rider', start)
prologue = re.search(r'Actor\* npc = [^;]+;', update)[0] + '\n' + re.search(r'const bool native = [^;]+;', update)[0]
dispatch = prologue + '\n' + update[start:end]
complete = re.search(r'constexpr UInt8 kAiDismountComplete = [^;]+;', source)[0]

#every ai ride shares the consumer and the capability rule
assert source.count('ConsumeAiEndReason(AiRideCanStepOff(s_cur, s_cur->aiDismountStage != 0))') == 2
assert 'if (s_aiDriving && ConsumeAiEndReason(AiRideCanStepOff(s_cur, s_cur->aiDismountStage != 0))) return false;' in source
release = block(source, 'static void AiNpcEnd(bool restoreWeapon)')
assert 'AiRideEnd::Place(' in release and '360' not in release
combat = traffic[traffic.index('if ((combat || leaves) && !car.stopRequested)'):]
combat = combat[:combat.index('continue;')]
assert 'RequestRideDismount(car.vehID, RideStop::Reason::Urgent)' in combat and 'StopRideByVehicle' not in combat
hit = block(source, 'void OnHitEvent(void* parameters)')
assert hit.index('TrafficEvents::QueueHit(victim->refID)') < hit.index('IsLivingMountActor(victim)')
assert 'AiRideEnd::LendMountLifeStateForSave()' in block(source, 'void OnSaveGame()')

#a seat body leaves however its driver went: the lost branch and the ride end share one release
seat = re.sub(r'\s+', '', (root / 'drivables' / 'SeatBodyRelease.cpp').read_text())
squash = lambda text: re.sub(r'\s+', '', text)
frame = squash(block(source, 'static void AiNpcSeatFrame(TESObjectREFR* veh, float dt)'))
lost = frame[:frame.index('boolprotect=')]
assert lost.index('if(SaveLoadWindowOpen())return;') < lost.index('ReleaseSeatBody(owned,veh,!owned||!owned->GetDead());') \
    < lost.index('s_aiEndReason=disabled?'), 'the corpse waits out the save window, then the seat lets go before the ride ends'
for gone in ('StopSeatedRider(', 'MountProxyPair::Unbind', 'SealedCab::Unseal', 's_aiNpc.Reset()'):
    assert gone not in lost, gone
assert 'ReleaseSealedBody' not in source
end = squash(release)
early = end[:end.index('autocontinuation=')]
assert 'if(!s_aiNpc.Resolve()){' in early and 'ReleaseSeatBody(owned,ResolveVehicleRef(),!owned||!owned->GetDead());' in early
assert early.index('ReleaseSeatBody(') < early.index('HorseTakeover::Released(horseID,riderID);')
for anim in ('StopSeatedRider(', 'DeckAnim::End', 'CycleAnim::End', 'StopBicycleRider(', 'TeleportActor'):
    assert anim not in early, anim
main = squash(source)
assert main.index('AiRiderThrow::Flush();') < main.index('SeatBodyRelease::Update(dt);') \
    < main.index('performance.Next(HordePerformance::UpdatePhase::PlayerDriving);'), 'the watch runs after every bank, outside any bank scope'
assert 'SeatBodyRelease::Clear();' in squash(source[source.index('MountProxyPair::Reset();'):])
body = seat[seat.index('voidReleaseSeatBody(Actor*body,TESObjectREFR*veh,boolalive)'):]
order = ['BicycleFall::Capture(body,body->GetRefNiNode(),hull,pose)', 'SealedCab::Unseal(id,body,reason);',
         'StopSeatedRiderBody(body);', 'StopBicycleRider(AiRider(index),body,false);', 'SetAiRiderActive(index,false);',
         'posed=BicycleFall::Restore(body,pose);', 'BicycleFall::InheritMotion(body,pose)', 'root->SetHidden(false);',
         '*(float*)(cc+kGravityOffset)=1.0f;', 's_aiNpc.Reset();']
at = [body.index(step) for step in order]
assert at == sorted(at), 'capture, unseal, scene-graph stop, pose bake, inherited motion, plugin state, then the bank lets go'
for unsafe in ('PushActorAway', 'TeleportActor', 'SetAngleZ', 'IdleCleanup', 'PlayIdle', 'RefrDisable', 'SafeDelete',
               'DeckAnim::End', 'CycleAnim::End', 'CarAnim::End', 'StopSeatedRider('):
    assert unsafe not in seat, unsafe
update = seat[seat.index('voidUpdate(floatdt)'):seat.index('voidClear()')]
assert update.index('SaveLoadWindowOpen()') < update.index('if(!w.held&&!AnySessionDriving(w.veh)){OneBody::HoldApart(w.veh,body);MountProxyPair::Unbind(w.body);')
assert 'if(!clear&&w.age<s_cfgGlobal.seatBodyClearSeconds)continue;' in update and 'if(!clear)MoveBeside(body,veh,w);' in update
rider = squash((root / 'drivables' / 'RiderAnim.cpp').read_text())
assert 'voidStopSeatedRiderBody(Actor*body){EndSeatedRider(body,nullptr,false);}' in rider
assert 'autocontinuation=RideContinuation::Capture(animated);CarAnim::End(s_carAnim,animated);' in rider
assert 'if(r.idleFormID&&actor&&stopIdles){' in rider
#killall reaches ghosted cab drivers: the per-frame hide follows the living driver only, the release shows the corpse beside the cab
assert 'returns_aiNpc.Resolve();' in squash(block(source, 'Actor* CurrentDriverActor()'))
assert main.index('Actor*driver=CurrentDriverActor();boolapplied=false;') < main.index('//anenclosedhullwithnodriverseathidesitsdriver')
assert 'boolinside=SealedCab::IsSealed(id)||!HasExposedRider(s_cfg);' in body, 'an enclosed body, sealed or only hidden, goes beside its cab at once'
assert body.index('root->SetHidden(false);') < body.index('MoveBeside(body,veh,Beside(body,veh,exit));') < body.index('s_aiNpc.Reset();')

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
enum { kEnd_Arrived=0, kEnd_Aborted, kEnd_Stopped, kEnd_DriverLost };
namespace AiSteering { enum Phase { kDriving, kDone, kAborted }; struct PursuitState { Phase phase=kDriving; }; }
namespace HuntRouting { struct Haul {}; struct Sight {}; }
namespace WanderSteer { enum Phase { kDriving, kDone, kAborted }; struct State { Phase phase=kDriving; unsigned rng=0; }; }
struct Vec { float x=0,y=0,z=0; };
struct TESForm { unsigned typeID=0; bool actor=true; bool IsActor() const { return actor; } };
struct TESObjectREFR : TESForm { unsigned refID=0x10; Vec position; void* parentCell=(void*)1; };
struct Actor : TESObjectREFR { bool dead=false; Vec rotation; @CONFIDENCE@ bool GetDead() const { return dead; } };
Actor horse, rider;
bool riderAlive=true, inWater=false;
struct Npc { Actor* Resolve() const { return riderAlive ? &rider : nullptr; } Actor* OwnedActor() const { return Resolve(); } unsigned RefID() const { return 0x30; } };
struct Config { bool livingMount=true, havokDrive=false; float topSpeed=700; @CONFIG@ };
struct { float aiAirSpeedScale=1, aiCruise=10, aiAirLeash=3000, chaseLeash=3000; bool horseGaitLadder=true; } s_cfgGlobal;
struct Navigation { struct { AiSteering::Phase phase=AiSteering::kDriving; } route; WanderSteer::State wander;
	bool holdAtDestination=false; unsigned mode=kNav_Wander; unsigned leaderID=0, chaseTargetID=0; float leashOverride=0; HuntRouting::Haul haul; HuntRouting::Sight sight; AiSteering::PursuitState pursuit; };
struct DriveActions { bool analogueSteer=false; float brake=0, throttle=0, steer=0, handbrake=0; };
struct VehicleSessionState {
	bool driving=true; unsigned vehRefID=0x20; Config cfg; Npc aiNpc;
	unsigned rideSource=kRide_Traffic; unsigned char rideEndReason=kEnd_Stopped;
	@BANK@ const char* aiEndReason=nullptr;
	unsigned aiHandoverMountID=0; bool aiHandoverRob=false; bool aiMountRight=false;
	Navigation navigation;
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
TESForm* LookupForm(unsigned id){ return id==0x20 ? &horse : nullptr; }
bool ActorInWater(Actor* a){ return a==&horse && inWater; }
namespace HorseMount {
 bool seated=true, climbing=false, stepping=false;
 unsigned requests=0;
 bool AiActive(unsigned){ return seated; }
 bool AiMountClipActive(unsigned){ return climbing; }
 bool AiDismountClipActive(unsigned){ return stepping; }
 bool AiActionActive(unsigned){ return false; }
 bool side=false; float AiBeginDismountClip(unsigned, bool right){ side=right; ++requests; stepping=true; return 1.73f; }
}
namespace RiderBrain { unsigned parked=0; void NoteParked(unsigned,unsigned){ ++parked; } }
const char* navReason=nullptr; WanderSteer::Phase navPhase=WanderSteer::kDriving;
const char* brainReason=nullptr;
unsigned stops=0, seated=0, messages=0; bool careened=false; unsigned char endedWith=255;
namespace AiRideEnd { Claimant ReadClaimant(unsigned long){ return { true, true, false, false, true, 0 }; } }
void Log(const char*,...){}
void PlayerMessage(const char*){ ++messages; }
namespace PlayerSeat { unsigned carried=0; unsigned Vehicle(){ return carried; } }
enum { kVev_Arrive=5 };
unsigned arrivals=0; void QueueVehicleEvent(unsigned, unsigned, unsigned char kind){ if(kind==kVev_Arrive) ++arrivals; }
void AiBrainFrame(Actor*,float){ if(brainReason){ s_aiEndReason=brainReason; brainReason=nullptr; } }
bool IsVtolAircraft(const Config& c){ return c.vtol; }
bool AiVehicleAlive(TESObjectREFR*){ return !horse.dead; }
namespace RideContinuation { struct Token {}; Token Capture(Actor* = nullptr){ return {}; } bool Current(Token){ return true; } }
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
 bool HaulBack(Haul&,TESObjectREFR*,unsigned,float,const bool[4],float){ return false; }
}

namespace AiUnstick { void Frame(TESObjectREFR*, const Config&, unsigned, Navigation&, const DriveActions&, float, const char*&, bool){} }
void StopDriving(bool place, bool=false, bool=false, bool careen=false){
 assert(!place && s_cur->driving);
 ++stops; careened=careen; endedWith=s_cur->rideEndReason; s_cur->driving=false;
}
'''

tests = r'''
using namespace Drivables;
void Reset(){
 s_aiSessions[0]=VehicleSessionState(); s_cur=&s_aiSessions[0];
 riderAlive=true; inWater=false; horse.dead=false;
 HorseMount::seated=true; HorseMount::climbing=HorseMount::stepping=false; HorseMount::requests=0;
 RiderBrain::parked=0; navReason=nullptr; navPhase=WanderSteer::kDriving; brainReason=nullptr;
 stops=seated=messages=0; careened=false; endedWith=255;
 PlayerSeat::carried=0; arrivals=0;
}
void Run(unsigned frames, unsigned clipFrames=40){
 for(unsigned f=0; f<frames && s_cur->driving; ++f){
  if(HorseMount::stepping && f>=clipFrames) HorseMount::stepping=false;
  s_cur->planarMotion.speed*=0.8f;
  Frame(&horse, 1.0f/60.0f);
 }
}
int main(){
 //wedged: the rider pulls up, plays the step down, then the ride closes as aborted
 Reset(); navReason="wedged"; navPhase=WanderSteer::kAborted; s_cur->planarMotion.speed=200;
 Run(600);
 assert(stops==1 && HorseMount::requests==1 && endedWith==kEnd_Aborted && !careened);
 assert(RiderBrain::parked==0 && seated==40);
 //arrived: same step down, reported as an arrival
 Reset(); navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone;
 Run(600);
 assert(stops==1 && HorseMount::requests==1 && endedWith==kEnd_Arrived);
 //a package rider holds at its destination instead
 Reset(); navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone; s_cur->navigation.holdAtDestination=true;
 Frame(&horse, 1.0f/60.0f); navReason=nullptr;
 Run(120);
 assert(stops==0 && s_cur->driving && s_cur->navigation.mode==kNav_Hold && HorseMount::requests==0);
 //a driver carrying the player holds where it arrives and says so once, a ride without the player steps down
 Reset(); PlayerSeat::carried=s_cur->vehRefID; navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone;
 Frame(&horse, 1.0f/60.0f); navReason=nullptr;
 Run(120);
 assert(stops==0 && s_cur->driving && s_cur->navigation.mode==kNav_Hold && HorseMount::requests==0 && arrivals==1);
 Reset(); PlayerSeat::carried=0x99; navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone;
 Run(600);
 assert(stops==1 && endedWith==kEnd_Arrived && arrivals==0);
 //a finished patrol leaves its route done under a later wander, swim depth still ends the ride
 Reset(); s_cur->navigation.holdAtDestination=true; s_cur->navigation.route.phase=AiSteering::kDone;
 inWater=true; Run(5);
 assert(stops==1 && endedWith==kEnd_Aborted && s_cur->navigation.mode==kNav_Wander);
 //the same stale arrival never swallows a wedge or the brain's park
 Reset(); s_cur->navigation.holdAtDestination=true; s_cur->navigation.route.phase=AiSteering::kDone;
 navReason="wedged"; navPhase=WanderSteer::kAborted; Run(600);
 assert(stops==1 && HorseMount::requests==1 && endedWith==kEnd_Aborted);
 Reset(); s_cur->navigation.holdAtDestination=true; brainReason="rider steps off for its package";
 navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone; Run(600);
 assert(stops==1 && HorseMount::requests==1 && endedWith==kEnd_Aborted);
 //an arrival in the same frame as swim depth ends the ride, the hard reason came first
 Reset(); s_cur->navigation.holdAtDestination=true; inWater=true;
 navReason=AiRideEnd::kArrivedReason; navPhase=WanderSteer::kDone; Run(5);
 assert(stops==1 && s_cur->navigation.mode!=kNav_Hold);
 //driver lost: nobody to step off, the ride closes at once
 Reset(); riderAlive=false; s_cur->rideEndReason=kEnd_DriverLost; s_aiEndReason="driver lost";
 Frame(&horse, 1.0f/60.0f);
 assert(stops==1 && HorseMount::requests==0 && endedWith==kEnd_DriverLost && careened && seated==0);
 //a rider killed mid step down ends it then and there
 Reset(); navReason="wedged"; navPhase=WanderSteer::kAborted;
 Run(10); assert(s_cur->aiDismountStage && stops==0);
 riderAlive=false; Run(1);
 assert(stops==1);
 //swim depth ends the ride without a clip
 Reset(); inWater=true;
 Frame(&horse, 1.0f/60.0f);
 assert(stops==1 && HorseMount::requests==0 && endedWith==kEnd_Aborted && seated==0);
 //a dead mount or a rider still climbing cannot step off either
 Reset(); horse.dead=true; navReason="wedged"; navPhase=WanderSteer::kAborted;
 Frame(&horse, 1.0f/60.0f); assert(stops==1 && HorseMount::requests==0);
 Reset(); HorseMount::climbing=true; navReason="wedged"; navPhase=WanderSteer::kAborted;
 Frame(&horse, 1.0f/60.0f); assert(stops==1 && HorseMount::requests==0);
 //an ordinary ride with no end reason keeps going
 Reset(); Run(300); assert(stops==0 && seated==300);
 //an external dismount request still closes as stopped and is watched for a remount
 Reset(); assert(RequestRideDismount(0x20, RideStop::Reason::Calm) && s_cur->aiDismountStage==1);
 assert(RequestRideDismount(0x20, RideStop::Reason::Urgent) && s_cur->aiDismountStage==1 && s_cur->aiStop.reason==RideStop::Reason::Calm);
 Run(600);
 assert(stops==1 && HorseMount::requests==1 && endedWith==kEnd_Stopped && RiderBrain::parked==1);
 //a vehicle pulls up through the same stop, its pending reasons wait for its rider to be out
 Reset(); s_cur->cfg.livingMount=false; assert(RequestRideDismount(0x20, RideStop::Reason::Urgent) && stops==0);
 assert(s_cur->aiDismountStage==1 && s_cur->aiStop.kind==RideStop::Kind::Car && s_cur->aiStop.reason==RideStop::Reason::Urgent);
 s_aiEndReason="stuck"; assert(!ConsumeAiEndReason(AiRideCanStepOff(s_cur, true)) && stops==0 && s_aiEndReason);
 riderAlive=false; assert(ConsumeAiEndReason(AiRideCanStepOff(s_cur, true)) && stops==1);
 //a vehicle that is not pulling up still ends on any reason
 Reset(); s_cur->cfg.livingMount=false; s_aiEndReason="stuck";
 assert(ConsumeAiEndReason(AiRideCanStepOff(s_cur, false)) && stops==1);
 //an aircraft cannot pull up, nor a pair whose rider is gone
 Reset(); s_cur->cfg.livingMount=false; s_cur->cfg.vtol=true; assert(RequestRideDismount(0x20, RideStop::Reason::Urgent) && stops==1);
 Reset(); riderAlive=false; assert(RequestRideDismount(0x20, RideStop::Reason::Calm) && stops==1 && HorseMount::requests==0);
 std::puts("ai ride end wiring: wedged, arrived, hold, driver lost, submerged, dead mount, climbing and dismount requests passed");
}
'''

shims = r'''
namespace RideRequests { bool Cancel(unsigned){ return false; } }
VehicleSessionState* SessionForVehicle(unsigned id){ return id==0x20 ? &s_aiSessions[0] : nullptr; }
bool StopRideByVehicle(unsigned, bool){ s_cur->rideEndReason=kEnd_Stopped; StopDriving(false); return true; }
'''

with TemporaryDirectory(prefix='ai-ride-end-') as directory:
    path = Path(directory)
    stubbed = fixture.replace('@BANK@', RideStopFixture.BANK).replace('@CONFIG@', RideStopFixture.CONFIG)
    stubbed = stubbed.replace('@CONFIDENCE@', RideStopFixture.CONFIDENCE)
    code = stubbed + RideStopFixture.SHIMS + RideStopFixture.runtime() + '\n' + complete + '\n' + drive + '\n' + can_step_off + '\n'
    #the handover replay lives in HorseHandoverWiringHarness, no request is ever pending here
    code += 'void HandRideToPlayer(unsigned, unsigned){ assert(false); }\nbool ClaimAiHandover(){ return false; }\n'
    code += stop_ride + '\n' + consume + '\n' + hold + '\n'
    code += 'void Frame(Actor* mount,float dt){unsigned index=0;\n' + dispatch
    code += 'assert(s_cur->driving);++seated;\n}\n' + shims + request + '\n}\n' + tests
    (path / 'test.cpp').write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', *flags,
                        '-I', str(root), str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

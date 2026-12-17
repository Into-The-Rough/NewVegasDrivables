"""Run production navigation and rider lifetime boundaries with engine calls stubbed."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]


def read(name):
    return (root / name).read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 0
    for token in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|[{}]', source[brace:], re.S):
        if token.group() == '{':
            depth += 1
        elif token.group() == '}':
            depth -= 1
            if not depth:
                return source[start:brace + token.end()]
    raise AssertionError(signature)


def no_includes(source):
    return '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))


api = read('drivables/RideApi.h')
enums = '\n'.join(block(api, 'enum ' + name) + ';' for name in
                  ['RideNavMode', 'RideSource', 'RideEndReason'])

common = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
//host fixtures widen pointer identity; no engine layout or ABI is simulated here
using UInt32 = std::uintptr_t;
using UInt8 = unsigned char;
using UInt16 = unsigned short;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESForm {
    UInt32 refID = 0;
    UInt8 typeID = 0;
    bool actor = false, reference = false;
    bool IsActor() const { return actor; }
    bool GetIsReference() const { return reference; }
};
struct TESObjectREFR : TESForm {
    bool disabled = false, deleted = false, model = true;
    struct Cell { bool attached = true; bool IsAttached() const { return attached; } } cell;
    Cell* parentCell = &cell;
    NiVector3 position, rotation;
    TESForm* baseForm = nullptr;
    TESObjectREFR() { reference = true; typeID = 1; }
    bool GetDisabled() const { return disabled; }
    bool IsDeleted() const { return deleted; }
    void* GetRefNiNode() { return model ? this : nullptr; }
};
struct AnimData { void* nSceneRoot = this; };
struct Process {
    AnimData animation;
    bool available = true;
    AnimData* GetAnimData() { return available ? &animation : nullptr; }
};
struct Actor : TESObjectREFR {
    bool dead = false, ghost = false, knocked = false;
    UInt32 sitSleepState = 0;
    TESForm* baseForm = nullptr;
    Process* baseProcess = nullptr;
    Actor() { actor = true; }
    bool GetDead() const { return dead; }
    bool GetHasKnockedState() const { return knocked; }
    Actor* GetCombatTarget(){return nullptr;}
    bool GetIsGhost() const { return ghost; }
};
constexpr UInt8 kFormType_TESObjectREFR = 1;
std::map<UInt32, TESForm*> forms;
TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
void Log(const char*, ...) {}
'''

navigation = common + r'''
#include "dynamics/AiSteering.h"
#include "dynamics/FormationFollow.h"
#include "dynamics/FormationPeople.h"
#include "dynamics/LeaderMotion.h"
#include "dynamics/WanderSteer.h"
#include "drivables/DriveActions.h"
#include "drivables/RiderBrain.h"
#include "drivables/RideBraking.h"
#include "drivables/HuntRouting.h"
#include "src/RoadControlFilter.h"
namespace Drivables {
''' + enums + r'''
namespace HorseMount {
    bool AiMountClipActive(UInt32) { return false; }
    bool AiDismountClipActive(UInt32) { return false; }
    bool AiActionActive(UInt32) { return false; }
    bool AiActionCoasts(UInt32) { return false; }
}
namespace Racing { bool Controls(UInt32, DriveActions&, float, bool) { return false; } }
namespace LaneRuntime {struct Outcome{UInt32 person=0;bool waiting=false,queueFront=false,blocked=false;};const Outcome* Last(UInt32){assert(false);return nullptr;}}
namespace TrafficYield {struct Decision{bool reassess=false;};Decision Update(UInt32,UInt32,bool,bool,float,const Config&,float,UInt32){assert(false);return {};}}
namespace PatrolRoads {
 bool Controls(TESObjectREFR*,const Config&,float,float,float,float,bool,DriveActions&,UInt32,bool,RoadControlFilter){return false;}
 bool Waiting(UInt32){assert(false);return false;}bool Piloted(UInt32){return false;}
 UInt32 Serial(UInt32){return 0;}
 bool Gap(UInt32,UInt32,float*){return false;}bool Column(UInt32,UInt32){return false;}bool Blocked(UInt32){return false;}
 bool Ahead(UInt32,float,NiVector3*,float*,float*){return false;}}
 Config* ProfileForForm(UInt32){return nullptr;}
 namespace RideNavigationAccess {struct Vehicle {bool found=false,driving=false;float velocityX=0,velocityY=0,heading=0;};Vehicle ReadVehicle(UInt32){return {};}bool VehicleAlive(TESObjectREFR*){return true;}}
 namespace OneBody {bool IsHull(UInt32){return false;}}
 bool IsRegisteredVehicleActor(TESObjectREFR*){return false;}
 UInt32 GetPlayerVehicle(){return 0;}UInt32 RideVehicleForDriver(UInt32){return 0;}
 namespace HuntRouting {bool Update(Sight&,TESObjectREFR*,const TESObjectREFR*,float){return true;}}

namespace RiderJourneys {
    DriveActions Controls(TESObjectREFR*, const Config&, float, float, float, bool, float) { assert(false); return {}; }
}
namespace WanderPeople {
    void Following(FormationPeople::Clearance&, TESObjectREFR*, float, float, float, float) {}
}
namespace CompanionMounts {
    struct FollowTarget { float x=0,y=0,velX=0,velY=0; bool trail=false; };
    unsigned calls = 0;
    bool GetFollowTarget(float, float, FollowTarget&) { ++calls; return false; }
}

namespace RideContinuation {struct Token{};Token Capture(){return {};}bool Current(Token){return true;}}
namespace TrafficHorn {struct State{};void Observe(State&,TESObjectREFR*,const Config&,float,float,bool,float){}}
namespace Traffic {bool HeldAtEdge(unsigned){return false;}}
namespace RideNavigation {
'''
nav_header = read('drivables/RideNavigation.h')
navigation += '\n'.join(block(nav_header, 'struct ' + name) + ';'
                        for name in ['State', 'Kinematics', 'Ride', 'Tuning'])
navigation += r'''
float CruiseMS(const State&, const Config&, Tuning) { return 8; }
float JourneyCruiseMS(const Config&, Tuning) { return 8; }
void ForwardFeelers(TESObjectREFR*, const Config&, Kinematics, float& l, float& c, float& r)
{ l = c = r = 1; }
'''
nav_source = read('drivables/RideNavigation.cpp')
navigation += block(nav_source, 'struct RoadGate {') + ';\n'
navigation += '\n'.join(line for line in nav_source.splitlines() if 'constexpr float k' in line) + '\n'
navigation += block(nav_source, 'void ApplyIntent(')
controls = block(nav_source, 'DriveActions Controls(')
formation_prefix = controls[:controls.index('} else if (state.chaseTargetID && huntSeen)') + 1]
navigation += formation_prefix + r'''
    a.throttle = cmd.throttle; a.brake = cmd.brake;
    a.reverse = cmd.reverse; a.steer = cmd.steer;
    return a;
}
}}
int main()
{
    using namespace Drivables;
    using namespace Drivables::RideNavigation;
    TESObjectREFR horse;
    horse.refID = 1;
    Actor leader;
    leader.refID = 0x41000001;
    forms[leader.refID] = &leader;
    State state;
    state.mode = kNav_Hold;
    state.holdAtDestination = true;
    state.destinationID = leader.refID;
    RiderBrain::Intent intent;
    intent.mode = RiderBrain::kFollow;
    intent.targetRefID = leader.refID;
    ApplyIntent(state, intent, &horse);
    assert(state.following && state.mode == kNav_Destination && !state.holdAtDestination);
    assert(!state.destinationValid && state.destinationID == leader.refID);
    state.leaderMotion.id = leader.refID;
    state.leaderMotion.velY = 140;
    state.formation.aimValid = true;
    ApplyIntent(state, intent, &horse);
    assert(state.leaderMotion.velY == 140 && state.formation.aimValid);
    intent.targetRefID++;
    ApplyIntent(state, intent, &horse);
    assert(!state.leaderMotion.id && !state.formation.aimValid);
    intent.targetRefID = leader.refID;
    ApplyIntent(state, intent, &horse);

    UInt8 source = kRide_Traffic, dismount = 0;
    float heading = 0, speed = 140, measured = 2, cruise = 8, leash = 10000;
    const char* endReason = nullptr;
    Config config;
    auto frame = [&]() {
        return Controls(state, &horse, config, {source, dismount, 0},
            {heading, speed, measured}, {cruise, leash}, endReason, 1.0f/60.0f);
    };
    frame();
    for (int i = 0; i < 120; ++i) {
        leader.position.y += 140.0f/60.0f;
        horse.position.y = leader.position.y - 220;
        frame();
    }
    auto cmd = frame();
    assert(state.following && state.mode == kNav_Destination);
    assert(state.leaderMotion.id == leader.refID && !CompanionMounts::calls);
    assert(state.leaderMotion.velY > 110 && state.leaderMotion.velY < 141);
    assert(cmd.throttle == 0 && cmd.brake == 0 && !endReason);
    leader.disabled = true;
    cmd = frame();
    assert(!endReason && cmd.brake == 1 && !state.leaderMotion.id && !state.following && !state.leaderID && !state.destinationID);
    leader.disabled = false;
    endReason = nullptr;
    intent.mode = RiderBrain::kTravel;
    intent.point.y = 5000;
    ApplyIntent(state, intent, &horse);
    assert(!state.following && !state.leaderMotion.id && state.holdAtDestination);
    intent.mode = RiderBrain::kFollow;
    ApplyIntent(state, intent, &horse);
    intent.mode = RiderBrain::kWander;
    ApplyIntent(state, intent, &horse);
    assert(!state.following && state.mode == kNav_Wander && !state.leaderMotion.id);
    std::puts("PASS general rider navigation: actual intent and formation branch follow a non-player leader");
}
'''

lifetime = common + r'''
#include "drivables/AiDriver.h"
bool ActorHasGhost(Actor* actor) { return actor->ghost; }
void SetActorGhost(Actor* actor, bool on) { actor->ghost = on; }
''' + no_includes(read('drivables/AiDriver.cpp')) + '\nnamespace Drivables {\n' + enums
lifetime += block(read('drivables/RideReadiness.cpp'), 'bool AiDriverReady(')
lifetime += r'''
constexpr unsigned kMaxAiSessions = 4;
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton() { static PlayerCharacter player; return &player; } };
namespace RideRequests {
''' + block(read('drivables/RideRequests.h'), 'struct Request') + r''';
bool Submit(const Request&, const char**);
void Update(float);
}
RideRequests::Request s_pendingRides[kMaxAiSessions];
unsigned begun = 0, moved = 0, mounted = 0;
bool vehicleReady = true;
void* GetVehicleNode(TESObjectREFR* ref){return ref->GetRefNiNode();}
namespace SealedCab {bool IsSealed(UInt32){return false;}void Unseal(UInt32,Actor*,const char*){}}
namespace Racing { bool MayUse(UInt32, UInt32) { return true; } }
namespace Traffic { float RemountFloor(UInt32) { return 0; } }
namespace OneBody {
    bool IsHull(UInt32) { return false; }
    bool ReadyForDrive(UInt32){return true;}
    float Health(UInt32) { return 100; }
    float MaxHealth(UInt32) { return 100; }
}
namespace RiderJourneys { bool MayBoard(unsigned, unsigned, unsigned) { return true; } }
namespace VehicleAccess {
    bool NpcMayUse(TESObjectREFR*, Actor*) { return true; }
    bool LentToCompanion(TESObjectREFR*, Actor*) { return false; }
    bool IsRetained(UInt32) { return false; }
}
const char* RideRefusal(TESObjectREFR*) { return nullptr; }
bool AiVehicleReady(TESObjectREFR*) { return vehicleReady; }
const char* AiVehicleUnready(TESObjectREFR*) { return "nothing"; }
bool AiVehicleAlive(TESObjectREFR* ref) { return ref != nullptr; }
void CornerMessage(const char*) {}
int fopen_s(FILE** result, const char* path, const char* mode)
{ *result = fopen(path, mode); return *result ? 0 : 1; }
namespace RideRequestsAccess {
    void DefaultRoutePath(char* path, std::size_t) { *path = 0; }
    bool Begin(TESObjectREFR*, const RideRequests::Request&, const char**) { ++begun; return true; }
}
namespace RideBoarding { void MoveLateDriver(Actor*, TESObjectREFR*) { ++moved; } }
'''
requests = read('drivables/RideRequests.cpp')
lifetime += block(requests, 'bool RideRequests::Submit(')
lifetime += block(requests, 'void RideRequests::Update(')
lifetime += r'''
namespace RiderBrain {
struct Parked { UInt32 npcID, vehID; float cooldown; bool unseated; };
Parked s_parked[4];
UInt32 s_parkedCount = 0;
constexpr float kForgetDistance = 6000, kTick = 2, kRemountCooldown = 8, kBoardReach = 150, kRemountReach = 1500;
TESObjectREFR* AsRef(TESForm* f) { return f && f->GetIsReference() ? static_cast<TESObjectREFR*>(f) : nullptr; }
bool TryMount(Actor*, TESObjectREFR*, const char*, float, bool = false) { ++mounted; return true; }
bool Fighting(Actor*) { return false; }
enum { kMenuType_Dialog };
bool MENU_VISIBILITY[1];
//no ride is left free in this fixture
TESObjectREFR* FreeRide(Actor*, UInt32) { return nullptr; }
namespace RiderWhistle { void Call(unsigned, unsigned) {} }
'''
brain = read('drivables/RiderBrain.cpp')
lifetime += block(brain, 'static bool Rideable(') + block(brain, 'static void UpdateParked(')
lifetime += r'''
}
AiDriver::State s_aiNpc;
struct { bool driverDeathEndsRide = false; } s_cfgGlobal;
struct Bank { UInt32 rideDriverParamID = 0; int rideEndReason = -1; } bank;
Bank* s_cur = &bank;
const char* s_aiEndReason = nullptr;
namespace SeatOccupancy { bool ReleaseVehicle(UInt32, bool, const char*) { return true; } }
bool saveWindow = false, seatAlive = false;
unsigned seatReleases = 0;
bool SaveLoadWindowOpen() { return saveWindow; }
//the seat body release lifts the ride's protection and lets the bank's driver go, SeatBodyRelease.cpp
void ReleaseSeatBody(Actor* body, TESObjectREFR*, bool alive)
{
    assert(body && s_aiNpc.RefID() == body->refID);
    ++seatReleases; seatAlive = alive;
    s_aiNpc.ReleaseProtection("driver-lost");
    s_aiNpc.Reset();
}
'''
seat = block(read('Drivables.cpp'), 'static void AiNpcSeatFrame(')
lifetime += seat[:seat.index('\n\t\tbool protect =')] + '\n}\n}\n'
lifetime += r'''
int main()
{
    using namespace Drivables;
    Actor rider;
    TESObjectREFR horse;
    TESForm base;
    Process process;
    rider.refID = 1; horse.refID = 2; base.refID = 3;
    rider.baseForm = &base; rider.baseProcess = &process;
    forms[1] = &rider; forms[2] = &horse;
    assert(AiDriverReady(0) && AiDriverReady(1));
    rider.cell.attached = false;
    assert(!AiDriverReady(1));
    rider.cell.attached = true;
    for (int reason = 0; reason < 3; ++reason) {
        rider.disabled = reason == 0; rider.deleted = reason == 1; rider.dead = reason == 2;
        assert(!AiDriverReady(1));
        RideRequests::Request req;
        req.vehID = 2; req.driverID = 1; req.navMode = kNav_Wander;
        const char* error = nullptr;
        assert(!RideRequests::Submit(req, &error) && error);
        s_pendingRides[0] = req;
        RideRequests::Update(2);
        assert(!s_pendingRides[0].vehID && !begun && !moved);
        RiderBrain::s_parked[0] = {1, 2, 0};
        RiderBrain::s_parkedCount = 1;
        RiderBrain::UpdateParked();
        assert(!RiderBrain::s_parkedCount && !mounted);
        s_aiNpc.Bind(&rider);
        assert(!s_aiNpc.Resolve());
    }
    rider.disabled = rider.deleted = rider.dead = false;
    RideRequests::Request req;
    req.vehID = 2; req.driverID = 1; req.navMode = kNav_Wander;
    vehicleReady = false;
    assert(RideRequests::Submit(req, nullptr));
    assert(s_pendingRides[0].vehID == 2);
    vehicleReady = true;
    RideRequests::Update(0.1f);
    assert(!s_pendingRides[0].vehID && begun == 1);
    //a rider lying knocked down takes no seat, the ride waits for it to get up
    rider.knocked = true;
    assert(!AiDriverReady(1));
    assert(RideRequests::Submit(req, nullptr));
    assert(s_pendingRides[0].vehID == 2);
    RideRequests::Update(0.1f);
    assert(s_pendingRides[0].vehID == 2 && begun == 1);
    rider.knocked = false;
    RideRequests::Update(0.1f);
    assert(!s_pendingRides[0].vehID && begun == 2);
    begun = 1;
    RiderBrain::s_parked[0] = {1, 2, 0}; RiderBrain::s_parkedCount = 1;
    RiderBrain::UpdateParked();
    assert(mounted == 1 && !RiderBrain::s_parkedCount);

    for (bool endOnDeath : {false, true}) {
        s_aiNpc.Bind(&rider);
        s_aiNpc.ApplyProtection(&rider, true);
        s_aiNpc.Restrain(&rider);
        rider.disabled = true;
        s_cfgGlobal.driverDeathEndsRide = endOnDeath;
        bank = {}; s_aiEndReason = nullptr; seatReleases = 0;
        AiNpcSeatFrame(&horse, 0.016f);
        assert(bank.rideEndReason == kEnd_Stopped && bank.rideDriverParamID == 1);
        assert(s_aiEndReason && !s_aiNpc.RefID() && seatReleases == 1 && seatAlive);
        assert(!rider.ghost && rider.sitSleepState == 0 && rider.disabled);
        rider.disabled = false;
    }
    rider.dead = true;
    s_cfgGlobal.driverDeathEndsRide = false;
    //the save window holds the seat as it is, the release waits for the next frame
    s_aiNpc.Bind(&rider); bank = {}; s_aiEndReason = nullptr; seatReleases = 0; saveWindow = true;
    AiNpcSeatFrame(&horse, 0.016f);
    assert(!seatReleases && s_aiNpc.RefID() && bank.rideEndReason == -1 && !s_aiEndReason);
    saveWindow = false;
    AiNpcSeatFrame(&horse, 0.016f);
    assert(bank.rideEndReason == -1 && !s_aiEndReason && seatReleases == 1 && !seatAlive && !s_aiNpc.RefID());
    std::puts("PASS traveller lifetime: rejected, pending, parked and active disabled/deleted/dead drivers, save window held");
}
'''

assert 'RiderPackageRefs::Location(package, driver)' in brain
assert 'RiderPackageRefs::Target(package, driver)' in brain
assert 'RiderPackageRefs::Linked(marker)' in brain

with TemporaryDirectory(prefix='traveller-prerequisites-') as directory:
    path = Path(directory)
    for name, source in [('navigation', navigation), ('lifetime', lifetime)]:
        cpp = path / (name + '.cpp')
        cpp.write_text(source)
        for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                             '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            exe = path / (name + '-' + mode)
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter',
                            *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

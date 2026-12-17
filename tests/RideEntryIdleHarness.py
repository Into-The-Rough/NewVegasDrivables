"""Exercise boarding across an interaction's completion and cleanup tick, and the first-person horse
mount that waits where the player stands for a drawn weapon to be put away."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
entry = (root / 'drivables/RideEntry.cpp').read_text()


def block(signature):
    start = entry.index(signature)
    brace = entry.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (entry[end] == '{') - (entry[end] == '}')
        end += 1
    return entry[start:end]


fixture = r'''
#include <cassert>
#include <cstdio>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct TESForm { UInt32 refID = 1; } base, cell;
struct TESObjectREFR {
 UInt32 refID = 7;
 TESForm* baseForm = &base;
 TESForm* parentCell = &cell;
 bool deleted = false, disabled = false;
 bool IsDeleted() { return deleted; }
 bool GetDisabled() { return disabled; }
} vehicle;
struct AnimData { bool done = false; } animation;
template<class T> T ThisCall(UInt32 address, AnimData* anim) {
 assert(address == 0x4985F0);
 return anim->done;
}
struct PlayerCharacter {
 TESForm* parentCell = &cell;
 AnimData* anim = &animation;
 bool dead = false, knocked = false;
 bool GetDead() { return dead; }
 bool GetHasKnockedState() { return knocked; }
 AnimData* GetAnimData() { return anim; }
 static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
struct InterfaceManager {
 unsigned currentMode = 1, pipBoyMode = 0;
 static InterfaceManager* GetSingleton();
} ui;
InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }
bool exists = true, occupied = false, console = false, menu = false;
bool ConsoleIsOpen() { return console; }
namespace ConfigMenu { bool IsOpen() { return menu; } }
TESObjectREFR* ResolveVehicleRef(UInt32 id) { return exists && id == vehicle.refID ? &vehicle : nullptr; }
bool AnySessionDriving(UInt32) { return occupied; }
namespace Access {
 struct Ride { bool driving = false; } ride;
 const Ride& ReadRide() { return ride; }
}
void Log(const char*, ...) {}
struct State { UInt32 phase = 0, vehicleID = 0; } state;
namespace HorseBoarding {void Reset(){}}
namespace HorseJogLanding {void Reset(){}}
void Begin(State&, TESObjectREFR*, bool, bool);
'''

production = '\n'.join([
    block('struct RightRequest') + '; RightRequest rightRequest;',
    block('struct IdleRequest') + '; IdleRequest idleRequest;',
    block('static bool PlayerIdleBusy('),
    block('static void PollIdleRequest('),
    block('void ResetRequest()'),
    block('bool Requested('),
    'void Request(TESObjectREFR* veh, bool atDoor, bool prepared) {\n'
    'PlayerCharacter* pc = PlayerCharacter::GetSingleton();\n'
    + block('if (pc && pc->parentCell && veh->baseForm && (idleRequest.refID || PlayerIdleBusy(pc)))')
    + '\n}\n',
])

checks = r'''
unsigned entries = 0;
bool cleanupRan = false, reenter = false;
void Begin(State&, TESObjectREFR* ref, bool atDoor, bool prepared) {
 assert(ref == &vehicle && atDoor && prepared);
 assert(cleanupRan && !idleRequest.refID);
 ++entries;
 if (reenter) {
  animation.done = false;
  Request(&vehicle, true, true);
 }
}
void Reset() {
 ResetRequest(); vehicle = {}; player = {}; animation = {}; ui = {}; state = {};
 Access::ride = {}; exists = true; occupied = console = menu = false;
 entries = 0; cleanupRan = reenter = false; base.refID = cell.refID = 1;
}
int main() {
 for (unsigned count : {1u, 15u, 120u}) {
  Reset(); rightRequest.refID = 8;
  Request(&vehicle, true, true);
  assert(Requested(state, 7) && !Requested(state, 8));
  for (unsigned i = 0; i < count; ++i) PollIdleRequest(state);
  assert(!entries && !idleRequest.settled && !state.phase);
  animation.done = true;
  PollIdleRequest(state);
  assert(!entries && idleRequest.settled);
  Request(&vehicle, true, true);
  cleanupRan = true;
  PollIdleRequest(state); PollIdleRequest(state);
  assert(entries == 1 && !Requested(state, 7));
 }
 Reset(); Request(&vehicle, true, true); animation.done = true; PollIdleRequest(state);
 animation.done = false; PollIdleRequest(state); assert(!idleRequest.settled);
 animation.done = true; PollIdleRequest(state); assert(!entries);
 cleanupRan = true; PollIdleRequest(state); assert(entries == 1);
 for (unsigned invalid = 0; invalid < 9; ++invalid) {
  Reset(); Request(&vehicle, true, true);
  switch (invalid) {
   case 0: exists = false; break;
   case 1: vehicle.deleted = true; break;
   case 2: base.refID = 2; break;
   case 3: cell.refID = 2; break;
   case 4: player.dead = true; break;
   case 5: player.knocked = true; break;
   case 6: occupied = true; break;
   case 7: state.phase = 1; break;
   case 8: Access::ride.driving = true; break;
  }
  PollIdleRequest(state);
  assert(!idleRequest.refID && !entries);
 }
 Reset(); Request(&vehicle, true, true); animation.done = true; PollIdleRequest(state);
 menu = true; PollIdleRequest(state); assert(!idleRequest.settled && !entries);
 menu = false; PollIdleRequest(state); assert(!entries);
 cleanupRan = reenter = true; PollIdleRequest(state);
 assert(entries == 1 && idleRequest.refID == 7);
 ResetRequest(); assert(!Requested(state, 7));
 Reset(); animation.done = true; Request(&vehicle, true, true); assert(!idleRequest.refID);
 player.anim = nullptr; assert(!PlayerIdleBusy(&player) && !PlayerIdleBusy(nullptr));
 puts("PASS interaction completes before boarding, cleanup tick, renewed idle, cancellation, reset and reentrant request");
}
'''

def braced(text, start):
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


begin = block('void Begin(State& state, TESObjectREFR* veh, bool atDoor, bool prepared)')
#every entry clears the first-person wait before any approach is chosen
assert begin.index('approachInPlace = false;') < begin.index('if (pc && mountConfig && mountConfig->livingMount')
assert 'approachInPlace = false;' in block('void FinishApproach()')
drawn = begin.index('bool drawn =')
firstPerson = begin[drawn:begin.index('if (!thirdPerson) {', drawn)] + braced(begin, begin.index('if (!thirdPerson) {', drawn))

holster = r"""
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 { float x = 0, y = 0, z = 0; };
void Log(const char*, ...) {}
struct TESForm { UInt32 refID = 1; bool IsActor() { return true; } };
struct TESObjectREFR : TESForm { NiVector3 position{}; bool IsDeleted(){return false;} bool GetDisabled(){return false;} TESForm* baseForm = this; };
using Actor=TESObjectREFR;
unsigned movementStops=0;
void StopLivingMountMovement(Actor*) { ++movementStops; }
struct BaseProcess {
 bool out = false, wants = false;
 bool IsWeaponOut() { return out; }
 bool GetWantsWeaponOut() { return wants; }
} process;
struct PlayerCharacter {
 NiVector3 position, rotation;
 BaseProcess* baseProcess = &process;
 UInt32 pcControlFlags = 0;
 void SetWantsWeaponOut(bool wants) { baseProcess->wants = wants; }
 static PlayerCharacter* GetSingleton() { static PlayerCharacter p; return &p; }
};
struct Config { bool bicycle = false; } config;
TESObjectREFR horse;
unsigned teleports = 0, turns = 0, flagWrites = 0;
TESForm* LookupForm(unsigned) { return &horse; }
Config* ProfileForForm(unsigned) { return &config; }
namespace OneBody { bool IsHull(unsigned) { return false; } }
namespace CycleBoarding {
 bool Available(TESObjectREFR*) { return false; }
 bool ApproachPoint(TESObjectREFR*, bool, NiVector3&, float&) { return false; }
}
namespace HorseMount {
 bool MountGroundPoint(TESObjectREFR*, Config&, bool, NiVector3& p, float& yaw) { p = { 50, 0, 0 }; yaw = 1; return true; }
}
namespace LivingMount { float WrapAngle(float a) { return std::remainder(a, 6.283185307f); } }
namespace RideContinuation { int Capture(PlayerCharacter*) { return 0; } bool Current(int) { return true; } }
namespace ExitClearance { bool clear = true; unsigned probes = 0; bool HorseLane(TESObjectREFR*,const NiVector3&,float,float){++probes;return clear;} }
namespace AiRideEnd { float StandHeight(PlayerCharacter*, TESObjectREFR*, float, float, float z) { return z; } }
void HolsterCarDriverWeapon(PlayerCharacter*) { assert(!"a horse never takes the car holster"); }
void ClearWalkerVelocity(PlayerCharacter*) {}
void SetPlayerControlFlags(PlayerCharacter*, unsigned) { ++flagWrites; }
unsigned refusals = 0;
void CornerMessage(const char*) { ++refusals; }
void SetAngleZ(PlayerCharacter* p, float x, float y, float z) { ++turns; p->rotation = { x, y, z }; }
void TeleportActor(PlayerCharacter* p, NiVector3 to) { ++teleports; p->position = to; }
namespace HorseWalkingCollision { unsigned target; unsigned ApproachHorse(){return target;} void SetApproachHorse(unsigned id) { target=id; } }
namespace Drivables::RideTransition {
struct State { unsigned phase = 0, vehicleID = 1; float timer = 0; bool acted = false; };
bool approachRight = false, approachWalk = false, approachInPlace = false;
float approachLastDistance = -1, approachStall = 0, approachYaw = 0;
unsigned approachFlags = 0;
bool approachHorseInput=false, approachHorseAlign=false, approachHorseStopped=false; NiVector3 approachHorseStart;
NiVector3 approachFeet, approachRotation;
constexpr float kMountApproachTurn = 7;
bool IsCar(TESObjectREFR*) { return false; }
bool StandingPoint(TESObjectREFR*, NiVector3&, float&) { return false; }
namespace Access { unsigned culls = 0; void CullPlayer(PlayerCharacter*, bool culled) { assert(culled); ++culls; } }
"""
holster += '\n'.join(re.findall(r'\tconstexpr float k(?:Mount|CarTransition|Bicycle)Approach[^;]*;', entry)) + '\n'
holster += block('void FinishApproach()') + '\n'
holster += 'void Finish(State& s) { s.phase = 0; FinishApproach(); }\n'
holster += block('static NiVector3 HorseApproachPoint(') + '\n'
holster += block('static NiVector3 ApproachSpot(') + '\n'
holster += block('void UpdateApproach(State& state, float dt)') + '\n'
holster += 'bool walkUp = false;\nvoid Request(State& state, bool thirdPerson) {\nauto* veh=&horse;\nPlayerCharacter* pc = PlayerCharacter::GetSingleton();\nstate = {}; state.phase = 1; walkUp = false;\napproachInPlace = false;\n' + firstPerson + '\nwalkUp = true;\n}\n}\n'
holster += r"""
using namespace Drivables::RideTransition;
PlayerCharacter* pc = PlayerCharacter::GetSingleton();
void Reset(bool out, bool wants) {
 process = {}; process.out = out; process.wants = wants;
 pc->position = { 300, 0, 0 }; pc->rotation = { .2f, 0, 2 };
 teleports = turns = flagWrites = Access::culls = 0; approachWalk = false;
}
void Untouched() {
 assert(!teleports && !turns && !flagWrites && !approachWalk);
 assert(pc->position.x == 300 && pc->rotation.z == 2);
}
int main() {
 //no weapon out: the mount starts at once, as it always did
 {
  State s; Reset(false, false);
  Request(s, false); assert(!walkUp && s.phase == 1 && Access::culls == 1 && !approachInPlace);
  Untouched();
 }
 //a drawn weapon is put away where he stands, the mount waits for the holster to finish
 for (float hz : { 30.f, 60.f, 144.f }) {
  for (bool out : { true, false }) {
   State s; Reset(out, !out);
   Request(s, false); assert(!walkUp && s.phase == 5 && approachInPlace && !Access::culls);
   assert(!process.wants && process.out == out);
   if (out) {
    for (int i = 0; i < int(hz * 2); ++i) { UpdateApproach(s, 1 / hz); assert(s.phase == 5 && !Access::culls); }
    process.out = false;
   }
   UpdateApproach(s, 1 / hz);
   assert(s.phase == 1 && s.timer == 0 && !s.acted && Access::culls == 1 && !approachInPlace);
   Untouched();
  }
 }
 //a holster that never ends does not strand him, the wait ends on the approach timeout
 for (float hz : { 30.f, 60.f, 144.f }) {
  State s; Reset(true, false);
  Request(s, false); assert(!walkUp && s.phase == 5);
  process.wants = true;
  float waited = 0;
  while (s.phase == 5) { UpdateApproach(s, 1 / hz); waited += 1 / hz; assert(waited < kMountApproachTimeout + .1f); }
  assert(waited > kMountApproachTimeout - .001f && s.phase == 1 && Access::culls == 1 && !approachInPlace);
  Untouched();
 }
 //a cancelled wait leaves nothing behind, the next approach walks up as before
 {
  State s; Reset(true, false);
  Request(s, false); assert(!walkUp && s.phase == 5);
  UpdateApproach(s, .02f); Finish(s);
  assert(!s.phase && !approachInPlace && !Access::culls);
  process.out = false; s = {}; s.phase = 5; approachHorseInput = true; pc->position = { 33, -11, 0 }; approachWalk = true;
  UpdateApproach(s, .02f);
  assert(!HorseWalkingCollision::target);
  assert(!teleports && !Access::culls && pc->position.x == 33 && approachHorseAlign);
  for(int i=0;i<60 && s.phase==5;++i) UpdateApproach(s, .02f);
  assert(s.phase==1 && !teleports && !approachHorseInput && HorseWalkingCollision::target==s.vehicleID);
  Finish(s);
 }
 {
  State s; Reset(false, false); s.phase = 5;
  approachHorseInput=true;
  pc->position = {-10,0,0}; pc->rotation.z = 1.57f;
  for(int i=0;i<60 && s.phase==5;++i) UpdateApproach(s,.02f);
  assert(s.phase==0 && refusals==1 && !teleports && !approachWalk);
  assert(!approachHorseInput && !HorseWalkingCollision::target);
 }
 {
  State s; Reset(false, false); s.phase=5; approachHorseInput=true;
  unsigned before=movementStops;
  pc->position={-40,0,0}; UpdateApproach(s,.02f);
  assert(before==movementStops && !HorseWalkingCollision::target);
  pc->position={0,0,0}; UpdateApproach(s,.02f); UpdateApproach(s,.02f);
  assert(movementStops==before+1 && !HorseWalkingCollision::target && approachHorseStopped);
  Finish(s);
 }
 //third person keeps its walk up, with the holster asked for on the way
 {
  State s; Reset(true, false);
  Request(s, true); assert(walkUp && s.phase == 1 && !approachInPlace && !Access::culls && !process.wants);
 }
 puts("PASS first-person horse mount: immediate without a weapon, waits in place for the holster at 30/60/144 Hz, approach timeout, cancellation and third-person walk up");
}
"""

with TemporaryDirectory() as temp:
    for name, text in [('entry', '#include <initializer_list>\n' + fixture + production + checks), ('holster', holster)]:
        source = Path(temp) / (name + '.cpp')
        source.write_text(text)
        for flags, mode in [(['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                            (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')]:
            binary = Path(temp) / (name + '-' + mode)
            subprocess.run(['g++', '-std=c++17', *flags, str(source), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

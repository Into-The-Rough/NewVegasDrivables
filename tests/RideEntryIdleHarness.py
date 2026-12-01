"""Exercise boarding across an interaction's completion and cleanup tick."""
from pathlib import Path
from tempfile import TemporaryDirectory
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

with TemporaryDirectory() as temp:
    source = Path(temp) / 'entry.cpp'
    source.write_text('#include <initializer_list>\n' + fixture + production + checks)
    for flags, name in [(['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')]:
        binary = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', *flags, str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

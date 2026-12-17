"""Replay production Wait ticks between activation, approach and mount validation."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--commands', type=Path, default=root / 'drivables/HorseCommandRuntime.cpp')
args = parser.parse_args()
commands = args.commands.read_text()
core = (root / 'Drivables.cpp').read_text()
entry = (root / 'drivables/RideEntry.cpp').read_text()


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct Actor {
    LIFE_STATES;
    UInt32 refID = 0, lifeState = kLifeState_Alive;
    void* parentCell = this;
    bool deleted = false, hostile = false, combat = false, water = false;
    bool tethered = false, knocked = false;
    bool IsDeleted() const { return deleted; }
    bool GetDead() const { return lifeState == kLifeState_Dying || lifeState == kLifeState_Dead; }
    bool IsInCombat(bool) const { return combat; }
    bool GetHasKnockedState() const { return knocked; }
};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
namespace Drivables {
constexpr float kHorseWaitSafeSeconds = 6;
namespace RideTransition {
    TRANSITION_STATE;
    RIGHT_REQUEST;
    RightRequest rightRequest;
    IDLE_REQUEST;
    IdleRequest idleRequest;
    REQUESTED
}
struct Session { bool driving = false; UInt32 vehRefID = 0; RideTransition::State transition; };
constexpr unsigned kMaxAiSessions = 3;
Session s_playerSession, s_aiSessions[kMaxAiSessions];
Session* s_cur = &s_playerSession;
#define s_driving (s_cur->driving)
#define s_mountPhase (s_cur->transition.phase)
ANY_DRIVING
MOUNTING_QUERY
WAIT_STATE;
std::map<UInt32, HorseWaitState> s_waitingHorses;
struct Pending { UInt32 horseRefID = 0; } s_pendingHorseActivation, s_horseFeeding;
std::map<UInt32, Actor> actors;
UInt32 whistle = 0, pet = 0, following = 0;
unsigned stateChanges = 0, beginCalls = 0;
bool approach = true;
std::vector<unsigned> writes;
namespace HorseOwnership {
    enum { kCommandFree, kCommandFollow, kCommandWait };
    std::map<UInt32, unsigned> commands;
    unsigned GetCommand(UInt32 id) { auto it = commands.find(id); return it == commands.end() ? kCommandFree : it->second; }
    void Forget(UInt32 id) { commands.erase(id); }
    void OnHorseDeath(UInt32 id) { commands.erase(id); }
    bool RequestMount(Actor*) { return true; }
}
namespace HorseLead {
    bool Active(UInt32) { return false; }
    void Stop(const char*, bool = false, const char* = nullptr) {}
}
namespace HorseFalls { bool held = false; bool Holds(UInt32) { return held; } }
//the npc handover rule is replayed by HorseHandoverWiringHarness, here a test picks the answer
namespace VehicleInteractionAccess { bool npcRides = false; bool AiRideHandsOver(UInt32) { return npcRides; } }
namespace AiRideEnd {
    constexpr bool Takeable(bool available, bool startStateSupported, bool handsOver)
    { return available || (startStateSupported && handsOver); }
}
Actor* ResolveWhistleHorse(UInt32 id) { auto it = actors.find(id); return it == actors.end() ? nullptr : &it->second; }
bool HorseIsTethered(Actor* horse) { return horse->tethered; }
bool LivingMountHostile(Actor* horse) { return horse->hostile; }
bool ActorInWater(Actor* horse) { return horse->water; }
bool HorsePettingActive(UInt32 id) { return pet == id; }
UInt32 HorseWhistleRefID() { return whistle; }
UInt32 HorseFeedingRefID() { return s_horseFeeding.horseRefID; }
UInt32 HorseFollowRefID() { return following; }
void StopHorseFeeding(bool, const char*) { s_horseFeeding = {}; }
void ClearHorseWhistle(bool, const char*) { whistle = 0; }
void ClearHorseFollowPackage(bool, const char*) { following = 0; }
namespace HorseTethers { void Release(Actor* horse) { horse->tethered = false; horse->lifeState = Actor::kLifeState_Alive; } }
void SetVehicleLifeState(Actor* horse, UInt32 state) {
    assert(state == Actor::kLifeState_Alive || state == Actor::kLifeState_Restrained);
    writes.push_back(state); ++stateChanges; horse->lifeState = state;
}
void Log(const char*, ...) {}
void CornerMessage(const char*) {}
void BeginMount(Actor* horse) {
    ++beginCalls;
    s_cur->transition = {};
    s_cur->transition.vehicleID = horse->refID;
    s_cur->transition.phase = approach ? 5 : 1;
}
AVAILABLE
START_STATE
TAKEABLE
RELEASE
INTERACTION_RELEASE
WAIT_QUERY
INTERACTION_ACTIVE
WAIT_UPDATE
BEGIN_MOUNT
}
using namespace Drivables;
void fresh(bool loaded = false) {
    actors.clear(); s_waitingHorses.clear(); HorseOwnership::commands.clear();
    writes.clear(); stateChanges = beginCalls = 0; approach = true;
    s_playerSession = {}; for (auto& ai : s_aiSessions) ai = {};
    s_cur = &s_playerSession; RideTransition::rightRequest = {};
    s_pendingHorseActivation = {}; s_horseFeeding = {};
    whistle = pet = following = 0; HorseFalls::held = false; player = {};
    VehicleInteractionAccess::npcRides = false;
    for (unsigned id : {42u, 43u}) {
        actors[id].refID = id; HorseOwnership::commands[id] = HorseOwnership::kCommandWait;
        s_waitingHorses[id] = {};
        if (loaded) {
            actors[id].lifeState = Actor::kLifeState_Restrained;
            s_waitingHorses[id].ownsRestraint = true;
        }
    }
    UpdateWaitingHorses(.25f);
    assert(HorseWaitOwnsRestraint(42) && HorseWaitOwnsRestraint(43));
}
int main() {
    static_assert(Actor::kLifeState_Alive == 0 && Actor::kLifeState_Restrained == 5);
    unsigned ticks = 0, rides = 0;
    for (bool loaded : {false, true}) for (bool pending : {false, true})
    for (bool walk : {false, true}) for (float duration : {.22f, .32f, .54f, 3.6f})
    for (float cadence : {.016f, .1f, .25f}) {
        fresh(loaded); approach = walk;
        if (pending) {
            ReleaseHorseWaitForInteraction(42); s_pendingHorseActivation.horseRefID = 42;
            for (int i = 0; i < 4; ++i) UpdateWaitingHorses(.25f);
            assert(LivingMountAvailable(&actors.at(42)));
            s_pendingHorseActivation = {};
        }
        assert(BeginHorseCommandMount(42) && beginCalls == 1);
        unsigned before = stateChanges;
        for (float t = 0; t < duration; t += cadence) {
            UpdateWaitingHorses(cadence); ++ticks;
            assert(LivingMountAvailable(&actors.at(42)) && "Wait re-restrained the horse during mount approach");
            assert(!HorseWaitOwnsRestraint(42) && HorseWaitOwnsRestraint(43));
            assert(stateChanges == before);
        }
        s_playerSession.transition.phase = 1;
        UpdateWaitingHorses(.25f);
        assert(LivingMountAvailable(&actors.at(42)));
        s_playerSession.driving = true; s_playerSession.vehRefID = 42;
        SetVehicleLifeState(&actors.at(42), Actor::kLifeState_Restrained);
        s_playerSession.transition = {};
        before = stateChanges;
        UpdateWaitingHorses(.25f);
        assert(!HorseWaitOwnsRestraint(42) && stateChanges == before);
        s_playerSession.driving = false;
        SetVehicleLifeState(&actors.at(42), Actor::kLifeState_Alive);
        UpdateWaitingHorses(.25f);
        assert(HorseWaitOwnsRestraint(42));
        assert(HorseOwnership::GetCommand(42) == HorseOwnership::kCommandWait);
        ++rides;
    }
    //cancelled entry resumes wait; stale vehicle ids cannot suppress it.
    fresh(); assert(BeginHorseCommandMount(42)); s_playerSession.transition.phase = 0;
    UpdateWaitingHorses(.25f); assert(HorseWaitOwnsRestraint(42));
    assert(BeginHorseCommandMount(42)); s_playerSession.transition = {};
    UpdateWaitingHorses(.25f); assert(HorseWaitOwnsRestraint(42));
    //the query follows the player transition even while another bank is selected.
    fresh(); assert(BeginHorseCommandMount(42)); s_cur = &s_aiSessions[0];
    UpdateWaitingHorses(.25f); assert(LivingMountAvailable(&actors.at(42)));
    assert(HorseWaitOwnsRestraint(43) && !HorseCareMounting(0));
    //other horses, foreign restraints and unsafe states retain their original gates.
    for (unsigned state = 1; state <= 5; ++state) {
        fresh(); ReleaseHorseWaitForInteraction(42); actors.at(42).lifeState = state;
        unsigned before = stateChanges;
        assert(!BeginHorseCommandMount(42)); assert(!beginCalls && stateChanges == before);
    }
    fresh(); actors.at(42).water = true; assert(!BeginHorseCommandMount(42));
    fresh(); actors.at(42).hostile = true; assert(!BeginHorseCommandMount(42));
    fresh(); HorseFalls::held = true; assert(!BeginHorseCommandMount(42));
    fresh(); actors.at(42).knocked = true; assert(!BeginHorseCommandMount(42));
    fresh(); ReleaseHorseWaitForInteraction(42); s_aiSessions[0].driving = true;
    s_aiSessions[0].vehRefID = 42; actors.at(42).lifeState = Actor::kLifeState_Restrained;
    UpdateWaitingHorses(.25f); assert(!HorseWaitOwnsRestraint(42));
    assert(!BeginHorseCommandMount(42));
    //a horse its npc rider is riding is taken through the handover
    VehicleInteractionAccess::npcRides = true; assert(BeginHorseCommandMount(42) && beginCalls == 1);
    printf("%u mount/dismount cycles, %u approach ticks; cancellation, bank and native state guards passed\n", rides, ticks);
}
'''
replacements = {
    'LIFE_STATES': block((root / 'nvse/GameObjects.h').read_text(), 'enum LifeStates'),
    'TRANSITION_STATE': block((root / 'drivables/RideTransition.h').read_text(), 'struct State'),
    'RIGHT_REQUEST': block(entry, 'struct RightRequest'),
    'IDLE_REQUEST': block(entry, 'struct IdleRequest'),
    'REQUESTED': block(entry, 'bool Requested('),
    'ANY_DRIVING': block((root / 'drivables/CoreState.h').read_text(), 'inline bool AnySessionDriving('),
    'MOUNTING_QUERY': block(core, 'bool HorseCareMounting(UInt32 refID)'),
    'AVAILABLE': block(core, 'static bool LivingMountAvailable('),
    'START_STATE': block(core, 'static bool LivingMountStartStateSupported('),
    'TAKEABLE': block(core, 'static bool LivingMountTakeable('),
    'WAIT_STATE': block(commands, 'struct HorseWaitState'),
    'RELEASE': block(commands, 'static void ReleaseHorseWait('),
    'INTERACTION_RELEASE': block(commands, 'void ReleaseHorseWaitForInteraction('),
    'WAIT_QUERY': block(commands, 'bool HorseWaitOwnsRestraint('),
    'INTERACTION_ACTIVE': block(commands, 'bool HorseInteractionActive('),
    'WAIT_UPDATE': block(commands, 'static void UpdateWaitingHorses('),
    'BEGIN_MOUNT': block(core, 'bool BeginHorseCommandMount('),
}
fixture = re.sub(r'\b(' + '|'.join(replacements) + r')\b', lambda match: replacements[match[0]], fixture)
fixture = fixture.replace('(UInt8)DoorAnimation::kFrontLeft', '1')
with tempfile.TemporaryDirectory(prefix='horse-wait-mount-') as folder:
    cpp = Path(folder) / 'test.cpp'
    cpp.write_text(fixture)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(exe)], check=True)
        print(mode + ':', flush=True)
        subprocess.run([str(exe)], env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'}, check=True)

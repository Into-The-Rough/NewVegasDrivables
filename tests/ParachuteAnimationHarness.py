"""Exercise exact-group playback and callback invalidation using production bodies."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/ParachuteRuntime.cpp").read_text()


def extract(signature):
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[start:end + 1]
    raise AssertionError(signature)


production = "\n".join(extract(name) for name in (
    "static void PlayChuteLoop(", "static void MaintainChuteAnimation("))
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <type_traits>
using UInt32 = uint32_t;
struct BSAnimGroupSequence {} sequence, replacementSequence;
struct AnimData {
    enum { kSequence_Movement = 1 };
    UInt32 animGroupIDs[8] = {};
    BSAnimGroupSequence* animSequence[8] = {};
} initial, replacement;
struct Process {
    AnimData* animation = &initial;
    AnimData* GetAnimData() { return animation; }
} process;
struct bhkCharacterController {
    struct { UInt32 supportedState = 0; } surfaceInfo;
} controller;
unsigned marks, plays, queues, altered;
bool driving, mounting, haveController = true, accept = true;
std::function<void()> onPlay, onQueue;
struct PlayerCharacter {
    Process* baseProcess = &process;
    bool dead = false;
    static PlayerCharacter* GetSingleton();
    bool GetDead() { return dead; }
    void SetAltered(bool value) { assert(value); ++altered; }
} player;
PlayerCharacter* singleton = &player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return singleton; }
struct BGSSaveLoadGame {
    static BGSSaveLoadGame* GetSingleton() { static BGSSaveLoadGame save; return &save; }
};
bool ChutePlayerDriving() { return driving; }
bool ChutePlayerMounting() { return mounting; }
bhkCharacterController* GetCharCtrl(PlayerCharacter*) { return haveController ? &controller : nullptr; }
bool GetChuteAnimOverride() { return true; }
namespace LivingMount { constexpr UInt32 kJumpLoopGroup = 0xE4; }
bool IsChuteLoopGroup(UInt32 id) { return id == 0xE4 || (id >= 0xEC && id <= 0xEF); }
enum { kChuteAnimNone, kChuteAnimOpen };
constexpr UInt32 kAddr_AnimDataPlayGroup = 0x494740, kAddr_QueueAnimAction = 0x8A73E0;
constexpr UInt32 kAnimAction_Force_Script_Anim = 14;
UInt32 s_chuteAnimSet = kChuteAnimOpen, s_chuteAnimEpoch = 0;
bool s_chuteAnimPlaying = false;

template<class R>
R ThisCall(UInt32 address, BGSSaveLoadGame* save, PlayerCharacter* actor, UInt32 flags, int force) {
    static_assert(std::is_void_v<R>);
    assert(address == 0x84A690 && save == BGSSaveLoadGame::GetSingleton() && actor == singleton);
    assert(flags == 0x10000000 && force == 0); ++marks;
}
template<class R>
R ThisCall(UInt32 address, AnimData* animation, UInt32 group, int mode, UInt32 loops, UInt32 slot) {
    assert(address == kAddr_AnimDataPlayGroup && animation == process.animation);
    assert(group == 0x00E4 && mode == 1 && loops == 0xFFFFFFFF && slot == 0xFFFFFFFF);
    ++plays;
    animation->animGroupIDs[1] = group;
    animation->animSequence[1] = &sequence;
    if (onPlay) onPlay();
    return accept ? &sequence : nullptr;
}
template<class R>
R ThisCall(UInt32 address, PlayerCharacter* actor, UInt32 action, BSAnimGroupSequence* current) {
    static_assert(std::is_void_v<R>);
    assert(address == kAddr_QueueAnimAction && actor == singleton);
    assert(action == 14 && current == process.animation->animSequence[1]);
    ++queues;
    if (onQueue) onQueue();
}
void QueueAnimAction(PlayerCharacter* actor, int action, BSAnimGroupSequence* current) {
    ThisCall<void>(kAddr_QueueAnimAction, actor, UInt32(action), current);
}
''' + production + r'''

void reset() {
    initial = {}; replacement = {}; player = {}; process = {}; controller = {};
    singleton = &player; marks = plays = queues = altered = 0;
    driving = mounting = false; haveController = accept = true;
    s_chuteAnimSet = kChuteAnimOpen; ++s_chuteAnimEpoch;
    assert(!s_chuteAnimPlaying);
    onPlay = {}; onQueue = {};
}
void run() { MaintainChuteAnimation(&player, &controller); }
int main() {
    reset(); initial.animGroupIDs[1] = 0x04E4;
    run(); assert(plays == 1 && queues == 1 && altered == 1 && initial.animGroupIDs[1] == 0x00E4);
    run(); assert(plays == 1);
    for (UInt32 group : { 0xE4u, 0xECu, 0xEDu, 0xEEu, 0xEFu }) {
        reset(); initial.animGroupIDs[1] = group; run(); assert(!plays);
        initial.animGroupIDs[1] = group | 0x0400; run(); assert(plays == 1 && queues == 1);
    }
    reset(); controller.surfaceInfo.supportedState = 1; run(); assert(!plays);
    reset(); s_chuteAnimSet = kChuteAnimNone; run(); assert(!plays);
    reset(); accept = false; run(); assert(plays == 1 && !queues && !altered);
    reset(); onPlay = [] { ++s_chuteAnimEpoch; s_chuteAnimSet = kChuteAnimNone; };
    run(); assert(plays == 1 && !queues && !altered);
    reset(); onPlay = [] { process.animation = &replacement; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { singleton = nullptr; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { initial.animGroupIDs[1] = 7; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { initial.animSequence[1] = &replacementSequence; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { player.dead = true; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { controller.surfaceInfo.supportedState = 1; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { driving = true; };
    run(); assert(!queues && !altered);
    reset(); onPlay = [] { PlayChuteLoop(&player); };
    run(); assert(plays == 1 && queues == 1 && altered == 1);
    reset(); onQueue = [] { ++s_chuteAnimEpoch; };
    run(); assert(queues == 1 && !altered);
    std::puts("PASS: full-group selection, native arguments, release guards and callback invalidation");
}
'''

with tempfile.TemporaryDirectory(prefix="parachute-animation-") as temp:
    path = Path(temp)
    (path / "test.cpp").write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", str(path / "test.cpp"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)

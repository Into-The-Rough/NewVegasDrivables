"""Exercise Creature's AddTarget slot with a missing current spell on the AI thread."""
import argparse
from pathlib import Path
import re

from HookIntegrityHarness import block, compile_run

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
source = (root / 'drivables/VehicleHooks.cpp').read_text()
signature = re.search(r'typedef\s+bool\s*\(\s*__thiscall\s*\*\s*CreatureMagicTargetFn\b[^;]*;', source)
hook = block(source, 'static bool __fastcall CreatureMagicTargetHook(')

fixture = r'''
#include <cassert>
#include <cstdio>
#include <thread>
#ifndef _MSC_VER
#define __thiscall
#define __fastcall
#endif
using UInt32 = unsigned;
struct MagicItem { UInt32 GetType() { return 4; } };
struct MagicCaster {};
struct ActiveEffect { MagicItem* magicItem; };
struct TESForm { bool vehicle; };
struct Actor { TESForm* baseForm; UInt32 refID; MagicCaster magicCaster; };
struct MagicTarget { Actor* owner; Actor* GetActor() { return owner; } };

const auto mainThread = std::this_thread::get_id();
UInt32 GetCurrentThreadId() { return std::this_thread::get_id() == mainThread ? 1 : 2; }
static UInt32 s_mainThreadId = GetCurrentThreadId();
bool IsRegisteredVehicleActor(Actor* actor) {
    assert(GetCurrentThreadId() == s_mainThreadId);
    return actor->baseForm->vehicle;
}
bool IsWorkerVehicleBase(TESForm* base) { return base && base->vehicle; }
void Log(const char*, ...) { assert(GetCurrentThreadId() == s_mainThreadId); }
'''

checks = r'''
TESForm creature{false}, vehicle{true};
Actor dog{&creature, 1, {}}, car{&vehicle, 2, {}};
MagicTarget target{&dog}, shielded{&car};
MagicItem ability, other;
ActiveEffect effect{&ability}, orphan{nullptr};
unsigned calls;

bool Apply(MagicTarget* receiver, MagicItem* item, ActiveEffect* active, bool flag)
{
    MagicCaster* caster = receiver ? &receiver->owner->magicCaster : nullptr;
#ifdef _MSC_VER
    volatile auto slot = reinterpret_cast<CreatureMagicTargetFn>(CreatureMagicTargetHook);
    return slot(receiver, caster, item, active, flag);
#else
    return CreatureMagicTargetHook(receiver, nullptr, caster, item, active, flag);
#endif
}

bool __fastcall Previous(MagicTarget* receiver,
#ifdef _MSC_VER
    void*,
#endif
    MagicCaster* caster, MagicItem* item, ActiveEffect* active, bool flag)
{
    assert(receiver == &target && caster == &dog.magicCaster && active == &effect);
    assert(item == (flag ? &other : &ability));
    ++calls;
    if (flag) assert(Apply(&target, nullptr, &effect, false));
    return !flag;
}

void Exercise()
{
    calls = 0;
    assert(Apply(&target, nullptr, &effect, false));
    assert(calls == 1 && effect.magicItem == &ability);
    assert(!Apply(&target, &other, &effect, true));
    assert(calls == 3 && effect.magicItem == &ability);
    assert(Apply(&target, &ability, &effect, false));
    assert(!Apply(&target, nullptr, &orphan, false));
    assert(!Apply(&target, &ability, nullptr, false));
    assert(!Apply(nullptr, &ability, &effect, false));
    assert(!Apply(&shielded, &ability, &effect, false));
    assert(!Apply(&shielded, nullptr, &effect, false));
    assert(calls == 4);
}

int main()
{
    s_originalCreatureMagicTarget = reinterpret_cast<CreatureMagicTargetFn>(Previous);
    Exercise();
    std::thread(Exercise).join();
    s_originalCreatureMagicTarget = nullptr;
    assert(!Apply(&target, &ability, &effect, false));
    puts("creature magic: spell recovery, rejection, vehicle immunity and nested chaining passed");
}
'''

work = root / 'build/creature_magic_target' / ('native' if args.native else 'host')
code = '\n'.join([fixture, signature.group(), 'static CreatureMagicTargetFn s_originalCreatureMagicTarget;',
                  hook, checks])
for mode, output in compile_run(code, work, 'magic', args.native).items():
    print(mode, output.decode().strip())

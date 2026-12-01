#!/usr/bin/env python3
"""Compile the production holster body against the verified engine-call contract."""

import os
import re
from pathlib import Path
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
rider = (root / "drivables/RiderAnim.cpp").read_text()
core = (root / "Drivables.cpp").read_text()
process = (root / "nvse/GameProcess.h").read_text()


def function(text, signature):
    start = text.index(signature)
    opening = text.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


enum_start = process.index("enum AnimAction")
enum_end = process.index("};", enum_start) + 2
body = function(rider, "void HolsterCarDriverWeapon(Actor* pc)")
driver = function(rider, "static void HolsterSeatedRiderWeapon(Actor* pc, bool initial)")
assert ("IsPlayerRider(pc) && (s_cfg.transitionPack[0] || (!s_cfg.qualifiedForms"
        " && CarTransitionProfile::Supported(s_seatedRiderBaseLow))))") in " ".join(driver.split())
assert "else if (wantsOut) pc->SetWantsWeaponOut(false)" in driver
assert re.search(r"if \(!s_dbDrawn\)\s*\{?\s*HolsterSeatedRiderWeapon\(pc, false\)", rider)
assert "kCarTransitionHolsterTimeout" not in core
assert "car transition weapon holster forced" not in core

program = r'''
#include <cassert>
#include <cstdio>
#include <initializer_list>
#define __thiscall
using UInt32 = unsigned int;
struct BSAnimGroupSequence {};
struct Actor;
''' + process[enum_start:enum_end] + r'''
struct BaseProcess {
    bool wants = false, drawn = false;
    short action = kAnimAction_None;
    int intentWrites = 0, modelUpdates = 0, actionWrites = 0;
    bool GetWantsWeaponOut() { return wants; }
    void SetWantsWeaponOut(bool value) { wants = value; ++intentWrites; }
    short GetCurrentAction() { return action; }
    bool IsWeaponOut() { return drawn; }
    void SetWeaponOut(Actor*, bool value) {
        //ida 0x915d60 updates the drawn state and weapon presentation, not just intent
        drawn = value;
        ++modelUpdates;
    }
};
struct Actor { BaseProcess* baseProcess = nullptr; };
struct PlayerCharacter : Actor {
    static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
static void SetAnimAction(Actor* actor, UInt32 action, BSAnimGroupSequence* sequence) {
    assert(action == UInt32(kAnimAction_None) && !sequence);
    actor->baseProcess->action = kAnimAction_None;
    ++actor->baseProcess->actionWrites;
}
static void QueueAnimAction(Actor* actor, int action, BSAnimGroupSequence* sequence) { SetAnimAction(actor, UInt32(action), sequence); }
namespace RideContinuation {
    struct Token {};
    Token Capture(Actor*) { return {}; }
    bool Current(const Token&) { return true; }
}
''' + body + r'''
int main() {
    HolsterCarDriverWeapon(nullptr);
    HolsterCarDriverWeapon(&player);
    BaseProcess process;
    player.baseProcess = &process;
    Actor npc { &process };
    process.wants = process.drawn = true;
    process.action = kAnimAction_Reload;
    HolsterCarDriverWeapon(&npc);
    assert(process.wants && process.drawn && process.action == kAnimAction_Reload);
    int cases = 0;
    for (int action = kAnimAction_None; action <= kAnimAction_ReloadLoop; ++action) {
        bool weaponAction = action == kAnimAction_Equip_Weapon
            || action == kAnimAction_Unequip_Weapon || action == kAnimAction_Reload
            || action == kAnimAction_ReloadLoopStart || action == kAnimAction_ReloadLoopEnd
            || action == kAnimAction_ReloadLoop;
        for (bool wants : {false, true}) for (bool drawn : {false, true}) {
            process = {};
            process.wants = wants;
            process.drawn = drawn;
            process.action = action;
            HolsterCarDriverWeapon(&player);
            assert(!process.wants && !process.drawn);
            assert(process.action == (weaponAction ? kAnimAction_None : action));
            assert(process.intentWrites == int(wants));
            assert(process.modelUpdates == int(drawn));
            assert(process.actionWrites == int(weaponAction));
            HolsterCarDriverWeapon(&player);
            assert(process.intentWrites == int(wants) && process.modelUpdates == int(drawn)
                && process.actionWrites == int(weaponAction));
            ++cases;
        }
    }
    //iws releases a queued switch once drawn is false, then requests a redraw
    process = {};
    process.wants = true;
    process.action = kAnimAction_Equip_Weapon;
    HolsterCarDriverWeapon(&player);
    assert(!process.wants && !process.drawn && process.action == kAnimAction_None);
    assert(process.modelUpdates == 0);
    std::printf("PASS %d action/weapon-state combinations, repeat calls, null/npc guards, queued redraw\n", cases);
}
'''

with tempfile.TemporaryDirectory(prefix="drv-holster-contract-") as output:
    binary = str(Path(output) / "holster")
    flags = ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2"]
    if os.environ.get("SANITIZE"):
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
    subprocess.run(["g++", *flags, "-x", "c++", "-", "-o", binary], input=program,
                   text=True, check=True)
    subprocess.run([binary], check=True)
print("PASS fleet-only and drive-by call-site guards; no car holster wait")

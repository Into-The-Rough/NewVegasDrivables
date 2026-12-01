#!/usr/bin/env python3
"""Replay the live exhaust owner against the frozen core with native boundaries stubbed."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "78c93a79"


def namespace(source, name):
    start = source.index("namespace " + name)
    opening = source.index("{", start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


old = subprocess.check_output(
    ["git", "show", f"{BASELINE}:Drivables.cpp"], cwd=ROOT, text=True)
legacy = namespace(old, "ExhaustFx")
current = namespace((ROOT / "drivables/ExhaustFx.cpp").read_text(), "Drivables::ExhaustFx")
assert "void Update(State& state," in current and "void ResetScene(State& state," in current
assert "s_cur" not in current and "CoreState.h" not in current
assert subprocess.check_output(
    ["git", "show", f"{BASELINE}:drivables/ExhaustPresentation.h"], cwd=ROOT
) == (ROOT / "drivables/ExhaustPresentation.h").read_bytes()

prefix = r'''
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
using UInt8 = unsigned char;
struct Call {
    std::string kind;
    unsigned node;
    uint32_t value;
    bool operator==(const Call& other) const {
        return kind == other.kind && node == other.node && value == other.value;
    }
};
uint32_t Bits(float value) { uint32_t bits; std::memcpy(&bits, &value, 4); return bits; }
std::vector<Call> calls;
struct NiFixedString {
    std::string value;
    static NiFixedString Intern(const char* name) { calls.push_back({name, 0, 0}); return {name}; }
};
struct NiAVObject {
    unsigned id = 0;
    const char* name = "";
    std::vector<NiAVObject*> children;
    struct Transform { float scale = 1; } m_transformLocal;
    NiAVObject* Find(const char* wanted) {
        if (!std::strcmp(name, wanted)) return this;
        for (auto* child : children) if (auto* found = child->Find(wanted)) return found;
        return nullptr;
    }
    NiAVObject* GetObjectByName(NiFixedString* key) {
        calls.push_back({"lookup:" + key->value, id, 0});
        return Find(key->value.c_str());
    }
};
struct TESObjectREFR { NiAVObject* root = nullptr; };
UInt8* GetVehicleNode(TESObjectREFR* vehicle) {
    calls.push_back({"root", vehicle && vehicle->root ? vehicle->root->id : 0, 0});
    return vehicle ? (UInt8*)vehicle->root : nullptr;
}
void UpdateSceneObject(UInt8* value) {
    auto* node = (NiAVObject*)value;
    calls.push_back({"publish", node->id, Bits(node->m_transformLocal.scale)});
}
void Log(const char*, ...) { calls.push_back({"log", 0, 0}); }
#include "drivables/ExhaustFx.h"
namespace Legacy {
using namespace Drivables;
struct Session {
    ExhaustPresentation::State exhaustPresentation;
    UInt8* exhaustSceneRoot = nullptr;
    NiAVObject* exhaustSmoke[2] = {};
    NiAVObject* exhaustHeat[2] = {};
    bool exhaustSoot = false;
} banks[2];
Session* s_cur = &banks[0];
struct Config { float engineIdleRPM, engineRedlineRPM, topSpeed; bool motorcycle; } s_cfg;
struct Actions { float throttle, reverse; } s_actions;
float s_rpm, s_speed, s_dmgHpFrac;
bool s_engineOn;
namespace MotorcycleDramaFx {
void Reset(NiAVObject* root) { calls.push_back({"motorcycle-reset", root ? root->id : 0, 0}); }
}
LEGACY
}
CURRENT
using Drivables::ExhaustPresentation::Input;
using Drivables::ExhaustPresentation::State;
struct Rig {
    NiAVObject nodes[11];
    Rig(unsigned base, bool soot, bool pipes) {
        const char* names[] = {"root", "TireSmokeFL", "TireSmokeFR", "TireSmokeRL",
            "TireSmokeRR", "##Exhaust01", "##Exhaust02", "##ExhaustHeat01",
            "##ExhaustHeat02", "##ExhaustSoot01", "EngineSmoke"};
        for (unsigned i = 0; i < 11; ++i) { nodes[i].id = base + i; nodes[i].name = names[i]; }
        nodes[0].children = {&nodes[1], &nodes[3]};
        if (pipes) {
            nodes[5].children = {&nodes[2], &nodes[7]};
            nodes[6].children = {&nodes[4], &nodes[8]};
            nodes[0].children.push_back(&nodes[5]); nodes[0].children.push_back(&nodes[6]);
        }
        if (soot) {
            nodes[9].children = {&nodes[10]}; nodes[0].children.push_back(&nodes[9]);
        }
    }
};
struct World {
    Rig pipes{100, false, true}, soot{200, true, true}, bare{300, false, false};
    Rig* At(unsigned index) { return index == 0 ? &pipes : index == 1 ? &soot : &bare; }
};
unsigned ID(NiAVObject* node) { return node ? node->id : 0; }
std::vector<uint32_t> Policy(const State& s) {
    return {Bits(s.engineAge), Bits(s.startPulse), Bits(s.loadTransient), Bits(s.loadHold),
        Bits(s.limiterPuff), Bits(s.limiterTimer), Bits(s.previousLoad), Bits(s.pulsePhase),
        s.wasOn, s.wasRedlining};
}
void Compare(const Legacy::Session& a, const Drivables::ExhaustFx::State& b) {
    assert(Policy(a.exhaustPresentation) == Policy(b.presentation));
    assert(ID((NiAVObject*)a.exhaustSceneRoot) == ID((NiAVObject*)b.sceneRoot));
    assert(a.exhaustSoot == b.sooty);
    for (unsigned i = 0; i < 2; ++i) {
        assert(ID(a.exhaustSmoke[i]) == ID(b.smoke[i]));
        assert(ID(a.exhaustHeat[i]) == ID(b.heat[i]));
    }
}
void Compare(World& a, World& b) {
    for (unsigned r = 0; r < 3; ++r) for (unsigned n = 0; n < 11; ++n)
        assert(Bits(a.At(r)->nodes[n].m_transformLocal.scale)
            == Bits(b.At(r)->nodes[n].m_transformLocal.scale));
}
void SeedLegacy(const Input& input, bool motorcycle) {
    Legacy::s_cfg = {input.idleRPM, input.redlineRPM, input.topSpeed, motorcycle};
    Legacy::s_actions = {input.throttle, input.reverse};
    Legacy::s_rpm = input.rpm; Legacy::s_speed = input.speed;
    Legacy::s_dmgHpFrac = input.healthFraction; Legacy::s_engineOn = input.engineOn;
}
int main() {
    World oldWorld, newWorld;
    Drivables::ExhaustFx::State states[2];
    size_t checkedCalls = 0;
    for (unsigned frame = 0; frame < 4800; ++frame) {
        unsigned bank = (frame / 3) % 2, rig = (frame / 101) % 3;
        bool motorcycle = (frame / 29) % 2;
        auto* oldRoot = &oldWorld.At(rig)->nodes[0];
        auto* newRoot = &newWorld.At(rig)->nodes[0];
        if (frame % 173 == 0) oldRoot = newRoot = nullptr;
        TESObjectREFR oldVehicle{oldRoot}, newVehicle{newRoot};
        Input input;
        const float times[] = {0, .016f, 1.0f/30, .1f, .2f, -.01f};
        input.dt = times[frame % 6];
        if (frame % 431 == 0) input.dt = std::numeric_limits<float>::quiet_NaN();
        input.rpm = (frame % 100) * 90.0f;
        input.idleRPM = 800; input.redlineRPM = frame % 137 ? 6300 : 800;
        input.topSpeed = frame % 149 ? 3000 : 0;
        input.speed = ((int)(frame % 301) - 150) * 25.0f;
        input.throttle = (frame % 11) * .1f; input.reverse = (frame % 7) * .2f;
        input.healthFraction = (frame % 101) * .01f;
        input.engineOn = frame % 97 > 4;
        input.sooty = true;
        Legacy::s_cur = &Legacy::banks[bank];
        SeedLegacy(input, motorcycle);
        if (frame % 257 == 0) {
            Legacy::banks[bank] = Legacy::banks[1-bank]; states[bank] = states[1-bank];
        }
        if (frame % 311 == 0) { Legacy::banks[bank] = {}; states[bank] = {}; }
        bool reset = frame % 127 == 0;
        calls.clear();
        if (reset) Legacy::ExhaustFx::Reset((UInt8*)oldRoot);
        else Legacy::ExhaustFx::Update(frame % 283 ? &oldVehicle : nullptr, input.dt);
        auto expected = calls;
        calls.clear();
        if (reset) {
            Drivables::ExhaustPresentation::Reset(states[bank].presentation);
            if (motorcycle) Legacy::MotorcycleDramaFx::Reset(newRoot);
            Drivables::ExhaustFx::ResetScene(states[bank], (UInt8*)newRoot);
        }
        else Drivables::ExhaustFx::Update(states[bank], frame % 283 ? &newVehicle : nullptr, input);
        assert(calls == expected);
        checkedCalls += calls.size();
        for (unsigned i = 0; i < 2; ++i) Compare(Legacy::banks[i], states[i]);
        Compare(oldWorld, newWorld);
    }
    assert(checkedCalls > 10000);
    std::printf("PASS exhaust runtime: 4800 frames, %zu ordered native calls, two banks, root swaps, reset/copy and dt edges\n", checkedCalls);
}
'''

native = "--native" in sys.argv
work = ROOT / "build/core_to_5000/exhaust_fx"
if native:
    work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="exhaust-runtime-", dir=work if native else None) as temporary:
    cpp = Path(temporary) / "replay.cpp"
    cpp.write_text(prefix.replace("LEGACY", legacy).replace("CURRENT", current))
    for name, flags in [] if native else [
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        binary = Path(temporary) / name
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", *flags,
                        "-I", str(ROOT), str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    if native:
        def windows(path):
            return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()

        for name, flags in [("win32", ["/O2"]), ("win32_rtc", ["/Od", "/RTC1"])]:
            binary = Path(temporary) / (name + ".exe")
            bat = Path(temporary) / (name + ".bat")
            command = subprocess.list2cmdline([
                "cl", "/nologo", "/std:c++17", "/EHsc", *flags, "/I" + windows(ROOT),
                windows(cpp), "/Fe:" + windows(binary)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community'
                           '\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                           + command + '\nexit /b %errorlevel%\n')
            subprocess.run(["/mnt/c/Windows/System32/cmd.exe", "/c", windows(bat)],
                           cwd=temporary, check=True)
            subprocess.run([str(binary)], check=True)

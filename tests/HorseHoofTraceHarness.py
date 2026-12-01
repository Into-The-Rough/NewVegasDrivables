#!/usr/bin/env python3

from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
core = (root / "audio/CreatureSounds.cpp").read_text()
core = core.replace("0xAD8830", "kAddr_SoundPlay")
trace = (root / "drivables/HorseHoofTrace.cpp").read_text()
trace = "\n".join(line for line in trace.splitlines() if not line.startswith('#include "nvse/'))


def block(source, signature):
    start = source.index(signature)
    end, depth = source.index("{", start) + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


fixture = r'''
#include "HorseHoofTrace.h"
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <thread>
#include <strings.h>
#include <vector>
#define __fastcall
#define __thiscall
#define __cdecl
#define _stricmp strcasecmp
using UInt8 = unsigned char;
using UInt32 = std::uintptr_t;
constexpr unsigned kFormType_TESCreature = 43;
constexpr unsigned kFormType_TESSound = 13;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiNode { NiVector3 point; const NiVector3& WorldTranslate() { return point; } };
struct TESForm { unsigned typeID = kFormType_TESCreature; unsigned refID = 13; };
struct TESObjectREFR {
    unsigned refID = 42;
    TESForm* baseForm = nullptr;
    NiNode* node = nullptr;
    NiVector3 position;
    NiNode* GetRefNiNode() { return node; }
};
struct TESSound : TESForm {
    TESSound() { refID = 77; typeID = kFormType_TESSound; }
    const char* edid = "DrvHorseFootstep";
    const char* GetEditorID() { return edid; } };
TESSound foot;
bool haveSlot = true, inRange = true, resolve = true, accept = true;
TESForm* lookupForm = &foot;
unsigned formLookups = 0;
TESForm* LookupForm(UInt32 id) {
    assert(id == 0x55000C33); ++formLookups; return lookupForm;
}
std::atomic<unsigned> lookupCalls{0}, rangeCalls{0}, initCalls{0}, playCalls{0};
struct Sound {
    unsigned soundKey = ~0u;
    void SetPos(const NiVector3&) {}
    void SetNiNode(NiNode*) {}
    void Play();
};
using SoundHandle = Sound;
bool NativePlay(Sound* handle, bool) { ++playCalls; return handle->soundKey != ~0u && accept; }
void Sound::Play() { NativePlay(this, false); }
struct BSGameSound { enum { kFlag_UnkBit8 = 0x100, kFlag_3D = 2, kFlag_2D = 1 }; };
struct BSAudioManager {
    static BSAudioManager* Get() { static BSAudioManager manager; return &manager; }
    void InitSoundForm(Sound& handle, unsigned id, unsigned flags) {
        assert(id == foot.refID && flags == 0x102); ++initCalls;
        handle.soundKey = resolve ? 123 : ~0u;
    }
};
namespace HorseHoofAudio {
 void Bind(TESSound*) {}
 bool Initialize(unsigned, TESSound*, Sound&, unsigned) { return false; }
}
template<class T> T ThisCall(UInt32 address, TESForm*, unsigned slot) {
    assert(address == 0x5F92D0 && slot == 0); ++lookupCalls;
    return haveSlot ? &foot : nullptr;
}
template<class T> T CdeclCall(UInt32 address, TESSound*, float, float, float, float scale) {
    assert(address == 0x82ECA0 && scale == 1); ++rangeCalls; return inRange;
}
struct CallDetour {
    UInt32 target = 0;
    bool ReplaceCall(UInt32, UInt32) { return true; }
    UInt32 GetOverwrittenAddr() const { return target; }
};
void WriteRelCall(UInt32, UInt32) {}
std::vector<std::string> logs;
void Log(const char* fmt, ...) {
    char line[2048]; va_list args; va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args); va_end(args); logs.emplace_back(line);
}
namespace Drivables { const UInt32 kAddr_SoundPlay = (UInt32)NativePlay;
'''

checks = r'''
bool NativeRange(TESSound*, float, float, float, float) { ++rangeCalls; return inRange; }
std::atomic<unsigned> dispatchCalls{0};
TESObjectREFR nestedActor;
bool nest = false, otherSound = false;
void NativeDispatch(void*, TESObjectREFR*, float, float, void*) {
    using namespace HorseHoofTrace;
    ++dispatchCalls;
    if (nest) {
        nest = false;
        Dispatch(nullptr, nullptr, &nestedActor, 0, 0.1f, nullptr);
    }
    TESSound other; other.edid = "UnrelatedSound";
    if (Range(otherSound ? &other : &foot, 0, 0, 0, 1)) {
        Sound handle; handle.soundKey = resolve ? 123 : ~0u;
        Play(&handle, nullptr, false);
    }
}
int main() {
    using namespace HorseHoofTrace;
    TESForm base;
    NiNode node; node.point.x = 10;
    TESObjectREFR actor; actor.baseForm = &base; actor.node = &node;
    Playback result;
    auto attempt = [&](Outcome expected) {
        bool handled = Drivables::PlayCreatureSound(&actor, 0, true, false, &result);
        assert(result.outcome == expected);
        return handled;
    };
    base.typeID = 0;
    assert(!attempt(kInvalidActor) && lookupCalls == 0);
    base.typeID = kFormType_TESCreature;
    haveSlot = false;
    assert(!attempt(kMissingSlot) && initCalls == 0); haveSlot = true;
    actor.node = nullptr;
    assert(!attempt(kNoNode) && rangeCalls == 0); actor.node = &node;
    inRange = false;
    assert(attempt(kOutOfRange) && initCalls == 0 && playCalls == 0); inRange = true;
    resolve = false;
    assert(!attempt(kUnresolved) && playCalls == 0); resolve = true;
    accept = false;
    assert(attempt(kRejected) && playCalls == 1); accept = true;
    assert(attempt(kQueued) && playCalls == 2);
    assert(result.form == 77 && result.key == 123 && result.nodeOffset == 10);

    Drivables::BindHorseHoofSound(0xFF);
    assert(!Drivables::s_horseHoofSound && formLookups == 0);
    lookupForm = nullptr;
    Drivables::BindHorseHoofSound(0x55);
    assert(!Drivables::s_horseHoofSound);
    lookupForm = &base;
    Drivables::BindHorseHoofSound(0x55);
    assert(!Drivables::s_horseHoofSound);
    lookupForm = &foot;
    Drivables::BindHorseHoofSound(0x55);
    assert(Drivables::s_horseHoofSound == &foot && formLookups == 3);
    logs.clear();

    //the runtime failure must not stop direct hoof playback or touch the creature slot.
    haveSlot = false;
    unsigned oldLookups = lookupCalls;
    unsigned oldPlays = playCalls;
    assert(Drivables::PlayCreatureSoundForm(&actor, Drivables::s_horseHoofSound,
        true, false, &result));
    assert(result.outcome == kQueued && playCalls == oldPlays + 1);
    assert(lookupCalls == oldLookups && formLookups == 3);
    actor.node = nullptr;
    unsigned oldInit = initCalls, oldRange = rangeCalls;
    assert(!Drivables::PlayCreatureSoundForm(&actor, &foot, true, false, &result));
    assert(result.outcome == kNoNode && initCalls == oldInit && rangeCalls == oldRange);
    actor.node = &node;
    assert(!Drivables::PlayCreatureSoundForm(&actor, nullptr, true, false, &result));
    assert(result.outcome == kMissingSound && initCalls == oldInit);
    foot.typeID = kFormType_TESCreature;
    assert(!Drivables::PlayCreatureSoundForm(&actor, &foot, true, false, &result));
    assert(result.outcome == kMissingSound && initCalls == oldInit);
    foot.typeID = kFormType_TESSound;
    assert(!Drivables::PlayCreatureSoundForm(nullptr, &foot, true, false, &result));
    assert(result.outcome == kInvalidActor && initCalls == oldInit);
    assert(Drivables::PlayCreatureSoundForm(&actor, &foot, true, false, &result));

    s_installed = true;
    s_dispatch.target = (UInt32)NativeDispatch;
    s_range.target = (UInt32)NativeRange;
    s_play.target = (UInt32)NativePlay;
    Frame(0, actor.refID, 3, 1, true, false, 0, {}, 0.25f);
    nestedActor.refID = 43;
    Frame(1, nestedActor.refID, 3, 1, true, false, 0, {}, 0.25f);
    nest = true;
    Dispatch(nullptr, nullptr, &actor, 0, 0.1f, nullptr);
    assert(dispatchCalls == 2 && s_context == nullptr);
    assert(s_slots[0].nativeQueued == 1 && s_slots[1].nativeQueued == 1);
    otherSound = true;
    Dispatch(nullptr, nullptr, &actor, 0, 0.1f, nullptr);
    assert(s_slots[0].nativeQueued == 1); otherSound = false;
    inRange = false;
    Dispatch(nullptr, nullptr, &actor, 0, 0.1f, nullptr);
    assert(s_slots[0].nativeRange == 1); inRange = true;
    resolve = false;
    Dispatch(nullptr, nullptr, &actor, 0, 0.1f, nullptr);
    assert(s_slots[0].nativeUnresolved == 1); resolve = true;
    accept = false;
    Dispatch(nullptr, nullptr, &actor, 0, 0.1f, nullptr);
    assert(s_slots[0].nativeRejected == 1); accept = true;
    assert(s_slots[0].nativeTriggers == 4);

    assert(logs.empty());
    for (unsigned i = 0; i < 6; ++i)
        Frame(0, actor.refID, 236, 1, true, false, 1, result, 0.25f);
    assert(logs.empty());
    Frame(0, actor.refID, 236, 1, true, false, 1, result, 0.25f);
    assert(logs.size() == 1);
    assert(logs.back().find("contacts 7; direct queued 7") != std::string::npos);
    assert(logs.back().find("triggers 4 queued 1 rejected 1 unresolved 1 range 1") != std::string::npos);
    assert(s_slots[0].nativeTriggers == 0 && s_slots[0].direct[kQueued] == 0);
    Frame(0, actor.refID, 236, 1, false, true, 0, {}, 0.25f);
    Reset(actor.refID);
    assert(logs.back().find("reset") != std::string::npos);
    assert(logs.back().find("ground 0 blocked 1 contacts 0") != std::string::npos);
    unsigned oldCalls = dispatchCalls;
    Dispatch(nullptr, nullptr, &actor, 0, 0.1f, nullptr);
    assert(dispatchCalls == oldCalls + 1 && s_slots[0].nativeTriggers == 0);
    Frame(kSlots, actor.refID, 236, 1, true, false, 1, result, 1);
    Frame(0, 0, 236, 1, true, false, 1, result, 1);
    assert(s_slots[0].actor == 0);

    Reset(nestedActor.refID);
    Frame(0, actor.refID, 3, 1, true, false, 0, {}, 0.25f);
    Frame(1, nestedActor.refID, 3, 1, true, false, 0, {}, 0.25f);
    auto worker = [](TESObjectREFR* horse) {
        for (unsigned i = 0; i < 200; ++i)
            Dispatch(nullptr, nullptr, horse, 0, 0.1f, nullptr);
        assert(s_context == nullptr);
    };
    std::thread first(worker, &actor), second(worker, &nestedActor);
    first.join(); second.join();
    assert(s_slots[0].nativeQueued == 200 && s_slots[1].nativeQueued == 200);
    std::puts("PASS production hoof playback outcomes, native chaining/reentry, filtering, summary cadence and lifecycle");
}
'''

source = (fixture + block(core, "static bool PlayCreatureSoundForm(")
          + "\n" + block(core, "bool PlayCreatureSound(")
          + "\nstatic TESSound* s_horseHoofSound = nullptr;\n"
          + block(core, "void BindHorseHoofSound(") + "\n}\n" + trace + checks)
with tempfile.TemporaryDirectory(prefix="horse-hoof-trace-") as directory:
    path = Path(directory)
    (path / "trace.cpp").write_text(source)
    for name, flags in (
        ("release", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ):
        exe = path / name
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra",
                        *flags, "-pthread", "-I", str(root / "drivables"), str(path / "trace.cpp"),
                        "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

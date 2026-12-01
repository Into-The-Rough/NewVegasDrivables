"""Exercise production camera launch/lifecycle bodies with native ownership seams."""

from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/MissileCamera.cpp").read_text()
body = source[source.index("\tstatic bool OwnsTime("):source.index("\tbool View(")]
body = body.replace("std::rand()", "ChanceRng::Next()")

prefix = r'''
#include "camera/MissileCameraPolicy.h"
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cassert>
#include <cstring>
#include <limits>
using UInt32 = uint32_t;
struct NiAVObject {};
struct NiVector3 { float x, y, z; };
struct VATSCameraData {
    int mode = 0;
    static VATSCameraData* Get() { static VATSCameraData data; return &data; }
};
template<class... T> void Log(const char*, T...) {}
void ThisCall(UInt32, NiAVObject** slot, NiAVObject* value) { *slot = value; }
float currentTime = 1, targetTime = 1;
int timeWrites = 0;
struct TimeGlobal {
    float lastSecondsPassed = .016f;
    static TimeGlobal* Get() { static TimeGlobal time; return &time; }
};
template<class R> R ThisCall(UInt32 address, TimeGlobal* timer, float value, char immediate) {
    assert(address == 0xAA4DB0 && timer == TimeGlobal::Get() && immediate == 1);
    currentTime = targetTime = value;
    ++timeWrites;
}
namespace ChanceRng {
    int calls = 0, roll = RAND_MAX;
    int Next() { ++calls; return roll; }
}
namespace ShipWeapons {
    struct Shot { UInt32 refID = 0, serial = 0; };
    struct FlightTelemetry { Shot shot; bool active = false, impacted = false; };
    FlightTelemetry current{{101, 1}, true, false};
    Shot requested;
    int reads = 0;
    bool available = true;
    bool Telemetry(UInt32 source, FlightTelemetry& result, Shot selected) {
        ++reads;
        requested = selected;
        result = current;
        return available && source == 77 && selected.refID == current.shot.refID
            && selected.serial == current.shot.serial;
    }
}
namespace Drivables {
    namespace RideControls {
        enum class Action { Jump };
        bool jumpHeld = false;
        bool Held(Action) { return jumpHeld; }
    }
    namespace Hints {
        const char* used = nullptr;
        int uses = 0;
        void Used(const char* id) { used = id; ++uses; }
    }
}
namespace MissileCamera {
    constexpr UInt32 kNiPointerAssign = 0;
    constexpr const char* kRigPath = "native donor";
    constexpr UInt32 kSetTimeMultiplier = 0xAA4DB0;
    const uintptr_t kTimeMultiplierCurrent = reinterpret_cast<uintptr_t>(&currentTime);
    const uintptr_t kTimeMultiplierTarget = reinterpret_cast<uintptr_t>(&targetTime);
    constexpr float kTimeTolerance = .0001f;
    static NiAVObject* s_rig = nullptr;
    static MissileCameraPolicy::State s_state;
    static ShipWeapons::Shot s_shot;
    static UInt32 s_sourceID = 0;
    static bool s_viewValid = false;
    static bool s_timeOwned = false;
    static float s_restoreTime = 1;
    static NiVector3 s_right{1, 0, 0};
    int loads = 0;
    bool loadSucceeds = true, sampleSucceeds = true;
    bool LoadRig() {
        ++loads;
        static NiAVObject rig;
        s_rig = loadSucceeds ? &rig : nullptr;
        return loadSucceeds;
    }
    bool Sample(const ShipWeapons::FlightTelemetry&) {
        s_viewValid = s_rig && sampleSucceeds;
        return s_viewValid;
    }
    void Reset(const char*);
'''

suffix = r'''
}
using namespace MissileCamera;
void Check(bool ok, const char* name) {
    if (!ok) { std::printf("FAIL %s\n", name); std::abort(); }
    std::printf("PASS %s\n", name);
}
int main() {
    using ShipWeapons::Shot;
    const Shot first{101, 1}, second{102, 2};
    OnLaunch(77, first, 0);
    Check(!Active() && !loads && !ChanceRng::calls, "0% does not load or roll");
    OnLaunch(77, first, .5f);
    for (int i = 0; i < 30; ++i) Update(77, .016f, true);
    Check(!Active() && !loads && ChanceRng::calls == 1,
        "rejected launch rolls once and cannot retry each frame");
    OnLaunch(77, first, 1);
    Check(Active() && s_shot.refID == first.refID && loads == 1,
        "100% follows immediately at launch");
    Check(currentTime == .1f && targetTime == .1f && s_timeOwned && timeWrites == 1,
        "successful follow requests immediate 10% native time");
    OnLaunch(77, second, 1);
    Check(s_shot.serial == first.serial && loads == 1,
        "salvo leaves current missile pinned");
    Update(77, .1f, true);
    ShipWeapons::current.active = false;
    ShipWeapons::current.impacted = true;
    Update(77, .016f, true);
    for (int i = 0; i < 40; ++i) Update(77, .016f, true);
    Check(!Active() && !s_rig && s_state.phase == MissileCameraPolicy::kOff,
        "impact return releases camera without arming another rocket");
    Check(currentTime == 1 && targetTime == 1 && !s_timeOwned && timeWrites == 2,
        "impact return restores the captured time exactly once");
    ShipWeapons::current = {second, true, false};
    OnLaunch(77, second, 1);
    Check(Active() && ShipWeapons::requested.refID == second.refID
        && ShipWeapons::requested.serial == second.serial,
        "new launch selects exact new token rather than oldest active shot");
    Update(77, .016f, false);
    Update(77, .016f, true);
    Check(!Active() && !s_rig && !s_sourceID,
        "menu cancellation cannot reacquire an airborne missile on close");
    Check(currentTime == 1 && !s_timeOwned, "menu interruption restores time");
    int priorLoads = loads;
    OnLaunch(0, second, 1);
    OnLaunch(77, {102, 0}, 1);
    OnLaunch(77, {0, 2}, 1);
    VATSCameraData::Get()->mode = 1;
    OnLaunch(77, second, 1);
    VATSCameraData::Get()->mode = 0;
    Check(!Active() && loads == priorLoads, "invalid tokens and native VATS do not load the rig");
    loadSucceeds = false;
    OnLaunch(77, second, 1);
    Check(!Active() && !s_rig && !s_sourceID, "failed model load leaves no pending follow");
    loadSucceeds = true;
    ShipWeapons::available = false;
    OnLaunch(77, second, 1);
    Check(!Active() && !s_rig && !s_sourceID, "removed launch releases loaded rig");
    ShipWeapons::available = true;
    sampleSucceeds = false;
    OnLaunch(77, second, 1);
    Check(!Active() && !s_rig && !s_sourceID, "invalid initial pose releases ownership");
    sampleSucceeds = true;
    ChanceRng::roll = 0;
    OnLaunch(77, second, .5f);
    Check(Active(), "successful fractional chance follows");
    Update(88, .016f, true);
    Check(!Active() && !s_rig, "hull ownership change releases automatic follow");
    Check(currentTime == 1 && !s_timeOwned, "hull change restores time");
    for (float step : {1.0f / 30, 1.0f / 60, 1.0f / 120}) {
        OnLaunch(77, second, 1);
        float wallTime = 0, gameTime = 0;
        while (wallTime < .13f) {
            TimeGlobal::Get()->lastSecondsPassed = step;
            float gameStep = step * currentTime;
            gameTime += gameStep;
            Update(77, gameStep, true);
            wallTime += step;
        }
        Check(s_state.weight == 1 && gameTime < .02f,
            "camera enters in real time while missile advances at one tenth speed");
        ShipWeapons::current.active = false;
        ShipWeapons::current.impacted = true;
        Update(77, step * currentTime, true);
        Check(s_state.phase == MissileCameraPolicy::kImpact && currentTime == .1f,
            "slow time remains through the brief impact hold");
        float holdTime = 0;
        while (s_state.phase == MissileCameraPolicy::kImpact && holdTime < 1) {
            Update(77, step * currentTime, true);
            holdTime += step;
        }
        Check(holdTime >= .16f && holdTime < .16f + step * 1.1f && currentTime == 1,
            "impact hold releases time on real-time return boundary");
        Reset("test complete");
        ShipWeapons::current = {second, true, false};
    }
    TimeGlobal::Get()->lastSecondsPassed = .016f;
    currentTime = targetTime = .5f;
    int writesBefore = timeWrites;
    OnLaunch(77, second, 1);
    Check(Active() && !s_timeOwned && timeWrites == writesBefore,
        "another effect's slow clock is left alone");
    currentTime = targetTime = 1;
    Reset("foreign effect expired");
    Check(currentTime == 1 && timeWrites == writesBefore,
        "camera cannot resurrect another effect's expired slowdown");
    OnLaunch(77, second, 1);
    writesBefore = timeWrites;
    currentTime = targetTime = .25f;
    Update(77, .004f, true);
    Check(!Active() && !s_timeOwned && timeWrites == writesBefore && currentTime == .25f,
        "another time writer wins without a restore overwrite");
    currentTime = targetTime = 1;
    OnLaunch(77, second, 1);
    writesBefore = timeWrites;
    VATSCameraData::Get()->mode = 1;
    Update(77, .0016f, true);
    Check(!Active() && !s_timeOwned && timeWrites == writesBefore && currentTime == .1f,
        "native VATS takes ownership even when it chooses the same multiplier");
    VATSCameraData::Get()->mode = 0;
    currentTime = targetTime = 1;
    for (float invalid : {0.0f, -.1f, .21f, std::numeric_limits<float>::quiet_NaN()}) {
        OnLaunch(77, second, 1);
        TimeGlobal::Get()->lastSecondsPassed = invalid;
        Update(77, .0016f, true);
        Check(!Active() && currentTime == 1 && !s_timeOwned,
            "invalid real frame time restores and clears the camera");
    }
    TimeGlobal::Get()->lastSecondsPassed = .016f;
    OnLaunch(77, second, 1);
    Reset("world-reset");
    writesBefore = timeWrites;
    Reset("second cleanup");
    Check(!Active() && currentTime == 1 && !s_timeOwned && timeWrites == writesBefore,
        "world reset restores once and repeated cleanup stays inert");
    ShipWeapons::current = {second, true, false};
    OnLaunch(77, second, 1);
    Update(77, .016f, true);
    Check(Active() && !Drivables::Hints::uses, "following a missile learns nothing");
    Drivables::RideControls::jumpHeld = true;
    Update(77, .016f, true);
    Check(s_state.phase == MissileCameraPolicy::kReturn && Drivables::Hints::uses == 1
        && !strcmp(Drivables::Hints::used, "air.misscam"), "skipping the camera learns its hint");
    Update(77, .016f, true);
    Check(Drivables::Hints::uses == 1, "the skip learns once, not every held frame");
    Drivables::RideControls::jumpHeld = false;
    Reset("skip test complete");
}
'''

with tempfile.TemporaryDirectory(prefix="drivables-missile-camera-launch-") as work:
    cpp = Path(work) / "launch.cpp"
    binary = Path(work) / "launch"
    cpp.write_text(prefix + body + suffix)
    subprocess.run([
        "g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer", "-fno-pie", "-no-pie", "-I", str(ROOT),
        str(cpp), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)

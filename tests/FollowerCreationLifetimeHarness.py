#!/usr/bin/env python3
"""Replay follower creation and real continuation code at the placement boundary.

The complete established-follower body is checked against the frozen baseline,
but is not executed here. Caller tests compile their actual abort fragments;
the full numerical boat/physics owners remain covered by their existing suites.
Lifecycle tests execute actual revision statements, not whole mount/reset flows.
"""
from pathlib import Path
import argparse
import re
import subprocess

from HookIntegrityHarness import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
BASE = "ce063712"
WORK = ROOT / "build/follower_lifetime_tests"


def frozen(path):
    return subprocess.check_output(
        ["git", "show", BASE + ":" + path], cwd=ROOT, text=True
    )


def normal(source):
    return re.sub(r"\s*([^\w\s])\s*", r"\1", re.sub(r"\s+", " ", source)).strip()


def source_parts():
    core = (ROOT / "Drivables.cpp").read_text()
    physics = (ROOT / "drivables/HavokPhysics.cpp").read_text()
    boat = (ROOT / "drivables/BoatRuntime.cpp").read_text()
    old_core = frozen("Drivables.cpp")
    old = block(frozen("drivables/HavokPhysics.cpp"), "void HkFollowerUpdate(")
    new = block(physics, "bool HkFollowerUpdate(")
    anchor = "\n\t\tTESForm* f = LookupForm(s_hkFollowID);"
    assert old.count(anchor) == new.count(anchor) == 1
    old_prefix, old_tail = old.split(anchor)
    new_prefix, new_tail = new.split(anchor)
    expected_tail = old_tail.replace("return;", "return true;")
    assert normal(new_tail.removesuffix("\n\t\treturn true;\n\t}")) == normal(expected_tail.removesuffix("\n\t}")), (
        "established-follower body changed beyond its boolean return contract"
    )
    assert "RideContinuation" not in new_tail
    for name in ("Capture", "Current"):
        marker = ("RideContinuation::Token RideContinuation::" if name == "Capture"
                  else "bool RideContinuation::") + name + "("
        assert normal(block(core, marker)) == normal(block(old_core, marker)), "existing global token changed"
    continuation = "\n".join(block(core, marker) for marker in (
        "RideContinuation::Token RideContinuation::Capture(",
        "bool RideContinuation::Current(",
        "RideContinuation::PlayerToken RideContinuation::CapturePlayer(",
        "bool RideContinuation::CurrentPlayer(",
    ))
    generation = "++s_playerRideGeneration;"
    start = block(core, "static void StartDriving(TESObjectREFR* veh, bool resume)")
    stop = block(core, "static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,")
    reset = block(core, "void OnWorldReset(bool loadingSave)")
    assert core.count(generation) == 3
    for lifecycle in (start, stop, reset):
        assert lifecycle.count(generation) == 1
    assert start.index(generation) < start.index("RestoreDriverSway();")
    assert start.index(generation) > start.index("VehicleAddonRig::CanMount")
    assert stop.index(generation) < stop.index("IndustrialControls::Stop")
    assert reset.index(generation) < reset.index("RiderJourneys::Reset")
    scoped = r"if \((s_cur == &s_playerSession)\) \{?\s*\+\+s_playerRideGeneration;"
    start_revision = re.search(scoped, start)
    stop_revision = re.search(r"if \((playerSession)\) \{?\s*\+\+s_playerRideGeneration;", stop)
    assert start_revision and stop_revision
    assert "const bool playerSession = s_cur == &s_playerSession;" in stop
    legacy_start = "++s_cycleAPGeneration;"
    assert legacy_start in start and legacy_start in stop and legacy_start in reset
    lifecycle = """
void RevisionStart() { START ++s_cycleAPGeneration; }
void RevisionStop() { const bool playerSession = s_cur == &s_playerSession; STOP ++s_cycleAPGeneration; }
void RevisionReset() { RESET ++s_cycleAPGeneration; }
""".replace("START", f"if ({start_revision[1]}) {generation}").replace(
        "STOP", f"if ({stop_revision[1]}) {generation}").replace("RESET", generation)
    pose = block(core, "static VehicleStepPose ApplyVehicleStepPose(")
    step = block(core, "static bool VehicleStep(")
    boat_step = block(boat, "bool BoatRuntime::Step(")
    selector = block(core, "static bool StepBoat(")
    advance = block(core, "static bool AdvanceDrivingPhysics(")
    passive = block(core, "bool UpdatePassiveVehiclePhysics(")
    update = block(core, "static void UpdateDriving(float dt)")
    pose_guard = re.search(
        r"if \(!HkFollowerUpdate\(veh, dt\)\) \{.*?\n\t\t\}", pose, re.S
    )
    assert pose_guard
    assert "continuation = false;" in pose_guard.group()
    assert pose.index(pose_guard.group()) < pose.index("HkShiftMotorcycleAirWeight")
    assert step.index("if (!pose.continuation) return false;") < step.index("PresentVehicleStepWheels")
    assert "return StepBoat(veh, dt, throttle, steerInput);" in step
    assert "return BoatRuntime::Step(" in selector
    boat_guard = "if (!HkFollowerUpdate(veh, dt)) return false;"
    assert boat_guard in boat_step
    assert boat_step.index(boat_guard) < boat_step.index("HkPoseVehicle(veh);")
    assert boat_step.index(boat_guard) < boat_step.index("state.logTime -= dt;")
    assert boat_step.index(boat_guard) < boat_step.index("state.propAngle =")
    assert boat_step.index(boat_guard) < boat_step.index('NiFixedString::Intern("BoatPropeller")')
    assert "if (!VehicleStep(veh, pc, dt, throttle, serviceBrake, handbrake, boost, steer)) return false;" in advance
    assert "else if (!VehicleStep(veh, PlayerCharacter::GetSingleton(), dt, 0, 0, 0, false, 0)) return false;" in passive
    assert "if (!AdvanceDrivingPhysics(frame, controls, bailout)) return;" in update
    assert passive.index("else if (!VehicleStep") < passive.index("UpdateRunOver")
    assert update.index("if (!AdvanceDrivingPhysics") < update.index("PresentDriving", update.index("if (!AdvanceDrivingPhysics"))
    new_prefix = new_prefix + "\n\t\t++establishedVisits;\n\t\treturn true;\n\t}\n"
    old_prefix = old_prefix.replace("void HkFollowerUpdate(", "void LegacyFollower(")
    old_prefix += "\n\t\t++establishedVisits;\n\t}\n"
    return continuation, lifecycle, new_prefix, old_prefix, pose_guard.group(), boat_guard


PREFIX = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#ifdef _MSC_VER
using UInt32 = unsigned long;
static_assert(sizeof(UInt32) == 4);
#else
using UInt32 = std::uint32_t;
#define __cdecl
#endif
struct AnimData {};
unsigned getterReads = 0, resolverReads = 0;
struct BaseProcess {
    AnimData* animation = nullptr;
    AnimData* GetAnimData() { ++getterReads; return animation; }
};
struct Vec { float x = 0, y = 0, z = 0; };
struct TESForm { UInt32 refID = 0; };
struct TESObjectREFR : TESForm {
    Vec rotation;
    bool actor = true;
    bool IsActor() const { return actor; }
};
struct Actor : TESObjectREFR { BaseProcess* baseProcess = nullptr; };
struct PlayerCharacter : Actor {
    AnimData* animData1stPerson = nullptr;
    static PlayerCharacter* GetSingleton() { return nullptr; }
};
CONTINUATION_HEADER
namespace Drivables {
struct Config { bool havokDrive = false; UInt32 proxyLow = 1; };
struct Bank {
    Config cfg;
    UInt32 proxy = 0, follower = 0, vehRefID = 77;
    float cooldown = 0;
    bool driving = true, driveActive = true;
} s_playerSession, other;
Bank* s_cur = &s_playerSession;
unsigned s_cycleAPGeneration = 0, s_playerRideGeneration = 0;
#define s_cfg (s_cur->cfg)
#define s_hkProxyID (s_cur->proxy)
#define s_hkFollowID (s_cur->follower)
#define s_hkFollowCd (s_cur->cooldown)
#define s_vehRefID (s_cur->vehRefID)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
Actor vehicle, replacedVehicle;
AnimData animation, replacementAnimation;
BaseProcess process, replacementProcess;
TESObjectREFR result;
TESForm proxy;
TESObjectREFR* resolved = &vehicle;
bool proxyAvailable = true, nullResult = false, poisonedResult = false;
unsigned action = 0, calls = 0, logs = 0, establishedVisits = 0, staleTails = 0;
std::vector<unsigned> trace;
TESForm* LookupForm(UInt32 id)
{
    ++resolverReads;
    if (id == 1) return proxyAvailable ? &proxy : nullptr;
    return resolved && resolved->refID == id ? resolved : nullptr;
}
TESObjectREFR* ResolveVehicleRef(UInt32 id)
{
    return static_cast<TESObjectREFR*>(LookupForm(id));
}
UInt32 SiblingFormID(TESObjectREFR* ref, UInt32 low)
{
    assert(ref == &vehicle);
    return low;
}
void Log(const char*, ...)
{
    assert(s_hkFollowID == result.refID);
    assert(std::fabs(result.rotation.z - (vehicle.rotation.z - 1.57079633f)) < .000001f);
    ++logs;
    trace.push_back(3);
}
CONTINUATION
LIFECYCLE
void Callback()
{
    switch (action) {
    case 0: break;
    case 1: RevisionStop(); s_cur->driving = false; s_cur->vehRefID = 0; break;
    case 2: RevisionStop(); RevisionStart(); break;
    case 3: RevisionReset(); break;
    case 4: s_cur = &other; break;
    case 5: resolved = &replacedVehicle; break;
    case 6: vehicle.baseProcess = &replacementProcess; break;
    case 7: process.animation = &replacementAnimation; break;
    case 8: s_cur->driving = !s_cur->driving; break;
    case 9: s_cur->driveActive = !s_cur->driveActive; break;
    case 10: s_cur->vehRefID = 88; break;
    case 11: {
        Bank* saved = s_cur; s_cur = &other; RevisionStart(); s_cur = saved; break;
    }
    case 12: {
        Bank* saved = s_cur; s_cur = &other; RevisionStop(); s_cur = saved; break;
    }
    case 13: resolved = nullptr; break;
    case 14: RevisionReset(); RevisionStart(); break;
    case 15: process.animation = &replacementAnimation; break;
    case 16: vehicle.baseProcess = nullptr; break;
    case 17: s_hkProxyID = 123; break;
    case 18: s_hkFollowID = 100; break;
    default: assert(false);
    }
}
TESObjectREFR* __cdecl Place(TESObjectREFR* anchor, TESForm* base,
    UInt32 count, UInt32 distance, UInt32 direction, float health)
{
    assert(anchor == &vehicle && base == &proxy);
    assert(count == 1 && distance == 0 && direction == 0 && health == 0);
    assert(s_hkFollowCd == .75f && !s_hkFollowID);
    trace.push_back(1);
    ++calls;
    Callback();
    trace.push_back(2);
    return nullResult ? nullptr : poisonedResult ? reinterpret_cast<TESObjectREFR*>(std::uintptr_t(1)) : &result;
}
const std::uintptr_t kAddr_PlaceAtMe = reinterpret_cast<std::uintptr_t>(&Place);
FOLLOWER
LEGACY
struct VehicleStepPose { float yaw = 0; bool continuation = true; };
VehicleStepPose PoseFragment(TESObjectREFR* veh, float dt)
{
    VehicleStepPose pose;
    POSE_GUARD
    ++staleTails;
    return pose;
}
bool BoatFragment(TESObjectREFR* veh, float dt)
{
    BOAT_GUARD
    ++staleTails;
    return true;
}
bool VehicleStepFragment(TESObjectREFR* veh, float dt, bool boat)
{
    if (boat) return BoatFragment(veh, dt);
    auto pose = PoseFragment(veh, dt);
    if (!pose.continuation) return false;
    ++staleTails;
    return true;
}
bool PhysicsFragment(TESObjectREFR* veh, float dt, bool boat)
{
    if (!VehicleStepFragment(veh, dt, boat)) return false;
    ++staleTails;
    return true;
}
void UpdateFragment(TESObjectREFR* veh, float dt, bool boat)
{
    if (!PhysicsFragment(veh, dt, boat)) return;
    ++staleTails;
}
bool PassiveFragment(TESObjectREFR* veh, float dt, bool boat)
{
    if (!VehicleStepFragment(veh, dt, boat)) return false;
    ++staleTails;
    return true;
}
void Reset()
{
    s_playerSession = {}; other = {}; s_cur = &s_playerSession;
    s_cycleAPGeneration = s_playerRideGeneration = 0;
    vehicle = {}; replacedVehicle = {}; result = {};
    vehicle.refID = replacedVehicle.refID = 77;
    vehicle.rotation.z = 2;
    result.refID = 99; result.rotation.z = -42;
    process.animation = &animation; replacementProcess.animation = &animation;
    vehicle.baseProcess = &process;
    resolved = &vehicle; proxyAvailable = true; nullResult = false; poisonedResult = false;
    action = calls = logs = establishedVisits = staleTails = getterReads = resolverReads = 0;
    trace.clear();
}
void Unpublished()
{
    assert(s_playerSession.follower == (action == 18 ? 100u : 0u) && !other.follower && !logs);
    assert(result.rotation.z == -42);
    assert(trace == std::vector<unsigned>({1, 2}));
}
}
'''

CASES = r'''
int main()
{
    using namespace Drivables;
    unsigned cases = 0;
    for (unsigned mode = 0; mode < 2; ++mode) {
        for (unsigned a = 0; a <= 18; ++a) {
            Reset(); action = a; nullResult = mode != 0;
            const bool valid = a == 0 || a == 11 || a == 12;
            const bool continued = HkFollowerUpdate(&vehicle, .016f);
            assert(continued == valid && calls == 1 && !establishedVisits);
            if (!valid || nullResult) Unpublished();
            else {
                assert(s_playerSession.follower == 99 && logs == 1);
                assert(trace == std::vector<unsigned>({1, 2, 3}));
            }
            ++cases;
        }
    }
    //cancelled placements must not inspect even an inaccessible returned object
    for (unsigned a : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 13u, 14u, 17u, 18u}) {
        Reset(); action = a; poisonedResult = true;
        assert(!HkFollowerUpdate(&vehicle, .016f));
        Unpublished();
        ++cases;
    }
    //preexisting false flags and missing process/animation retain equality semantics
    for (unsigned variant = 0; variant < 4; ++variant) {
        Reset();
        if (variant == 0) s_driving = s_driveActive = false;
        if (variant == 1) process.animation = nullptr;
        if (variant == 2) vehicle.baseProcess = nullptr;
        if (variant == 3) { process.animation = nullptr; action = 15; }
        assert(HkFollowerUpdate(&vehicle, .016f));
        assert(s_hkFollowID == 99 && logs == 1);
        ++cases;
    }
    //nonplayer selection deliberately retains the conservative global-token fallback
    for (unsigned variant = 0; variant < 4; ++variant) {
        Reset(); s_cur = &other;
        if (variant == 1) action = 11;
        if (variant == 2) action = 12;
        if (variant == 3) action = 3;
        const bool continued = HkFollowerUpdate(&vehicle, .016f);
        assert(continued == (variant == 0));
        if (!continued) Unpublished();
        else assert(other.follower == 99 && logs == 1);
        ++cases;
    }
    //actual no-op gates run before any continuation capture or placement
    for (unsigned gate = 0; gate < 8; ++gate) {
        Reset();
        TESObjectREFR* input = &vehicle;
        if (gate == 0) s_cfg.havokDrive = true;
        if (gate == 1) s_cfg.proxyLow = 0;
        if (gate == 2) input = nullptr;
        if (gate == 3) vehicle.actor = false;
        if (gate == 4) s_hkProxyID = 66;
        if (gate == 5) s_hkFollowCd = 1;
        if (gate == 6) proxyAvailable = false;
        if (gate == 7) s_hkFollowID = 99;
        assert(HkFollowerUpdate(input, .25f));
        assert(!calls && !getterReads && !logs);
        assert(resolverReads == (gate == 6 ? 1u : 0u));
        assert(establishedVisits == (gate == 7 ? 1u : 0u));
        if (gate == 5) assert(s_hkFollowCd == .75f);
        if (gate == 6) assert(s_hkFollowCd == .75f);
        ++cases;
    }
    Reset(); s_hkFollowCd = .25f;
    assert(HkFollowerUpdate(&vehicle, .25f));
    assert(calls == 1 && logs == 1 && s_hkFollowCd == .75f);
    ++cases;
    //the frozen production prefix demonstrates the defect at the same boundary
    for (unsigned a : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 14u}) {
        Reset(); action = a;
        LegacyFollower(&vehicle, .016f);
        assert(calls == 1 && logs == 1 && s_hkFollowID == 99);
        ++cases;
    }
    //each direct caller and both outer frame paths stop on invalidation
    for (bool boat : {false, true}) {
        for (bool passive : {false, true}) {
            for (bool empty : {false, true}) {
                Reset(); action = 2; nullResult = empty;
                if (passive) assert(!PassiveFragment(&vehicle, .016f, boat));
                else UpdateFragment(&vehicle, .016f, boat);
                assert(!staleTails);
                Unpublished();
                ++cases;
            }
            Reset();
            if (passive) assert(PassiveFragment(&vehicle, .016f, boat));
            else UpdateFragment(&vehicle, .016f, boat);
            assert(staleTails && s_hkFollowID == 99);
            ++cases;
        }
    }
    std::printf("follower creation: %u cases; real tokens/creation and abort fragments; baseline stale publication reproduced\n", cases);
    std::puts("unchanged established-follower body source-checked; full numerical tail and whole lifecycle not executed here");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    continuation, lifecycle, new, old, pose_guard, boat_guard = source_parts()
    header = (ROOT / "drivables/RideContinuation.h").read_text().replace("#pragma once", "")
    code = PREFIX
    for key, value in (
        ("CONTINUATION_HEADER", header), ("CONTINUATION", continuation),
        ("LIFECYCLE", lifecycle), ("FOLLOWER", new), ("LEGACY", old),
        ("POSE_GUARD", pose_guard), ("BOAT_GUARD", boat_guard),
    ):
        code = code.replace(key, value)
    for mode, output in compile_run(code + CASES, WORK, "follower", args.native).items():
        print(mode + ":\n" + output.decode().strip())


if __name__ == "__main__":
    main()

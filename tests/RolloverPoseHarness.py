#!/usr/bin/env python3
"""Replay 5b8ca665 synthetic rollover against the complete current owner.

Actual integrated Advance/Contacts snippets, effect bridges, trip/air wrappers
and reset statements are compiled. Unchanged surrounding pose/native work is
source-checked for ordering, not executed. Config and all tumble arithmetic
come from production headers; native effects and hull lookup are recorded seams.
"""
from pathlib import Path
import argparse
import re
import subprocess

from HookIntegrityHarness import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
BASE = "5b8ca665"
FIELDS = (
    "rollover", "rolloverRoll", "rolloverVel", "rolloverTarget", "rolloverTimer",
    "tumble", "tumbleRest", "tumbleGrounded", "rolloverPitch", "rolloverPitchVel",
    "tripCooldown", "rolloverWheel", "rolloverRecoveryArmed",
    "rolloverRecovering", "rolloverRecoveryDraw",
)


def frozen(path):
    return subprocess.check_output(
        ["git", "show", BASE + ":" + path], cwd=ROOT, text=True
    )


def between(source, first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]


def strip(source):
    return "\n".join(line for line in source.splitlines() if not line.startswith("#include"))


def parts():
    old = frozen("Drivables.cpp")
    core = (ROOT / "Drivables.cpp").read_text()
    old_hk = frozen("drivables/HavokPhysics.cpp")
    hk = (ROOT / "drivables/HavokPhysics.cpp").read_text()
    old_state = frozen("drivables/CoreState.h")
    state = (ROOT / "drivables/CoreState.h").read_text()
    declarations = []
    for field in FIELDS:
        match = re.search(r"^\s*(?:bool|float|int|DrivingDynamics::TumbleAttitude)\s+"
                          + field + r"(?:\s*=\s*[^;]+)?;", old_state, re.M)
        assert match, field
        declarations.append(match.group().strip())
        assert re.search(r"#define s_" + field + r"\s+\(s_cur->rolloverPose\."
                         + field + r"\)", state), field
    assert "RolloverPose::State rolloverPose;" in state
    baseline_state = "struct BaselineState {\n" + "\n".join(declarations) + "\n};"
    pose = block(core, "static VehicleStepPose ApplyVehicleStepPose(")
    old_pose = block(old, "static VehicleStepPose ApplyVehicleStepPose(")
    old_advance = between(old_pose, "bool rolloverRecoveryCompleted = false;",
                          "\n\t\tfloat outPitch =")
    advance = between(pose, "RolloverPose::Attitude rolloverAttitude =",
                      "\n\t\tfloat outPitch =")
    old_contacts = between(old_pose, "if (!s_rollover) { s_tumbleRest = 0;",
                           "\n\t\treturn { compF,")
    contacts = pose[pose.index("auto rolloverContact = RolloverPose::Contacts("):
                    re.search(r"\n\t\treturn \{ ?compF,", pose).start()]
    assert "s_cfg.rolloverSupportHull, dt, rolloverHullClip, tumblePose," in contacts
    assert "RolloverPose::Contacts(s_cur->rolloverPose, c," in contacts
    assert pose.index(advance) < pose.index("if (!HkFollowerUpdate(")
    trace = "VehiclePoseDiagnostics::Trace(s_cur->hoverPublication, veh, s_cfg.hoverBike, s_hoverMotion);"
    assert pose.index("if (!HkFollowerUpdate(") < pose.index(trace)
    assert pose.index(trace) < pose.index(contacts)
    assert pose.index("RolloverHullClearance(") < pose.index(contacts)
    assert "motion.forward" not in contacts and "velX =" not in contacts
    old_start = block(old, "static void StartDriving(TESObjectREFR* veh, bool resume)")
    current_start = block(core, "static void StartDriving(TESObjectREFR* veh, bool resume)")
    old_mount_reset = between(old_start, "s_rollover = false;", "\n\t\tif (!s_aiDriving) PinRideCamera();")
    mount_start = current_start.index("RolloverPose::ClearAttitude(")
    mount_reset = current_start[mount_start:re.compile(r"\n\t+if \(!s_aiDriving\) PinRideCamera\(\);").search(current_start, mount_start).start()]
    assert "s_tripCooldown = s_dbgTripScore = 0;" in mount_reset
    recovery = (ROOT / "drivables/VehicleRecovery.cpp").read_text()
    old_recovery = frozen("drivables/VehicleRecovery.cpp")
    old_common = block(old_recovery, "void ResetDriveCommonState(")
    current_common = block(recovery, "void ResetDriveCommonState(")
    old_reset = between(old_common, "s_rollover = false;", "\n\t\ts_crashFrames =")
    common_reset = between(current_common, "RolloverPose::ClearAttitude(", "\n\t\ts_crashFrames =")
    assert "s_tripCooldown" not in common_reset
    bridges = block(core, "namespace RolloverPoseAccess")
    constants = "\n".join(re.findall(
        r"constexpr float kTumble(?:BounceCapHk|AirDrag|Dwell|RestRate|RestSpeed|SettleStrength|SettleDamping|SettleKnee)\s*=\s*[^;]+;",
        old))
    assert constants.count("constexpr") == 8
    retain = re.search(r"constexpr float kRolloverRecoveryMotionRetain\s*=\s*[^;]+;",
                       frozen("drivables/HavokPhysics.h"))
    assert retain
    wrappers = []
    for text in (old_hk, hk):
        wrappers.append("\n".join(block(text, signature) for signature in (
            "static void ArmRolloverRecovery(", "void BeginRollover(", "void BeginAirRollover(")))
    old_trip = block(old_hk, "void BeginRollover(")
    old_air = block(old_hk, "void BeginAirRollover(")
    trip_seed = between(old_trip, "s_rollover = true;", "\n\t\tArmRolloverRecovery();")
    air_seed = between(old_air, "s_rollover = true;", "\n\t\tArmRolloverRecovery();")
    return {
        "BASELINE_STATE": baseline_state,
        "ALIASES": "\n".join("#define s_" + name + " (s_cur->rolloverPose." + name + ")" for name in FIELDS),
        "CONSTANTS": constants + "\n" + retain.group(),
        "WRAP_DEGREES": block(old, "float WrapDegrees("),
        "BRIDGES": bridges,
        "OLD_ADVANCE": old_advance, "ADVANCE": advance,
        "OLD_CONTACTS": old_contacts, "CONTACTS": contacts,
        "OLD_MOUNT_RESET": old_mount_reset, "MOUNT_RESET": mount_reset,
        "OLD_RESET": old_reset, "RESET": common_reset,
        "OLD_WRAPPERS": wrappers[0], "WRAPPERS": wrappers[1],
        "OLD_TRIP_SEED": trip_seed, "OLD_AIR_SEED": air_seed,
        "OWNER": strip((ROOT / "drivables/RolloverPose.cpp").read_text()),
    }


PREFIX = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include "INCLUDE_ROOT/drivables/RolloverPose.h"
#include "INCLUDE_ROOT/drivables/RolloverPoseAccess.h"
#include "INCLUDE_ROOT/drivables/LandingRuntime.h"
#include "INCLUDE_ROOT/audio/FnvImpactBackend.h"
struct Position { float x = 11, y = 22, z = 33; };
class TESObjectREFR { public: Position position; };
class Actor : public TESObjectREFR {};
namespace Drivables {
BASELINE_STATE
struct Bank {
    RolloverPose::State rolloverPose;
    Config cfg;
    struct { float fvWX = 7, fvWY = -9, speed = 12, prevSpeedCmd = 15, fSpeedAlpha = .7f; } planarMotion;
    struct { float forward = 13, left = -6, yawRate = -.2f; } dynamics;
    struct { float fPitchApply = 17, fRollApply = 21, fPitchVel = 3, fRollVel = 5; } chassisAttitude;
    struct { float visualGroundLift = 29; } wheelClearance;
    struct { float tumbleBounceHk = 31; } controllerSupport;
    bool passiveMotion = false, flightAuthority = false, hkFollowSolverOwned = false;
    unsigned unrelated = 1234;
} s_playerSession, other;
Bank* s_cur = &s_playerSession;
Config scaled;
ALIASES
#define s_cfg (s_cur->cfg)
#define s_dynamics (s_cur->dynamics)
#define s_fSpeedAlpha (s_cur->planarMotion.fSpeedAlpha)
#define s_fPitchApply (s_cur->chassisAttitude.fPitchApply)
#define s_fRollApply (s_cur->chassisAttitude.fRollApply)
#define s_fPitchVel (s_cur->chassisAttitude.fPitchVel)
#define s_fRollVel (s_cur->chassisAttitude.fRollVel)
#define s_visualGroundLift (s_cur->wheelClearance.visualGroundLift)
#define s_tumbleBounceHk (s_cur->controllerSupport.tumbleBounceHk)
struct { bool flight = false, candidate = false; } s_landingGate;
float s_landCaptureTime = 0, s_landReboundTime = 0, s_fVertVel = -4, s_dbgTripScore = 9;
bool s_landReboundPending = false;
bool nativeActive = false, transitionBlocked = false, haveVehicle = true, hullPresent = true;
Actor vehicle;
unsigned rngCalls = 0, randomValue = 777, hullCalls = 0, recoveryCalls = 0;
unsigned recoveryAccepted = 0, tyreResets = 0, followerCalls = 0;
UInt32 requestedHull = 0;
std::vector<std::uint64_t> trace;
std::uint64_t Bits(double value)
{
    std::uint64_t result; std::memcpy(&result, &value, sizeof(result)); return result;
}
void Note(double value) { trace.push_back(Bits(value)); }
void Note(const char* value)
{
    std::uint64_t hash = 1469598103934665603ULL;
    for (; *value; ++value) { hash ^= static_cast<unsigned char>(*value); hash *= 1099511628211ULL; }
    trace.push_back(hash);
}
template<class... Args> void Log(const char* format, Args... args)
{
    Note(format); (Note(args), ...);
}
int FixtureRand() { ++rngCalls; Note("random"); return static_cast<int>(randomValue); }
#define rand FixtureRand
bool HkActive() { Note("active-query"); return nativeActive; }
Actor* ResolveVehicle() { Note("vehicle-query"); return haveVehicle ? &vehicle : nullptr; }
void QueueCollisionDamage(float speed, bool tumble, float energy)
{
    Note("damage"); Note(speed); Note(tumble); Note(energy);
}
void BeginFollowerTumble() { ++followerCalls; Note("follower"); }
namespace DrivingCameraMotion {
void AddLandingKick(float a, float b) { Note("camera"); Note(a); Note(b); }
}
namespace RecoveryPolicy { enum class Cause { Automatic }; }
void BeginRecovery(RecoveryPolicy::Cause cause)
{
    assert(cause == RecoveryPolicy::Cause::Automatic);
    ++recoveryCalls; Note("recovery");
    if (!transitionBlocked) ++recoveryAccepted;
}
void LogRolloverVisualState(TESObjectREFR* ref, const char* reason)
{
    assert(ref == &vehicle && !std::strcmp(reason, "settled"));
    Note("visual");
}
void ResetDynamicsTyreMemory() { ++tyreResets; Note("tyres"); }
const DrivingDynamics::SupportPoint hullPoints[] = {
    {140, -60, -45}, {140, 60, -45}, {-140, -60, -45}, {-140, 60, -45},
    {140, -60, 55}, {140, 60, 55}, {-140, -60, 55}, {-140, 60, 55},
};
bool ResolveSupportHull(UInt32 id, const DrivingDynamics::SupportPoint*& points, size_t& count)
{
    ++hullCalls; requestedHull = id; Note("hull"); Note(id);
    if (!hullPresent || id != 77) return false;
    points = hullPoints; count = sizeof(hullPoints) / sizeof(hullPoints[0]); return true;
}
CONSTANTS
WRAP_DEGREES
BRIDGES
struct Frame {
    bool ground[4] = {true, true, true, true};
    float dt = .02f, forward = 7, left = -3, horizontal = 9;
    float pitch = 2, roll = 3, forcePitch = 4, forceRoll = 5;
    bool recovered = false;
    float clip = -2;
    DrivingDynamics::SupportPose pose;
};
namespace Before {
OLD_WRAPPERS
void Advance(const Config& c, Frame& frame)
{
    TESObjectREFR* veh = &vehicle;
    float dt = frame.dt;
    const bool (&ph)[4] = frame.ground;
    float& velX = frame.forward; float& velY = frame.left; float& headingVel = frame.horizontal;
    float& posePitch = frame.pitch; float& poseRoll = frame.roll;
    float& ffPitch = frame.forcePitch; float& ffRoll = frame.forceRoll;
    OLD_ADVANCE
    frame.recovered = rolloverRecoveryCompleted;
}
void Contacts(const Config& c, Frame& frame)
{
    float dt = frame.dt, rolloverHullClip = frame.clip;
    const auto& tumblePose = frame.pose;
    OLD_CONTACTS
}
void ResetCommon() { OLD_RESET }
void ResetMount() { OLD_MOUNT_RESET }
void SeedTrip(int wheel, float dir, float speed, float score, float startRoll)
{
    OLD_TRIP_SEED
}
void SeedAir(float pitch, float roll, float pitchRate, float rollRate, float dir)
{
    LandingImpact impact;
    impact.pitchRate = pitchRate; impact.rollRate = rollRate;
    OLD_AIR_SEED
}
}
namespace Integrated {
WRAPPERS
void Advance(const Config& c, Frame& frame)
{
    TESObjectREFR* veh = &vehicle;
    float dt = frame.dt;
    const bool (&ph)[4] = frame.ground;
    float& velX = frame.forward; float& velY = frame.left; float& headingVel = frame.horizontal;
    float& posePitch = frame.pitch; float& poseRoll = frame.roll;
    float& ffPitch = frame.forcePitch; float& ffRoll = frame.forceRoll;
    ADVANCE
    frame.recovered = rolloverRecoveryCompleted;
}
void Contacts(const Config& c, Frame& frame)
{
    float dt = frame.dt, rolloverHullClip = frame.clip;
    const auto& tumblePose = frame.pose;
    CONTACTS
}
void ResetCommon() { RESET }
void ResetMount() { MOUNT_RESET }
}
}
namespace VehicleImpact {
void SubmitContact(const Contact& contact)
{
    using namespace Drivables;
    Note("contact"); Note(contact.inwardSpeed); Note(contact.energyKJ);
    Note(contact.x); Note(contact.y); Note(contact.z);
}
}
OWNER
#undef rand
'''

CASES = r'''
using namespace Drivables;
void Reset()
{
    s_playerSession = {}; other = {}; s_cur = &s_playerSession;
    s_cfg.rolloverSupportHull = 77; s_cfg.mass = 1800;
    s_cfg.rolloverRecoveryChance = .5f; s_cfg.rolloverRecoveryDelay = .2f;
    s_cfg.dynamicsFrontDistance = 110; s_cfg.dynamicsRearDistance = 90;
    s_cfg.dynamicsHalfTrack = 60; s_cfg.dynamicsInertiaScale = 1.2f;
    scaled = s_cfg; scaled.mass = 2300; scaled.rolloverSupportHull = 99;
    scaled.dynamicsHalfTrack = 75; scaled.dynamicsInertiaScale = 1.7f;
    s_landingGate = {}; s_landCaptureTime = s_landReboundTime = 0;
    s_landReboundPending = false; s_fVertVel = -4; s_dbgTripScore = 9;
    nativeActive = transitionBlocked = false; haveVehicle = hullPresent = true;
    rngCalls = hullCalls = recoveryCalls = recoveryAccepted = tyreResets = followerCalls = 0;
    randomValue = 777; requestedHull = 0; trace.clear();
}
void Sentinels()
{
    auto& state = s_cur->rolloverPose;
    state.rollover = true; state.rolloverRoll = 71; state.rolloverVel = 72;
    state.rolloverTarget = 73; state.rolloverTimer = 74; state.tumble = {11,12,13,14,15,16};
    state.tumbleRest = 75; state.tumbleGrounded = true; state.rolloverPitch = 76;
    state.rolloverPitchVel = 77; state.tripCooldown = 78; state.rolloverWheel = 2;
    state.rolloverRecoveryArmed = true; state.rolloverRecovering = true; state.rolloverRecoveryDraw = .79f;
}
template<class State> void StateTrace(const State& state)
{
    Note(state.rollover); Note(state.rolloverRoll); Note(state.rolloverVel); Note(state.rolloverTarget);
    Note(state.rolloverTimer); Note(state.tumble.pitch); Note(state.tumble.roll); Note(state.tumble.yaw);
    Note(state.tumble.pitchRate); Note(state.tumble.rollRate); Note(state.tumble.yawRate);
    Note(state.tumbleRest); Note(state.tumbleGrounded); Note(state.rolloverPitch); Note(state.rolloverPitchVel);
    Note(state.tripCooldown); Note(state.rolloverWheel); Note(state.rolloverRecoveryArmed);
    Note(state.rolloverRecovering); Note(state.rolloverRecoveryDraw);
}
std::vector<std::uint64_t> Snapshot(const Frame& frame)
{
    auto effects = trace; trace.clear();
    StateTrace(s_cur->rolloverPose);
    Note(s_cur->planarMotion.fvWX); Note(s_cur->planarMotion.fvWY); Note(s_cur->planarMotion.speed);
    Note(s_cur->planarMotion.prevSpeedCmd); Note(s_fSpeedAlpha); Note(s_dynamics.forward);
    Note(s_dynamics.left); Note(s_dynamics.yawRate); Note(s_fPitchApply); Note(s_fRollApply);
    Note(s_fPitchVel); Note(s_fRollVel); Note(s_visualGroundLift); Note(s_tumbleBounceHk); Note(s_dbgTripScore);
    Note(frame.forward); Note(frame.left); Note(frame.horizontal); Note(frame.pitch); Note(frame.roll);
    Note(frame.forcePitch); Note(frame.forceRoll); Note(frame.recovered);
    Note(rngCalls); Note(hullCalls); Note(requestedHull); Note(recoveryCalls); Note(recoveryAccepted);
    Note(tyreResets); Note(followerCalls); Note(s_cur->unrelated);
    trace.insert(trace.end(), effects.begin(), effects.end());
    return trace;
}
float Edge(unsigned i)
{
    const float values[] = {0, .02f, -.01f, .25f, 1e-20f,
        std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()};
    return values[i % 7];
}
std::vector<std::uint64_t> Run(bool current, unsigned operation, unsigned variant)
{
    Reset(); Frame frame; Sentinels();
    if (operation == 0) {
        auto& state = s_cur->rolloverPose;
        state.rolloverRecovering = false; state.rolloverTimer = .25f;
        state.tumble = {20,170,8,9,10,11}; state.tumbleRest = .9f;
        s_cur->planarMotion.fvWX = s_cur->planarMotion.fvWY = 0;
        unsigned gate = variant % 16; frame.dt = Edge(variant / 16);
        if (gate == 0) state.rollover = false;
        if (gate == 1) state.rolloverRecoveryArmed = false;
        if (gate == 2) s_cur->passiveMotion = true;
        if (gate == 3) s_landingGate.flight = true;
        if (gate == 4) s_landingGate.candidate = true;
        if (gate == 5) s_landCaptureTime = 1;
        if (gate == 6) s_landReboundTime = 1;
        if (gate == 7) s_landReboundPending = true;
        if (gate == 8) for (bool& hit : frame.ground) hit = false;
        if (gate == 9) s_cur->planarMotion.fvWX = 8;
        if (gate == 10) { state.rolloverTimer = 7; s_landingGate.flight = true; }
        if (gate == 11) { state.rolloverTimer = 7; s_cur->passiveMotion = true; }
        if (gate == 12) s_cur->hkFollowSolverOwned = true;
        if (gate == 13) transitionBlocked = true;
        if (gate == 14) state.tumble.pitchRate = 100;
        if (gate == 15) state.tumbleRest = .1f;
        for (unsigned step = 0; step < 3; ++step) {
            if (current) Integrated::Advance(scaled, frame); else Before::Advance(scaled, frame);
        }
    } else if (operation == 1) {
        auto& state = s_cur->rolloverPose;
        state.rolloverRoll = state.rolloverTarget = 0; state.rolloverVel = 0;
        state.rolloverPitch = state.rolloverPitchVel = 0;
        frame.dt = Edge(variant % 7);
        if (variant / 7 == 1) state.rolloverRoll = std::numeric_limits<float>::quiet_NaN();
        if (variant / 7 == 2) { state.rolloverRoll = 170; state.rolloverVel = 40; state.rolloverPitch = 20; }
        if (current) Integrated::Advance(scaled, frame); else Before::Advance(scaled, frame);
        if (variant == 1) {
            assert(!state.rollover && state.tumbleGrounded && state.tripCooldown == 1);
            assert(tyreResets == 1 && frame.recovered && s_fSpeedAlpha == 0 && s_dynamics.yawRate == 0);
            assert(frame.pitch == 0 && frame.roll == 0 && s_visualGroundLift == 0);
        }
    } else if (operation == 2) {
        s_rolloverRecovering = false; s_tumble = {20,150,0,40,-70,25};
        unsigned gate = variant % 12;
        frame.dt = Edge(variant / 12);
        if (gate == 0) s_rollover = false;
        if (gate == 1) s_rolloverRecovering = true;
        if (gate == 2) frame.clip = 999;
        if (gate == 3) hullPresent = false;
        if (gate == 4) frame.pose.worldZ = 200;
        if (gate == 5) frame.pose.worldZ = 40;
        if (gate == 6) frame.pose.scale = std::numeric_limits<float>::quiet_NaN();
        if (gate == 7) s_fVertVel = 30;
        if (gate == 8) s_fVertVel = -80;
        if (gate == 9) scaled.mass = -1;
        if (gate == 10) frame.pose.groundSlopeX = .2f;
        if (gate == 11) s_cur->planarMotion.fvWX = std::numeric_limits<float>::quiet_NaN();
        if (current) Integrated::Contacts(scaled, frame); else Before::Contacts(scaled, frame);
        assert(frame.forward == 7 && frame.left == -3 && frame.horizontal == 9);
        if (hullCalls) assert(requestedHull == 77 && scaled.rolloverSupportHull == 99);
        if (gate == 0) assert(!s_tumbleGrounded && s_tumbleRest == 0 && s_tumbleBounceHk == 0);
        if (gate >= 1 && gate <= 3) assert(s_tumbleGrounded && s_tumbleRest == 75 && s_tumbleBounceHk == 31);
        if (gate == 4 || gate == 6) assert(!s_tumbleGrounded && s_tumbleRest == 0 && s_tumbleBounceHk == 31);
    } else if (operation == 3) {
        s_tumbleGrounded = variant % 2 != 0;
        if (current) {
            if (variant < 2) Integrated::ResetCommon(); else Integrated::ResetMount();
        } else {
            if (variant < 2) Before::ResetCommon(); else Before::ResetMount();
        }
        assert(s_tumbleGrounded == (variant % 2 != 0));
        assert(s_tripCooldown == (variant < 2 ? 78 : 0));
        assert(s_cur->unrelated == 1234 && s_tumbleBounceHk == 0 && s_rolloverWheel == -1);
    } else if (operation == 4) {
        randomValue = (variant / 2) * 157; s_cfg.bicycle = variant % 2 != 0;
        if (current) RolloverPose::ArmRecovery(s_cur->rolloverPose, s_cfg); else Before::ArmRolloverRecovery();
        assert(rngCalls == 1 && !s_rolloverRecovering);
        if (s_cfg.bicycle) assert(!s_rolloverRecoveryArmed);
    } else if (operation == 5) {
        float direction = variant % 2 ? 1.0f : -1.0f;
        float score = variant % 3 ? 1.06f : 1.05f;
        if (current) RolloverPose::SeedTrip(s_cur->rolloverPose, int(variant % 4), direction,
            float(variant), score, 27, s_fPitchApply, s_fPitchVel, s_tumbleBounceHk);
        else Before::SeedTrip(int(variant % 4), direction, float(variant), score, 27);
        assert(s_tumbleGrounded && s_tripCooldown == 78 && s_rolloverRecoveryArmed && s_rolloverRecovering);
        assert(s_rolloverRecoveryDraw == .79f && !rngCalls && s_tumbleBounceHk == 0);
    } else if (operation == 6) {
        float direction = variant % 2 ? 1.0f : -1.0f;
        float pitchRate = variant % 3 ? 1000.0f : -1000.0f;
        float rollRate = variant % 5 ? 2000.0f : -2000.0f;
        if (current) RolloverPose::SeedAir(s_cur->rolloverPose, 24, -175, pitchRate, rollRate,
            direction, s_tumbleBounceHk);
        else Before::SeedAir(24, -175, pitchRate, rollRate, direction);
        assert(s_tumbleGrounded && s_tripCooldown == 78 && s_rolloverRecoveryArmed && s_rolloverRecovering);
        assert(s_rolloverRecoveryDraw == .79f && !rngCalls && s_tumbleBounceHk == 0);
    } else if (operation == 7 || operation == 8) {
        s_rollover = false; s_tripCooldown = 0;
        unsigned gate = variant % 9;
        randomValue = variant * 17;
        if (gate == 1) s_cur->flightAuthority = true;
        if (gate == 2) nativeActive = true;
        if (gate == 3) s_cfg.hoverBike = true;
        if (gate == 4) s_rollover = true;
        if (gate == 5) s_tripCooldown = 2;
        if (gate == 6) haveVehicle = false;
        if (gate == 7) s_cur->passiveMotion = true;
        if (gate == 8) s_cfg.bicycle = true;
        if (operation == 7) {
            if (current) Integrated::BeginRollover(2, -1, 12, 1.1f, 25, "wheel");
            else Before::BeginRollover(2, -1, 12, 1.1f, 25, "wheel");
        } else {
            LandingImpact impact;
            impact.pitch = 395; impact.roll = variant % 3 ? -540.0f : 110;
            impact.pitchRate = variant % 2 ? -1000.0f : 1000;
            impact.rollRate = variant % 4 ? -3.0f : 1000;
            if (current) Integrated::BeginAirRollover(impact, 12); else Before::BeginAirRollover(impact, 12);
        }
        if (rngCalls) assert(rngCalls == 1 && s_tripCooldown == 4 && followerCalls == 1);
    } else assert(false);
    return Snapshot(frame);
}
int main()
{
    Reset();
    BaselineState baseline;
    trace.clear(); StateTrace(baseline); auto defaultExpected = trace;
    trace.clear(); StateTrace(RolloverPose::State{}); assert(trace == defaultExpected);
    Sentinels();
    Bank copy = s_playerSession;
    trace.clear(); StateTrace(s_playerSession.rolloverPose); auto copyExpected = trace;
    s_playerSession = {}; s_playerSession = copy;
    trace.clear(); StateTrace(s_playerSession.rolloverPose); assert(trace == copyExpected);
    assert(s_playerSession.unrelated == 1234);
    const unsigned counts[] = {112, 21, 84, 4, 80, 32, 32, 90, 90};
    unsigned cases = 0;
    for (unsigned operation = 0; operation < 9; ++operation) {
        for (unsigned variant = 0; variant < counts[operation]; ++variant) {
            const auto expected = Run(false, operation, variant);
            const auto actual = Run(true, operation, variant);
            if (expected != actual) {
                std::fprintf(stderr, "rollover mismatch operation %u variant %u\n", operation, variant);
                return 1;
            }
            ++cases;
        }
    }
    std::printf("rollover pose: %u differential cases; 5b8ca665 full synthetic blocks versus actual owner/bridges/caller snippets PASS\n", cases);
    std::puts("15 defaults/copy fields, partial resets, RNG/seeds/effects, hull/config separation and contact masks PASS");
    std::puts("surrounding native pose pipeline and whole mount/recovery lifecycle are source-order checked, not executed");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    code = PREFIX
    for key, value in parts().items():
        code = re.sub(r"\b" + key + r"\b", lambda _: value, code)
    include_root = ROOT.as_posix()
    if args.native:
        include_root = subprocess.check_output(
            ["wslpath", "-w", str(ROOT)], text=True).strip().replace("\\", "/")
    code = code.replace("INCLUDE_ROOT", include_root) + CASES
    for mode, output in compile_run(
            code, ROOT / "build/rollover_pose_tests", "rollover", args.native).items():
        print(mode + ":\n" + output.decode().strip())


if __name__ == "__main__":
    main()

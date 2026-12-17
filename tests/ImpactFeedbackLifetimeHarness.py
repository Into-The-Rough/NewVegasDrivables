#!/usr/bin/env python3
"""Replay production impact feedback, tokens, WallResponse and caller tails.

Native calls are synchronous doubles of the independently verified engine/xNVSE
boundary. Blocked/landing pre-contact calculations and outer update dispatch are
not executed here; their exact abort fragments and ordering are source-checked.
The existing coordinator, ground-damage and wall numerical suites cover those
owners separately. Lifecycle cases execute extracted revision statements only.
"""
from pathlib import Path
import argparse
import re
import subprocess

from HookIntegrityHarness import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
BASE = "1f52e08e"
WORK = ROOT / "build/impact_feedback_lifetime_tests"


def frozen(path):
    return subprocess.check_output(
        ["git", "show", BASE + ":" + path], cwd=ROOT, text=True
    )


def squash(text):
    return re.sub(r"\s+", "", text)


def parts():
    core = (ROOT / "Drivables.cpp").read_text()
    old = frozen("Drivables.cpp")
    tokens = []
    for marker in (
        "RideContinuation::Token RideContinuation::Capture(",
        "bool RideContinuation::Current(",
        "RideContinuation::PlayerToken RideContinuation::CapturePlayer(",
        "bool RideContinuation::CurrentPlayer(",
    ):
        current = block(core, marker)
        assert squash(current) == squash(block(old, marker)), "existing token semantics changed"
        tokens.append(current)
    hover = block(core, "static bool HoverBikeAbsorbsImpact(")
    assert squash(hover) == squash(block(old, "static bool HoverBikeAbsorbsImpact("))
    pulse = block(core, "static bool PulseImpactBlur(")
    respond = block(core, "static bool RespondToDrivingImpact(")
    old_pulse = block(old, "static void PulseImpactBlur(")
    old_respond = block(old, "static void RespondToDrivingImpact(")
    native = "CdeclCall<void*>(0x5299A0, imod, strength, nullptr)"
    assert pulse.count(native) == old_pulse.count(native) == 1
    assert pulse.index("LookupForm(0x166)") < pulse.index("RideContinuation::Capture(")
    assert pulse.index(native) < pulse.index("RideContinuation::CurrentPlayer(")
    assert pulse.index("RideContinuation::CurrentPlayer(") < pulse.index("actor->baseProcess")
    assert pulse.index("s_hkBody != body") < pulse.index('Log("evt: IMPACT blur')
    assert pulse.index("s_hkRef != proxyRef") < pulse.index("HkResolveBodyByID(")
    assert respond.index("s_impactBailoutPending = true;") < respond.index("return PulseImpactBlur(")
    parked_header = (ROOT / "drivables/ParkedVehicles.h").read_text()
    parked = (ROOT / "drivables/ParkedVehicles.cpp").read_text()
    assert "extern BailoutCoastPending s_bailoutCoastPending;" in parked_header
    assert "\n\tBailoutCoastPending s_bailoutCoastPending;" in parked
    arm_coast = block(parked, "bool ArmBailoutCoast(")
    assert arm_coast.index("pending.active = true;") < arm_coast.index("HkSpawnProxy(veh, false, true);")
    assert arm_coast.index("HkSpawnProxy(veh, false, true);") < arm_coast.index("if (!s_hkProxyID) return false;")
    assert arm_coast.index("if (!s_hkProxyID) return false;") < arm_coast.index("s_bailoutCoastPending = pending;")
    assert pulse.count("s_bailoutCoastPending.active") == 2
    assert "s_cur->bailoutCoastPending" not in pulse
    profiles = (ROOT / "drivables/VehicleProfiles.cpp").read_text()
    generation = "++s_profileLifetimeGeneration;"
    load = block(profiles, "void VehicleProfiles::Load(")
    clear = block(profiles, "void VehicleProfiles::Clear(")
    assert profiles.count(generation) == 2
    assert load.index(generation) < load.index("s_configSource.Reset();")
    assert clear.index(generation) < clear.index("s_vehicleForms.clear();")
    profile_revision = (
        "namespace VehicleProfiles { std::uint64_t LifetimeGeneration(); }\n"
        "std::uint64_t s_profileLifetimeGeneration = 0;\n"
        + block(profiles, "std::uint64_t VehicleProfiles::LifetimeGeneration(")
        + "\nvoid RevisionProfileLoad() {" + generation + "}\n"
        + "void RevisionProfileClear() {" + generation + "}\n"
    )
    revisions = []
    for marker, pattern, before in (
        ("static void StartDriving(TESObjectREFR* veh, bool resume)",
         r"if \(s_cur == &s_playerSession\)\s*(?:\{\s*)?\+\+s_playerRideGeneration;", "RestoreDriverSway();"),
        ("static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,",
         r"if \(playerSession\)\s*(?:\{\s*)?\+\+s_playerRideGeneration;", "IndustrialControls::Stop"),
        ("void OnWorldReset(bool loadingSave)",
         r"\+\+s_playerRideGeneration;", "RiderJourneys::Reset"),
    ):
        lifecycle = block(core, marker)
        revision = re.search(pattern, lifecycle)
        assert revision and lifecycle.index(revision.group()) < lifecycle.index(before)
        assert "++s_cycleAPGeneration;" in lifecycle
        statement = revision.group()
        revisions.append(statement + (" }" if "{" in statement else ""))
    lifecycle = """
void RevisionStart() { START ++s_cycleAPGeneration; }
void RevisionStop() { const bool playerSession = s_cur == &s_playerSession; STOP ++s_cycleAPGeneration; }
void RevisionReset() { RESET ++s_cycleAPGeneration; }
"""
    for key, value in zip(("START", "STOP", "RESET"), revisions):
        lifecycle = lifecycle.replace(key, value)
    blocked_call = "if (!RespondToDrivingImpact(veh, impactFrac)) return false;"
    start = core.index(blocked_call)
    end = core.index("\n\t\t\t\t}", start)
    blocked = core[start:end]
    legacy_start = old.index("RespondToDrivingImpact(impactFrac);")
    legacy_end = old.index("\n\t\t\t\t}", legacy_start)
    legacy_blocked = old[legacy_start:legacy_end].replace(
        "RespondToDrivingImpact(", "Legacy::RespondToDrivingImpact(")
    assert blocked.removeprefix(blocked_call) == legacy_blocked[
        legacy_blocked.index(";") + 1:
    ]
    landing_call = "if (!flightAbsorbed && !RespondToDrivingImpact(veh, iFrac - 0.25f))"
    start = core.index(landing_call)
    end = core.index("\n\t\tif (s_fCollTimer > 0)", start)
    landing = core[start:end]
    legacy_start = old.index("if (!flightAbsorbed) RespondToDrivingImpact(iFrac - 0.25f);")
    legacy_end = old.index("\n\t\tif (s_fCollTimer > 0)", legacy_start)
    legacy_landing = old[legacy_start:legacy_end].replace(
        "RespondToDrivingImpact(", "Legacy::RespondToDrivingImpact(")
    assert landing[landing.index('Log("sim: hard landing'): ] == legacy_landing[
        legacy_landing.index('Log("sim: hard landing'):
    ]
    wall = (ROOT / "drivables/WallResponse.cpp").read_text()
    assert "if (!services.impactBlur(veh, severity - 0.15f)) return { false, false };" in wall
    assert wall.index("if (!services.impactBlur(") < wall.index('Log("evt: WALL response')
    assert core.index("if (!wall.continuation) return false;") < core.index("if (wall.impact)")
    step = block(core, "static bool VehicleStep(")
    assert step.index("if (!landing.continuation) return false;") < step.index("ApplyVehicleStepPose(")
    assert "if (!AdvanceDrivingPhysics(frame, controls, bailout)) return;" in core
    assert "else if (!VehicleStep(veh, PlayerCharacter::GetSingleton(), dt, 0, 0, 0, false, 0)) return false;" in core
    wall = "\n".join(line for line in wall.splitlines() if not line.startswith("#include"))
    wall = wall.replace(
        "float speed, bool tumble = false, float energyKJ = 0",
        "float speed, bool tumble, float energyKJ")
    return {
        "TOKENS": "\n".join(tokens), "LIFECYCLE": lifecycle,
        "PROFILE_REVISION": profile_revision,
        "FEEDBACK": "static bool AiThrowsRider(const Config&){return false;}\n" + hover + "\n" + pulse + "\n" + respond,
        "LEGACY": "namespace Legacy {\n" + old_pulse + "\n" + old_respond + "\n}",
        "BLOCKED": blocked, "OLD_BLOCKED": legacy_blocked,
        "LANDING": landing, "OLD_LANDING": legacy_landing,
        "LANDING_RESULT": block(core, "struct VehicleStepLanding") + ";",
        "WALL_OWNER": wall,
    }


PREFIX = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include "INCLUDE_ROOT/drivables/Config.h"
#include "INCLUDE_ROOT/dynamics/HavokBody.h"
#include "INCLUDE_ROOT/camera/CameraMotionPolicy.h"
struct AnimData {};
unsigned getterReads = 0, resolverReads = 0;
struct BaseProcess {
    AnimData* animation = nullptr;
    AnimData* GetAnimData() { ++getterReads; return animation; }
};
struct NiVector3 {
    float x = 0, y = 0, z = 0;
    NiVector3() = default;
    NiVector3(float xValue, float yValue, float zValue) : x(xValue), y(yValue), z(zValue) {}
};
struct NiAVObject {};
struct TESForm { UInt32 refID = 0; };
struct TESObjectREFR : TESForm {
    NiVector3 position;
    bool actor = true;
    bool IsActor() const { return actor; }
};
struct Actor : TESObjectREFR { BaseProcess* baseProcess = nullptr; };
struct PlayerCharacter : Actor {
    AnimData* animData1stPerson = nullptr;
    static PlayerCharacter* GetSingleton() { return nullptr; }
};
#include "INCLUDE_ROOT/drivables/RideContinuation.h"
#include "INCLUDE_ROOT/drivables/WallResponse.h"
#include "INCLUDE_ROOT/drivables/VehicleDamageFx.h"
namespace Drivables {
struct Bank {
    Config cfg;
    bool driving = true, active = true, passiveMotion = false, flightAuthority = false;
    bool pending = false;
    UInt32 vehicleID = 77, proxy = 0, follower = 0;
    unsigned phase = 0;
    UInt8* body = nullptr;
    NiAVObject* root = nullptr;
    UInt8* worldObj = nullptr;
    TESObjectREFR* proxyRef = nullptr;
    unsigned crashFrames = 4;
    float crashSpeed = 20, vertTimer = 1.5f;
} s_playerSession, other;
Bank* s_cur = &s_playerSession;
struct BailoutCoastPending { bool active = false; } s_bailoutCoastPending;
unsigned s_cycleAPGeneration = 0, s_playerRideGeneration = 0;
#define s_cfg (s_cur->cfg)
#define s_vehRefID (s_cur->vehicleID)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->active)
#define s_impactBailoutPending (s_cur->pending)
#define s_mountPhase (s_cur->phase)
#define s_hkProxyID (s_cur->proxy)
#define s_hkFollowID (s_cur->follower)
#define s_hkBody (s_cur->body)
#define s_hkRoot (s_cur->root)
#define s_hkWorldObj (s_cur->worldObj)
#define s_hkRef (s_cur->proxyRef)
#define s_crashFrames (s_cur->crashFrames)
#define s_crashSpeed (s_cur->crashSpeed)
#define s_fVertTimer (s_cur->vertTimer)
bool s_aiDriving = false, s_engineOn = true;
namespace EasyBikes { bool easy = false; bool Thrown(float strength) { return !easy && strength >= 0.25f; } }
float s_mountSettle = 0, s_fCollTimer = 0;
HavokBody::PhysicalRolloverState s_hkRollover;
Actor vehicle, replacementVehicle;
AnimData animation, replacementAnimation;
BaseProcess process, replacementProcess;
TESObjectREFR* resolved = &vehicle;
TESForm imod;
UInt8 bodyStorage[2], wrapperStorage[2];
NiAVObject roots[2];
TESObjectREFR proxyRefs[2];
UInt8* liveBody = nullptr;
UInt8* liveWorldObj = nullptr;
NiAVObject* liveRoot = nullptr;
TESObjectREFR* liveRef = nullptr;
unsigned bodyResolverReads = 0;
bool haveForm = true, nullResult = false, poisonResult = false;
bool requirePendingAtCallback = false;
unsigned action = 0, applications = 0, releases = 0, blurLogs = 0, tailLogs = 0;
unsigned absorbedLogs = 0, afterTail = 0, wallCallerTail = 0;
unsigned queued = 0, contacts = 0, engineImpacts = 0, shakes = 0, detonations = 0;
float nativeStrength = 0;
std::vector<unsigned> trace;
TESForm* LookupForm(UInt32 id)
{
    ++resolverReads;
    if (id == 0x166) return haveForm ? &imod : nullptr;
    return resolved && resolved->refID == id ? resolved : nullptr;
}
TESObjectREFR* ResolveVehicleRef(UInt32 id)
{
    return static_cast<TESObjectREFR*>(LookupForm(id));
}
void Log(const char* format, ...)
{
    if (std::strstr(format, "evt: IMPACT blur")) { ++blurLogs; trace.push_back(3); }
    else if (std::strstr(format, "hoverbike: absorbed")) { ++absorbedLogs; trace.push_back(5); }
    else { ++tailLogs; trace.push_back(4); }
}
void ReleaseSlowmo() { ++releases; }
PROFILE_REVISION
TOKENS
LIFECYCLE
UInt8* HkResolveBodyByID(UInt32 id, UInt8** outWorldObj, NiAVObject** outRoot,
    TESObjectREFR** outRef)
{
    assert(id == 90);
    ++bodyResolverReads;
    *outWorldObj = liveBody ? liveWorldObj : nullptr;
    *outRoot = liveBody ? liveRoot : nullptr;
    *outRef = liveBody ? liveRef : nullptr;
    return liveBody;
}
void Callback()
{
    switch (action) {
    case 0: break;
    case 1: RevisionStop(); s_driving = false; s_vehRefID = 0; break;
    case 2: RevisionStop(); RevisionStart(); break;
    case 3: RevisionReset(); break;
    case 4: s_cur = &other; break;
    case 5: resolved = &replacementVehicle; break;
    case 6: vehicle.baseProcess = &replacementProcess; break;
    case 7: process.animation = &replacementAnimation; break;
    case 8: s_driving = !s_driving; break;
    case 9: s_driveActive = !s_driveActive; break;
    case 10: s_vehRefID = 88; break;
    case 11: {
        Bank* saved = s_cur; s_cur = &other; RevisionStart(); s_cur = saved; break;
    }
    case 12: {
        Bank* saved = s_cur; s_cur = &other; RevisionStop(); s_cur = saved; break;
    }
    case 13: resolved = nullptr; break;
    case 14: RevisionReset(); RevisionStart(); break;
    case 15: vehicle.baseProcess = nullptr; break;
    case 16: s_mountPhase = 2; break;
    case 17: s_bailoutCoastPending.active = true; break;
    case 18: s_hkProxyID = 123; break;
    case 19: s_hkFollowID = 456; break;
    case 20: s_hkBody = &bodyStorage[1]; break;
    case 21: s_hkRoot = &roots[1]; break;
    case 22:
        resolved = &replacementVehicle;
        vehicle.baseProcess = reinterpret_cast<BaseProcess*>(std::uintptr_t(1));
        break;
    case 23: RevisionProfileLoad(); break;
    case 24: s_hkWorldObj = &wrapperStorage[1]; break;
    case 25: s_hkRef = &proxyRefs[1]; break;
    case 26: liveBody = nullptr; break;
    case 27: liveRef = &proxyRefs[1]; break;
    case 28: liveBody = &bodyStorage[1]; break;
    case 29: liveRoot = &roots[1]; break;
    case 30: liveWorldObj = &wrapperStorage[1]; break;
    case 31: RevisionProfileClear(); break;
    default: assert(false);
    }
}
template<class T> T CdeclCall(unsigned address, TESForm* form, float strength, std::nullptr_t)
{
    assert(address == 0x5299A0 && form == &imod && strength >= .25f && strength <= 1);
    if (requirePendingAtCallback) assert(s_impactBailoutPending);
    assert(!blurLogs);
    ++applications; nativeStrength = strength; trace.push_back(1);
    Callback();
    trace.push_back(2);
    return nullResult ? nullptr : poisonResult ? reinterpret_cast<T>(std::uintptr_t(1))
                                             : reinterpret_cast<T>(&imod);
}
FEEDBACK
LEGACY
LANDING_RESULT
struct { float vertical = 15, energyKJ = 40; bool chassis = true, bottomed = false; } s_landImpact;
bool BlockedFragment(TESObjectREFR* veh, float impactFrac)
{
    bool impactResponse = false;
    float impactCmd = 20, trueHoriz = 1, headingVel = 0, shakeMult = 1, shakeTime = 1;
    struct { float rebound = 0, tangent = 0; } response;
    BLOCKED
    assert(impactResponse);
    ++afterTail;
    return true;
}
bool LegacyBlockedFragment(TESObjectREFR*, float impactFrac)
{
    bool impactResponse = false;
    float impactCmd = 20, trueHoriz = 1, headingVel = 0, shakeMult = 1, shakeTime = 1;
    struct { float rebound = 0, tangent = 0; } response;
    OLD_BLOCKED
    assert(impactResponse);
    ++afterTail;
    return true;
}
VehicleStepLanding LandingFragment(TESObjectREFR* veh, float iFrac, bool flightAbsorbed)
{
    if (true) {
        if (true) {
            LANDING
    ++afterTail;
    return { true, 0, 0 };
}
VehicleStepLanding LegacyLandingFragment(TESObjectREFR*, float iFrac, bool flightAbsorbed)
{
    if (true) {
        if (true) {
            OLD_LANDING
    ++afterTail;
    return { true, 0, 0 };
}
void QueueCollisionDamage(float, bool tumble = false, float energyKJ = 0)
{
    assert(!tumble && energyKJ == 0); ++queued; trace.push_back(10);
}
void TriggerCameraShake(float, float, float, float) { ++shakes; trace.push_back(11); }
float Inertia() { return 2500; }
void EngineImpact(TESObjectREFR* veh, const NiVector3&, float)
{
    assert(veh == &vehicle); ++engineImpacts; trace.push_back(12);
}
void Detonate(UInt32 id) { assert(id == 77); ++detonations; trace.push_back(13); }
void Reset()
{
    s_playerSession = {}; other = {}; s_cur = &s_playerSession;
    s_bailoutCoastPending = {};
    s_cfg.bicycle = true; s_cfg.impactBlur = 1;
    s_cfg.cameraMotion = CameraMotionPolicy::kFull; s_cfg.cameraImpactEffectsEnabled = true;
    s_cfg.mass = 1200; s_cfg.crashDetonateSpeed = 12;
    s_cycleAPGeneration = s_playerRideGeneration = 0;
    s_aiDriving = false; s_engineOn = true; s_mountSettle = s_fCollTimer = 0;
    s_hkRollover = {};
    vehicle = {}; replacementVehicle = {};
    vehicle.refID = replacementVehicle.refID = 77;
    process.animation = &animation; replacementProcess.animation = &animation;
    vehicle.baseProcess = &process; resolved = &vehicle;
    haveForm = true; nullResult = poisonResult = requirePendingAtCallback = false;
    action = applications = releases = blurLogs = tailLogs = absorbedLogs = 0;
    afterTail = wallCallerTail = getterReads = resolverReads = 0;
    queued = contacts = engineImpacts = shakes = detonations = 0;
    nativeStrength = 0; trace.clear();
    s_profileLifetimeGeneration = 0; bodyResolverReads = 0;
    liveBody = nullptr; liveWorldObj = nullptr; liveRoot = nullptr; liveRef = nullptr;
}
void WithProxy()
{
    s_hkProxyID = 90;
    s_hkBody = liveBody = &bodyStorage[0];
    s_hkRoot = liveRoot = &roots[0];
    s_hkWorldObj = liveWorldObj = &wrapperStorage[0];
    s_hkRef = liveRef = &proxyRefs[0];
}
}
namespace VehicleImpact {
void SubmitContact(const Contact&) { ++Drivables::contacts; Drivables::trace.push_back(14); }
}
WALL_OWNER
namespace Drivables {
WallResponse::Result WallFragment()
{
    WallResponse::State state;
    state.fWallNear = true;
    BumperProbe::Sweep p;
    p.wallColumns = 3; p.reach = p.highReach = 108; p.depthTolerance = 25;
    p.halfWidth = 70; p.lx = -1; p.by = 1; p.oz = 30;
    for (int w = 0; w < 3; ++w) {
        p.dLow[w] = p.dHigh[w] = 40; p.colOwnerRef[w] = 42;
        p.colMaterial[w] = 5; p.colY[w] = 40;
    }
    float x = 0, y = 20, yaw = .2f;
    UInt32 hits = 0, rejects = 0;
    const auto result = WallResponse::Resolve(state, &vehicle, s_cfg, p,
        {x, y, yaw}, {0, 1, 1, .02f}, {hits, rejects},
        {Inertia, EngineImpact, Detonate, RespondToDrivingImpact});
    assert(queued == 1 && contacts == 1 && engineImpacts == 1 && shakes == 1 && detonations == 1);
    //the owner legitimately writes its impulse before feedback; cancellation stops its tail
    assert(y != 20 && hits == 1);
    if (!result.continuation) return result;
    if (result.impact) ++wallCallerTail;
    return result;
}
}
'''

CASES = r'''
int main()
{
    using namespace Drivables;
    unsigned cases = 0;
    for (unsigned resultMode = 0; resultMode < 3; ++resultMode) {
        for (unsigned a = 0; a <= 22; ++a) {
            Reset(); action = a; nullResult = resultMode == 1; poisonResult = resultMode == 2;
            requirePendingAtCallback = true;
            const bool valid = a == 0 || a == 11 || a == 12;
            assert(RespondToDrivingImpact(&vehicle, .6f) == valid);
            assert(applications == 1 && releases == 1 && s_playerSession.pending);
            assert(!other.pending && !tailLogs);
            assert(blurLogs == unsigned(valid));
            assert(trace == (valid ? std::vector<unsigned>{1, 2, 3}
                                  : std::vector<unsigned>{1, 2}));
            ++cases;
        }
    }
    //vehicle identity is checked before reading a process invalidated by the callback
    Reset(); action = 22;
    assert(!RespondToDrivingImpact(&vehicle, .6f) && getterReads == 1);
    ++cases;
    //cached and live proxy identities are independently checked after callback return
    for (unsigned resultMode = 0; resultMode < 3; ++resultMode) {
        for (unsigned a = 0; a <= 31; ++a) {
            Reset(); WithProxy(); action = a;
            nullResult = resultMode == 1; poisonResult = resultMode == 2;
            const bool valid = a == 0 || a == 11 || a == 12;
            assert(RespondToDrivingImpact(&vehicle, .6f) == valid);
            assert(applications == 1 && blurLogs == unsigned(valid));
            const bool needsLiveQuery = valid || (a >= 26 && a <= 30);
            assert(bodyResolverReads == unsigned(needsLiveQuery));
            ++cases;
        }
    }
    //static vehicle refs have no actor process; optional missing animation remains allowed
    for (unsigned variant = 0; variant < 5; ++variant) {
        Reset();
        if (variant == 0) vehicle.actor = false;
        if (variant == 1) vehicle.baseProcess = nullptr;
        if (variant == 2) process.animation = nullptr;
        if (variant == 3) { process.animation = nullptr; action = 7; }
        if (variant == 4) s_driving = s_driveActive = false;
        assert(RespondToDrivingImpact(&vehicle, .6f));
        assert(applications == 1 && blurLogs == 1);
        ++cases;
    }
    //nonplayer direct calls retain the conservative global token contract
    for (unsigned a : {0u, 2u, 3u, 5u, 6u, 7u, 11u, 12u, 16u, 18u, 21u}) {
        Reset(); other.cfg = s_cfg; s_cur = &other; action = a;
        assert(PulseImpactBlur(&vehicle, .6f) == (a == 0));
        assert(applications == 1 && blurLogs == unsigned(a == 0));
        ++cases;
    }
    //no-op gates leave the expensive token/native boundary untouched
    for (unsigned gate = 0; gate < 12; ++gate) {
        Reset();
        float strength = .6f;
        if (gate == 0) s_aiDriving = true;
        if (gate == 1) s_cur->passiveMotion = true;
        if (gate == 2) s_mountSettle = 1;
        if (gate == 3) strength = std::numeric_limits<float>::quiet_NaN();
        if (gate == 4) strength = .24f;
        if (gate == 5) s_hkRollover.active = s_hkRollover.blurSpent = true;
        if (gate == 6) s_cfg.impactBlur = 0;
        if (gate == 7) s_cfg.cameraImpactEffectsEnabled = false;
        if (gate == 8) s_cfg.cameraMotion = CameraMotionPolicy::kReduced;
        if (gate == 9) s_cfg.cameraMotion = CameraMotionPolicy::kOff;
        if (gate == 10) haveForm = false;
        if (gate == 11) s_cfg.impactBlur = std::numeric_limits<float>::infinity();
        assert(RespondToDrivingImpact(&vehicle, strength));
        assert(!applications && !getterReads && !blurLogs);
        assert(resolverReads == unsigned(gate == 10));
        assert(releases == unsigned(gate >= 2));
        assert(s_playerSession.pending == (gate >= 6));
        ++cases;
    }
    //native outcome does not decide ejection, and clamping precedes the call
    for (bool absorbed : {false, true}) {
        for (bool empty : {false, true}) {
            Reset(); nullResult = empty; s_cfg.impactBlur = 3;
            if (absorbed) {
                s_cfg.hoverBike = s_cfg.motorcycle = true;
                s_cur->flightAuthority = true;
            }
            assert(RespondToDrivingImpact(&vehicle, .6f));
            assert(nativeStrength == 1 && applications == 1);
            assert(s_playerSession.pending == !absorbed && absorbedLogs == unsigned(absorbed));
            ++cases;
        }
    }
    //direct visual feedback alone never decides ejection
    Reset(); assert(PulseImpactBlur(&vehicle, .6f));
    assert(!s_playerSession.pending && applications == 1);
    ++cases;
    //frozen helper reproduces stale blur logging after every invalidating callback
    for (unsigned a : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 13u, 16u, 17u, 18u, 19u, 20u, 21u, 23u, 31u}) {
        Reset(); action = a; requirePendingAtCallback = true;
        Legacy::RespondToDrivingImpact(.6f);
        assert(applications == 1 && blurLogs == 1 && s_playerSession.pending && !other.pending);
        ++cases;
    }
    //actual post-feedback blocked and landing fragments retain old-bank/replacement sentinels
    for (unsigned a : {0u, 2u, 4u, 5u, 11u, 16u, 17u, 18u, 20u, 21u}) {
        const bool valid = a == 0 || a == 11;
        for (bool empty : {false, true}) {
            Reset(); action = a; nullResult = empty;
            assert(BlockedFragment(&vehicle, .6f) == valid);
            assert(afterTail == unsigned(valid) && tailLogs == unsigned(valid));
            assert(s_playerSession.crashFrames == (valid ? 0u : 4u));
            assert(s_playerSession.crashSpeed == (valid ? 0 : 20));
            assert(other.crashFrames == 4 && other.crashSpeed == 20);
            ++cases;
            Reset(); action = a; nullResult = empty;
            assert(LandingFragment(&vehicle, .85f, false).continuation == valid);
            assert(afterTail == unsigned(valid) && tailLogs == unsigned(valid));
            assert(s_playerSession.vertTimer == (valid ? 0 : 1.5f) && other.vertTimer == 1.5f);
            ++cases;
        }
    }
    Reset(); action = 4;
    assert(LegacyBlockedFragment(&vehicle, .6f));
    assert(other.crashFrames == 0 && other.crashSpeed == 0 && afterTail == 1);
    ++cases;
    Reset(); action = 4;
    assert(LegacyLandingFragment(&vehicle, .85f, false).continuation);
    assert(other.vertTimer == 0 && afterTail == 1);
    ++cases;
    Reset(); action = 4;
    assert(LandingFragment(&vehicle, .85f, true).continuation);
    assert(!applications && afterTail == 1 && s_cur == &s_playerSession);
    ++cases;
    //the full wall owner calls the real feedback function and cancels before its log/caller reset
    for (unsigned a : {0u, 2u, 3u, 4u, 5u, 11u, 16u, 17u, 18u, 19u, 20u, 21u}) {
        Reset(); action = a;
        const bool valid = a == 0 || a == 11;
        const auto result = WallFragment();
        assert(result.continuation == valid && result.impact == valid);
        assert(applications == 1 && blurLogs == unsigned(valid));
        assert(tailLogs == unsigned(valid) && wallCallerTail == unsigned(valid));
        ++cases;
    }
    std::printf("impact feedback: %u cases; actual helper/token/wall owner and blocked/landing tails; baseline stale continuation reproduced\n", cases);
    std::puts("native callbacks doubled; full pre-contact calculations, whole lifecycle and outer coordinators not executed here");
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
    code = code.replace("INCLUDE_ROOT", include_root)
    for mode, output in compile_run(code + CASES, WORK, "impact", args.native).items():
        print(mode + ":\n" + output.decode().strip())


if __name__ == "__main__":
    main()

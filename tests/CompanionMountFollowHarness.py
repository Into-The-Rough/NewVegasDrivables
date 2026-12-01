#!/usr/bin/env python3

import os
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "Drivables.cpp").read_text()
owned = 'RideNavigation::Controls(' in source
if owned:
    source = (root / 'drivables/RideNavigation.cpp').read_text()
controls = source.index("DriveActions Controls(" if owned else "static DriveActions AiDriveActions(")
start = source.index("if (companionFollow", controls)
brace = source.index("{", start)
end, depth = brace + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
branch = source[brace:end]
if owned:
    branch = re.compile(r"bool companionFollow = [^;]+;").search(source, controls)[0] + "\n" + branch
if owned and "UInt32 index = ride.index;" in source:
    hold_start = source.index("UInt32 index = ride.index;", source.index("DriveActions Controls("))
    branch = source[hold_start:source.index("\n\t\tif (Racing::Controls(", hold_start)] + "\n" + branch
if owned:
    branch = branch.replace('ride.index', '(UInt32)(s_cur - s_aiSessions)')
    branch = branch.replace('ride.dismountStage', 's_cur->aiDismountStage')
    for field in ['groupSide', 'groupBack']:
        branch = branch.replace('state.' + field, 's_cur->' + field)
    for before, after in [('state.formation', 's_formationFollow'),
                          ('state.telemetry', 's_aiTelem'),
                          ('motion.heading', 's_heading'),
                          ('motion.measuredSpeed', 's_trueHorizMS'),
                          ('CruiseMS(state, config, globalTuning)', 'AiCruiseMS()'),
                          ('ForwardFeelers(veh, config, motion,', 'AiForwardFeelers(veh,')]:
        branch = branch.replace(before, after)

stubs = r'''
#include "dynamics/FormationFollow.h"
#include "dynamics/FormationPeople.h"
#include "dynamics/LeaderMotion.h"
#include "drivables/LivingMount.h"
#include <cassert>
#include <cstdio>
using UInt32 = unsigned;
struct TESObjectREFR {
    UInt32 refID = 1; struct { float x = 0, y = 0; } position; struct { float z = 0; } rotation; void* parentCell = nullptr;
    bool IsDeleted() { return false; } bool GetDisabled() { return false; } void* GetRefNiNode() { return nullptr; }
    bool IsActor() { return false; }
    struct { UInt32 refID = 0; }* baseForm = nullptr;
};
struct Actor : TESObjectREFR { bool GetDead() { return false; } };
struct TESForm : TESObjectREFR { bool GetIsReference() { return true; } };
TESForm* LookupForm(UInt32) { assert(false); return nullptr; }
UInt32 RideVehicleForDriver(UInt32) { return 0; }
enum { kRide_Companion = 4, kNav_Destination = 2 };
struct { UInt32 chaseTargetID = 0, leaderID = 0x14, destinationID = 0x14, mode = kNav_Destination; bool following = false;
    LeaderMotion::State leaderMotion; FormationPeople::Clearance people; float peopleTimer = 0; UInt32 peopleVehicle = 0; } state;
struct { UInt32 source = kRide_Companion; } ride;
struct Config {} config;
//the companion's horse, as RideNavigation reads its turn from the profile
const ReinLaw::Turn turn = ReinLaw::Mount(true, 75, .5f);
Config* ProfileForForm(UInt32) { return nullptr; }
struct NiVector3 { float x = 0, y = 0, z = 0; };
namespace PatrolRoads { bool Gap(UInt32, UInt32, float*) { return false; } bool Ahead(UInt32, float, NiVector3*, float*, float*) { return false; } }
constexpr float kFollowGap = 150.0f;
const char* endReason = nullptr;
struct { float brake = 0; operator FormationFollow::Command() const { assert(false); return {}; } } a;
struct Bank { unsigned aiDismountStage = 0; float groupSide = 0, groupBack = 0; };
Bank s_aiSessions[8];
Bank* s_cur = s_aiSessions;
FormationFollow::State s_formationFollow;
float s_heading = 0, s_trueHorizMS = 0, s_aiTelem = 0;
unsigned probes = 0;
namespace AiSteering { using Command = FormationFollow::Command; }
namespace HorseMount {
    bool mounting = false, dismounting = false, action = false;
    bool AiMountClipActive(unsigned) { return mounting; }
    bool AiDismountClipActive(unsigned) { return dismounting; }
    bool AiActionActive(unsigned) { return action; }
    bool AiActionCoasts(unsigned) { return false; }
}
namespace CompanionMounts {
    struct FollowTarget { float x = 800, y = 0, velX = 0, velY = 0; bool trail = true; };
    bool GetFollowTarget(float, float, FollowTarget&) { return true; }
}
float AiCruiseMS() { return 9; }
unsigned peopleScans = 0;
namespace WanderPeople {
    void Following(FormationPeople::Clearance&, TESObjectREFR*, float, float nose, float tail, float halfWidth) {
        assert(nose > 0 && tail > 0 && halfWidth > 0); ++peopleScans;
    }
}
float EffectiveDynamicsFrontDistance(const Config&) { return 140; }
float EffectiveDynamicsRearDistance(const Config&) { return 120; }
float EffectiveDynamicsHalfTrack(const Config&, float fallback) { return fallback; }
float PlanningBraking(const Config&) { return 6; }
void AiForwardFeelers(TESObjectREFR*, float&, float&, float&) { ++probes; }
template<class... Args> void Log(const char*, Args...) {}
AiSteering::Command Follow(TESObjectREFR* veh, float dt) {
    AiSteering::Command cmd;
'''

checks = r'''
int main() {
    TESObjectREFR horse;
    constexpr float dt = 1.0f / 60.0f;
    for (unsigned hold = 0; hold < 3; ++hold) {
        HorseMount::mounting = hold == 0;
        HorseMount::dismounting = hold == 1;
        s_cur->aiDismountStage = hold == 2;
        for (unsigned frame = 0; frame < 900; ++frame) {
            auto command = Follow(&horse, dt);
            assert(command.throttle == 0 && command.reverse == 0 && command.steer == 0);
            assert(s_formationFollow.recoveries == 0 && s_formationFollow.stuckTime == 0);
        }
    }
    assert(probes == 0 && peopleScans == 0);
    HorseMount::mounting = HorseMount::dismounting = false;
    s_cur->aiDismountStage = 0;
    auto released = Follow(&horse, dt);
    assert(released.throttle > 0 && released.steer > 0 && released.reverse == 0 && peopleScans == 1);

    //the follow branch must keep feeding the paired pivot while motion coasts.
    HorseMount::action = true;
    LivingMount::State motion = {};
    LivingMount::Params params = {
        708.75f, 91.875f, 183.75f, 45.0f, 216.7685f, 140.0f,
        708.75f, 420.0f, 336.0f, 260.0f, 84.375f
    };
    unsigned pivotFrames = 0;
    for (unsigned frame = 0; frame < 300; ++frame) {
        auto command = Follow(&horse, dt);
        LivingMount::Input coast = {0, 0, 0, command.steer, false, true};
        auto output = LivingMount::Step(motion, params, coast, 91.875f, dt);
        s_heading = motion.heading;
        if (output.pivot > 0.05f) ++pivotFrames;
        assert(command.reverse == 0 && s_formationFollow.recoveries == 0);
        assert(s_formationFollow.stuckTime == 0);
    }
    assert(pivotFrames > 60);
    assert(std::fabs(s_heading - 1.57079633f) < 0.1f);

    s_formationFollow.phase = FormationFollow::kReversing;
    s_formationFollow.reverseTime = 1;
    assert(Follow(&horse, dt).reverse == 0);
    assert(s_formationFollow.phase == FormationFollow::kFollowing);
    HorseMount::action = false;
    auto forward = Follow(&horse, dt);
    assert(forward.throttle > 0 && forward.reverse == 0);
    LivingMount::Input go = {forward.throttle, 0, 0, forward.steer, false, false};
    LivingMount::Step(motion, params, go, 91.875f, dt);
    assert(motion.speed > 0);

    //a real obstruction after the action must still enter ordinary recovery.
    for (unsigned frame = 0; frame < 150 && s_formationFollow.recoveries == 0; ++frame)
        Follow(&horse, dt);
    assert(s_formationFollow.recoveries == 1);
    std::puts("PASS production companion follow branch: mount holds, sustained pivot, departure and real stall");
}
'''

with tempfile.TemporaryDirectory(prefix="companion-follow-") as directory:
    path = Path(directory)
    (path / "follow.cpp").write_text(stubs + branch + "\nreturn cmd;\n}\n" + checks)
    for mode, flags in (
        ("release", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ):
        executable = path / mode
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra",
                        "-Wno-missing-field-initializers", *flags, "-I", str(root),
                        str(path / "follow.cpp"), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)

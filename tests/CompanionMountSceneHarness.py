#!/usr/bin/env python3

import os
import argparse
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
horse = (root / "drivables/HorseMount.cpp").read_text()
parser = argparse.ArgumentParser()
parser.add_argument('--core', type=Path, default=root / 'Drivables.cpp')
core = parser.parse_args().core.read_text()
core = core.replace('s_cur->navigation.groupSlot', 's_cur->groupSlot')


def block(source, signature):
    start = source.index(signature)
    brace = source.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


stubs = r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <limits>
using UInt32 = unsigned;
struct NiNode {};
struct NiVector3 { float x = 0, y = 0, z = 0; NiVector3() = default; NiVector3(float a, float b, float c) : x(a), y(b), z(c) {} };
struct Actor;
struct AnimData { Actor* actor; NiNode* nSceneRoot; };
struct Cell {
    bool attached = true;
    bool interior = false;
    void* worldSpace = nullptr;
    bool IsAttached() { return attached; }
    bool IsInterior() { return interior; }
};
using TESObjectCELL = Cell;
struct Process {
    unsigned processLevel = 0;
    AnimData* data = nullptr;
    unsigned reads = 0;
    AnimData* GetAnimData() { assert(processLevel == 0); ++reads; return data; }
};
struct TESObjectREFR {
    Cell* parentCell = nullptr;
    bool actor = true;
    bool IsActor() { return actor; }
};
struct Actor : TESObjectREFR {
    bool deleted = false, disabled = false;
    Process* baseProcess = nullptr;
    NiNode* root = nullptr;
    NiVector3 position = {};
    unsigned rootReads = 0;
    bool IsDeleted() { return deleted; }
    bool GetDisabled() { return disabled; }
    NiNode* GetRefNiNode() {
        assert(parentCell && parentCell->attached && baseProcess && baseProcess->processLevel == 0);
        ++rootReads;
        return root;
    }
};
struct PlayerCharacter {
    static Actor* GetSingleton() { return nullptr; }
};
struct Bank { unsigned groupSlot = 0; float heading = 0; };
Bank bank, s_playerSession;
Bank* s_cur = &bank;
constexpr unsigned LAYER_CAMERAPICK = 37;
struct GroundProbePolicy { bool parkedSupport = false; float axleZ = 0; };
unsigned groundCalls = 0, rayCalls = 0;
bool groundHit = true, completeRay = true;
float floorZ = 0, normalZ = 1;
unsigned blockedRay = 0;
UInt32 VehicleFilterInfo(Actor*, unsigned layer) { return layer; }
bool ProbeGroundSelected(float, float, float, unsigned, float* z, void*, void*,
    Actor*, Actor*, void*, void*, NiVector3* normal, void*, GroundProbePolicy* policy) {
    ++groundCalls;
    assert(policy->parkedSupport);
    *z = floorZ;
    *normal = {0, 0, normalZ};
    return groundHit;
}
bool ProbeRay(float, float, float, float, float, float, unsigned, float*,
    void*, void*, void*, void*, void*, bool, bool* complete) {
    ++rayCalls;
    *complete = completeRay;
    return blockedRay && (rayCalls % 2 == blockedRay % 2);
}
'''

checks = r'''
int main() {
    Cell cell, otherCell;
    NiNode riderRoot, horseRoot;
    Actor rider, horse;
    AnimData riderData{&rider, &riderRoot}, horseData{&horse, &horseRoot};
    Process riderProcess{0, &riderData}, horseProcess{0, &horseData};
    rider.parentCell = horse.parentCell = &cell;
    rider.baseProcess = &riderProcess; horse.baseProcess = &horseProcess;
    rider.root = &riderRoot; horse.root = &horseRoot;
    assert(StableAiPair(&rider, &horse));
    auto reject = [&](Actor* actor, const char* expected, bool animationRead) {
        const char* failure = nullptr;
        riderProcess.reads = 0;
        assert(!StableActorAnimData(actor, &failure));
        assert(!std::strcmp(failure, expected));
        assert((riderProcess.reads != 0) == animationRead);
    };
    reject(nullptr, "missing-actor", false);
    rider.deleted = true; reject(&rider, "deleted", false); rider.deleted = false;
    rider.disabled = true; reject(&rider, "disabled", false); rider.disabled = false;
    rider.parentCell = nullptr; reject(&rider, "no-cell", false); rider.parentCell = &cell;
    cell.attached = false; reject(&rider, "cell-not-attached", false); cell.attached = true;
    rider.baseProcess = nullptr; reject(&rider, "no-process", false); rider.baseProcess = &riderProcess;
    for (unsigned level = 1; level <= 3; ++level) {
        riderProcess.processLevel = level;
        reject(&rider, "process-not-high", false);
    }
    riderProcess.processLevel = 0;
    rider.root = nullptr; reject(&rider, "no-3d", false); rider.root = &riderRoot;
    riderProcess.data = nullptr; reject(&rider, "no-animation-data", true); riderProcess.data = &riderData;
    riderData.actor = &horse; reject(&rider, "animation-actor-mismatch", true); riderData.actor = &rider;
    riderData.nSceneRoot = &horseRoot;
    reject(&rider, "animation-root-mismatch", true); riderData.nSceneRoot = &riderRoot;
    horse.parentCell = &otherCell;
    assert(!StableAiPair(&rider, &horse));
    int world, otherWorld;
    cell.worldSpace = otherCell.worldSpace = &world;
    assert(StableAiPair(&rider, &horse));
    otherCell.attached = false;
    horse.rootReads = horseProcess.reads = 0;
    assert(!StableAiPair(&rider, &horse));
    assert(horse.rootReads == 0 && horseProcess.reads == 0);
    otherCell.attached = true;
    horseProcess.processLevel = 1;
    assert(!StableAiPair(&rider, &horse));
    assert(horse.rootReads == 0 && horseProcess.reads == 0);
    horseProcess.processLevel = 0;
    horseData.nSceneRoot = &riderRoot;
    assert(!StableAiPair(&rider, &horse)); horseData.nSceneRoot = &horseRoot;
    otherCell.worldSpace = &otherWorld;
    assert(!StableAiPair(&rider, &horse)); otherCell.worldSpace = &world;
    cell.interior = true;
    assert(!StableAiPair(&rider, &horse)); cell.interior = false;
    otherCell.interior = true;
    assert(!StableAiPair(&rider, &horse)); otherCell.interior = false;
    horse.parentCell = nullptr;
    assert(!StableAiPair(&rider, &horse));
    horse.parentCell = &cell;
    cell.interior = true;
    assert(StableAiPair(&rider, &horse)); cell.interior = false;
    horse.actor = false; assert(!StableAiPair(&rider, &horse)); horse.actor = true;
    assert(StableAiPair(&rider, &horse));

    NiVector3 point = {};
    auto find = [&]() { groundCalls = rayCalls = 0; return FindCompanionMountCatchupPoint(&horse, point); };
    assert(find() && point.x < 0 && point.y < 0 && point.z == 4);
    bank.groupSlot = 1;
    assert(find() && point.x > 0);
    groundHit = false;
    assert(!find() && groundCalls == 3 && rayCalls == 0); groundHit = true;
    floorZ = -200;
    assert(!find()); floorZ = 0;
    normalZ = 0.3f;
    assert(!find()); normalZ = 1;
    completeRay = false;
    assert(!find()); completeRay = true;
    blockedRay = 1; assert(!find());
    blockedRay = 2; assert(!find());
    blockedRay = 0;
    floorZ = std::numeric_limits<float>::quiet_NaN();
    assert(!find()); floorZ = 0;
    s_playerSession.heading = std::numeric_limits<float>::quiet_NaN();
    assert(!find() && groundCalls == 0 && rayCalls == 0);
    std::puts("PASS actual scene readiness guards and catchup ground/clearance contract");
}
'''

if 'CompanionMountCatchup::Update(' in core:
    point = block((root / 'drivables/CompanionMountCatchup.cpp').read_text(), 'static bool FindPoint(')
    point = point.replace('FindPoint(', 'FindCompanionMountCatchupPoint(', 1)
    stubs = stubs.replace('using UInt32 = unsigned;', 'using UInt32 = unsigned;using UInt8=unsigned char;using SInt32=int;')
    stubs = stubs.replace('struct Cell {', 'class TESObjectCELL {public:').replace('using TESObjectCELL = Cell;', 'using Cell = TESObjectCELL;')
    stubs = stubs.replace('struct GroundProbePolicy { bool parkedSupport = false; float axleZ = 0; };',
        '#include "drivables/SceneQueries.h"\nusing namespace Drivables;')
    stubs = stubs.replace('GroundProbePolicy* policy)', 'const GroundProbePolicy* policy)')
    stubs += r'''
namespace CompanionCatchupAccess {
struct Destination {UInt32 leaderID;float heading;UInt8 slot;};
Destination ReadDestination(){return {0,s_playerSession.heading,(UInt8)s_cur->groupSlot};}
}
namespace RideNavigationAccess {
SceneQueries::Context GroundContext(){return {};}
SceneQueries::Context RayContext(){return {};}
}
namespace Drivables::SceneQueries {
bool ProbeGroundSelected(const Context&,const GroundRequest& request,const GroundOutputs& output){
 return ::ProbeGroundSelected(request.position.x,request.position.y,request.position.z,request.filterInfo,
 output.height,nullptr,nullptr,(Actor*)request.ignoreA,(Actor*)request.ignoreB,nullptr,nullptr,
 output.normal,nullptr,request.policy);
}
bool ProbeRay(const Context&,const RayRequest& request,const RayOutputs& output){
 return ::ProbeRay(request.from.x,request.from.y,request.from.z,request.to.x,request.to.y,request.to.z,
 request.filterInfo,output.fraction,nullptr,nullptr,nullptr,nullptr,nullptr,request.skipDriveBody,output.complete);
}
}
'''
else:
    point = block(core, 'static bool FindCompanionMountCatchupPoint(')

source = stubs + "\n".join([
    block(horse, "static AnimData* StableActorAnimData("),
    block(horse, "static bool StableAiPair("),
    point,
]) + checks

with tempfile.TemporaryDirectory(prefix="companion-scene-") as directory:
    path = Path(directory)
    (path / "scene.cpp").write_text(source)
    for mode, flags in (
        ("release", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ):
        executable = path / mode
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra",
                        *flags, '-I', str(root), str(path / "scene.cpp"), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)

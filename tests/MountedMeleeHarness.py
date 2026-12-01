#!/usr/bin/env python3
"""Compile the production swing owner with engine/callback boundaries instrumented."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/MountedMelee.cpp").read_text()
source = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
replacements = {
    "CdeclCall<double>(0x9A69C0, player, weapon)": "NativeReach(player, weapon)",
    "ThisCall<void*>(0x4543C0, queryCell)": "NativeWorld(queryCell)",
    "ThisCall(0x899CB0, player, target, uint8_t(0), static_cast<void*>(nullptr), uint8_t(0))":
        "NativeHit(player, target, uint8_t(0), static_cast<void*>(nullptr), uint8_t(0))",
}
for original, replacement in replacements.items():
    assert source.count(original) == 1, original
    source = source.replace(original, replacement)
assert "ThisCall(" not in source and "CdeclCall<" not in source

fixture = r"""
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <vector>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
using SInt32 = int32_t;
struct NiVector3 {
    float x = 0, y = 0, z = 0;
    NiVector3() = default;
    NiVector3(float a, float b, float c):x(a),y(b),z(c){}
};
struct AnimData {};
struct TESObjectCELL {
    bool attached = true, world = true;
    bool IsAttached() const { return attached; }
};
class TESForm {
public:
    UInt32 refID = 0;
    unsigned typeID = 0;
    bool actor = false, deleted = false;
    bool IsActor() const { return actor; }
};
constexpr unsigned kFormType_TESObjectWEAP = 40, LAYER_CAMERAPICK = 37;
class TESObjectWEAP: public TESForm {};
class TESObjectREFR: public TESForm {
public:
    NiVector3 position, rotation;
    TESObjectCELL* parentCell = nullptr;
    bool IsDeleted() const { return deleted; }
};
struct ContChangesEntry { TESForm* type = nullptr; };
class BaseProcess {
public:
    ContChangesEntry equipped;
    ContChangesEntry* GetWeaponInfo() { return &equipped; }
};
class Actor: public TESObjectREFR {
public:
    BaseProcess* baseProcess = nullptr;
    bool dead = false;
    bool GetDead() const { return dead; }
};
class PlayerCharacter: public Actor {};
struct GridCellArray { TESObjectCELL** gridCells = nullptr; UInt32 gridSize = 0; };
struct TES {
    TESObjectCELL* currentInterior = nullptr;
    GridCellArray* gridCellArray = nullptr;
    static TES* GetSingleton();
};
TES tes;
TES* TES::GetSingleton() { return &tes; }
struct Node { Actor* data = nullptr; Node* next = nullptr; };
struct List { Node head; Node* Head() { return &head; } };
struct ProcessManager {
    List highActors;
    static ProcessManager* Get();
};
ProcessManager processManager;
ProcessManager* ProcessManager::Get() { return &processManager; }
std::vector<TESForm*> forms;
TESForm* LookupForm(UInt32 id) {
    for (TESForm* form: forms) if (form->refID == id) return form;
    return nullptr;
}
#include "drivables/MountedMeleeState.h"
#include "drivables/RideContinuation.h"
#include "drivables/SceneQueries.h"
using namespace Drivables::MountedMelee;
TESObjectCELL cell;
BaseProcess playerProcess, mountProcess;
PlayerCharacter player;
Actor mount, actors[4];
TESObjectWEAP sword, replacementSword;
Node nodes[4];
Frame frame;
PoseStatus poseStatus;
PoseAdapter adapter;
unsigned generation = 1, requests = 0, releases = 0, hits = 0, rays = 0, logs = 0;
unsigned lastTarget = 0;
bool admit = true, clearRay = true, rayComplete = true, rayHit = false;
UInt32 rayHitID = 0;
float rayFraction = 1;
std::vector<UInt32> rayOwners;
std::function<void()> onRequest, onRead, onRelease, onRay, onHit, onReach;
namespace Drivables {
namespace RideContinuation {
Token Capture(Actor* a, AnimData*, bool) {
    Token t; t.generation = generation; t.actor = a; t.actorID = a ? a->refID : 0;
    t.process = a ? a->baseProcess : nullptr; return t;
}
bool Current(const Token& t) {
    return t.generation == generation && LookupForm(t.actorID) == t.actor
        && (!t.actor || t.actor->baseProcess == t.process);
}
PlayerToken CapturePlayer(TESObjectREFR* v) {
    PlayerToken t; t.generation = generation; t.vehicle = v; t.vehicleID = v->refID; return t;
}
bool CurrentPlayer(const PlayerToken& t) {
    return t.generation == generation && LookupForm(t.vehicleID) == t.vehicle;
}
}
UInt32 VehicleFilterInfo(TESObjectREFR*, UInt8 layer) { assert(layer == LAYER_CAMERAPICK); return 0x10000 | layer; }
bool IsRegisteredVehicleActor(TESObjectREFR* actor) { return actor == &mount; }
namespace SceneQueries {
bool ProbeRay(const Context& context, const RayRequest& request, const RayOutputs& out) {
    assert(!context.driveBody && !context.looseBody && !request.skipDriveBody);
    assert(request.from.z == frame.saddle.z && request.filterInfo == (0x10000 | LAYER_CAMERAPICK));
    ++rays;
    *out.fraction = rayFraction;
    *out.complete = rayComplete;
    *out.actorRefID = rayOwners.empty() ? rayHitID : rayOwners[std::min<size_t>(rays - 1, rayOwners.size() - 1)];
    if (onRay) onRay();
    return rayHit;
}
}
}
void Log(const char*, ...) { ++logs; }
double NativeReach(PlayerCharacter*, TESObjectWEAP*) { if (onReach) onReach(); return 96; }
void* NativeWorld(TESObjectCELL* c) { return c->world ? c : nullptr; }
void NativeHit(PlayerCharacter*, Actor*, uint8_t, void*, uint8_t);
SOURCE
void NativeHit(PlayerCharacter* p, Actor* target, uint8_t power, void* projectile, uint8_t kind) {
    assert(p == &player && !power && !projectile && !kind);
    assert(Drivables::MountedMelee::s_swing.consumed && Drivables::MountedMelee::s_updating);
    ++hits; lastTarget = target->refID;
    if (onHit) onHit();
}
bool Request(PlayerCharacter* p, uint32_t serial, bool, bool) {
    assert(p == &player); ++requests;
    poseStatus = {PoseState::Pending, serial, serial, 0, .8f, .4f};
    if (onRequest) onRequest();
    return admit;
}
PoseStatus Read(uint32_t serial) {
    assert(serial == poseStatus.serial);
    PoseStatus copy = poseStatus;
    if (onRead) onRead();
    return copy;
}
void Release(uint32_t serial) {
    ++releases;
    if (serial == poseStatus.serial) poseStatus.state = PoseState::Released;
    if (onRelease) onRelease();
}
void Setup() {
    onRequest = onRead = onRelease = onRay = onHit = onReach = {};
    adapter = {Request, Read, Release};
    Reset(adapter);
    ++generation;
    player = {}; mount = {}; sword = {}; replacementSword = {};
    player.refID = 1; player.actor = true; player.baseProcess = &playerProcess; player.parentCell = &cell;
    mount.refID = 2; mount.actor = true; mount.baseProcess = &mountProcess; mount.parentCell = &cell;
    sword.refID = 3; sword.typeID = kFormType_TESObjectWEAP;
    replacementSword.refID = 4; replacementSword.typeID = kFormType_TESObjectWEAP;
    playerProcess.equipped.type = &sword;
    forms = {&player, &mount, &sword, &replacementSword};
    for (unsigned i = 0; i < 4; ++i) {
        actors[i] = {}; actors[i].refID = 20 + i; actors[i].actor = true; actors[i].parentCell = &cell;
        actors[i].position = {float(i * 5), 50 + float(i * 5), 0};
        forms.push_back(&actors[i]);
        nodes[i] = {&actors[i], i < 3 ? &nodes[i + 1] : nullptr};
    }
    processManager.highActors.head = nodes[0];
    cell.attached = cell.world = true; tes.currentInterior = &cell; tes.gridCellArray = nullptr;
    frame = {}; frame.player = &player; frame.mount = &mount; frame.weapon = &sword;
    frame.saddle = {0, 0, 60}; frame.aimY = 1; frame.eligible = true; frame.dt = .05f; frame.bufferEnabled = true;
    poseStatus = {};
    requests = releases = hits = rays = logs = lastTarget = 0;
    admit = clearRay = rayComplete = true; rayHit = false; rayHitID = 0; rayFraction = 1; rayOwners.clear();
}
void StartSwing() {
    frame.pressed = true; Update(frame, adapter); frame.pressed = false;
    assert(Active());
}
void Observe(float elapsed, float dt = .05f) {
    poseStatus.state = PoseState::Playing; poseStatus.elapsed = elapsed; frame.dt = dt;
    Update(frame, adapter);
}
void BeforeStrike() {
    StartSwing(); Observe(.05f); Observe(.2f, .15f); Observe(.35f, .15f);
}
void Strike() { BeforeStrike(); Observe(.45f, .1f); }
int main() {
    Setup(); Strike(); assert(hits == 1 && rays == 1 && lastTarget == 20);
    Observe(.5f); Observe(.6f, .1f); assert(hits == 1);
    frame.pressed = true; Observe(.65f); Observe(.7f); frame.pressed = false;
    Observe(.8f, .1f); assert(releases == 1 && requests == 1);
    frame.dt = .05f; Update(frame, adapter); assert(requests == 2 && hits == 1);
    Observe(.1f); Observe(.3f, .2f); Observe(.45f, .15f); assert(hits == 2);

    Setup(); StartSwing(); Update(frame, adapter); Update(frame, adapter);
    assert(!hits && !rays); Observe(.2f); Observe(.4f, .2f); assert(hits == 1);
    Setup(); StartSwing(); frame.dt = .2f; Update(frame, adapter); Update(frame, adapter);
    assert(!Active() && !hits);
    Setup(); StartSwing(); frame.dt = .2f; Update(frame, adapter);
    Observe(.1f, .2f); assert(!Active() && !hits);
    Setup(); StartSwing(); Observe(.45f); Observe(.6f, .15f); assert(!hits);
    Setup(); BeforeStrike(); Observe(.7f, .1f); assert(!Active() && !hits);
    Setup(); BeforeStrike(); Observe(.1f); assert(!Active() && !hits);
    Setup(); BeforeStrike(); ++poseStatus.sequenceEpoch; Observe(.45f); assert(!Active() && !hits);
    Setup(); BeforeStrike(); poseStatus.state = PoseState::Lost; Update(frame, adapter); assert(!Active() && !hits);
    Setup(); BeforeStrike(); playerProcess.equipped.type = &replacementSword; Update(frame, adapter);
    assert(!Active() && !hits);
    Setup(); BeforeStrike(); frame.paused = true; Update(frame, adapter); assert(!Active() && !hits);
    Setup(); BeforeStrike(); ++generation; Update(frame, adapter); assert(!Active() && !hits);

    Setup(); rayComplete = false; Strike(); assert(!hits && rays == 3);
    Setup(); rayHit = true; rayHitID = mount.refID; Strike(); assert(!hits && rays == 3);
    Setup(); rayHit = true; rayHitID = player.refID; Strike(); assert(!hits && rays == 3);
    Setup(); rayHit = true; rayHitID = 0; Strike(); assert(!hits && rays == 3);
    Setup(); rayHit = true; rayOwners = {999, 21}; Strike(); assert(hits == 1 && rays == 2 && lastTarget == 21);
    Setup(); rayHit = true; rayHitID = 20; Strike(); assert(hits == 1 && rays == 1);
    Setup(); rayFraction = std::numeric_limits<float>::quiet_NaN(); Strike(); assert(!hits && rays == 3);
    Setup(); cell.attached = false; Strike(); assert(!hits && !rays);
    Setup(); cell.world = false; Strike(); assert(!hits && !rays);
    Setup(); tes.currentInterior = nullptr; Strike(); assert(!hits && !rays);
    Setup(); TESObjectCELL* cells[] = {&cell}; GridCellArray grid{cells,1};
    tes.currentInterior = nullptr; tes.gridCellArray = &grid; Strike(); assert(hits == 1);
    Setup(); onRay = [] { ++generation; }; Strike(); assert(!hits && rays == 1 && !Active());
    Setup(); onRay = [] { playerProcess.equipped.type = &replacementSword; };
    Strike(); assert(!hits && rays == 1);
    Setup(); onRay = [] { actors[0].deleted = true; actors[1].deleted = true; actors[2].deleted = true; };
    Strike(); assert(!hits && rays == 3);
    Setup(); onRay = [] { actors[0].position.y += 200; actors[1].position.y += 200; actors[2].position.y += 200; };
    Strike(); assert(!hits && rays == 3);
    Setup(); onRequest = [] { ++generation; }; frame.pressed = true; Update(frame, adapter);
    assert(!Active() && !hits);
    Setup(); BeforeStrike(); onRead = [] { ++generation; }; Observe(.45f);
    assert(!Active() && !hits && !rays);
    Setup(); onReach = [] { ++generation; }; Strike(); assert(!hits && !rays && !Active());
    Setup(); onHit = [] {
        frame.pressed = true; Update(frame, adapter);
        assert(requests == 1);
        actors[0].deleted = true;
        Reset(adapter);
        ++generation;
    };
    Strike(); assert(hits == 1 && !Active() && logs == 1);
    Setup(); onHit = [] { ++generation; }; Strike(); assert(hits == 1 && !Active());
    Setup(); onRelease = [] { ++generation; }; Strike();
    Observe(.6f, .15f); Observe(.8f, .2f); assert(!Active() && hits == 1);

    Setup(); frame.bufferEnabled = false; Strike(); frame.pressed = true;
    Observe(.6f, .15f); Observe(.8f, .2f); frame.pressed = false; Update(frame, adapter);
    assert(requests == 1 && !Active());
    Setup(); Strike(); frame.pressed = true; Observe(.65f, .2f); frame.pressed = false;
    Observe(.8f, .15f); poseStatus.state = PoseState::Releasing; frame.dt = .2f;
    Update(frame, adapter); Update(frame, adapter); poseStatus.state = PoseState::Released;
    frame.dt = .05f; Update(frame, adapter); assert(!Active() && requests == 1);
    Setup(); frame.pressed = true; admit = false; Update(frame, adapter); assert(!Active());
    Setup(); frame.dt = std::numeric_limits<float>::quiet_NaN(); Update(frame, adapter); assert(!Active());
    std::puts("mounted melee: production state, obstruction, ownership and callback cases passed");
}
"""
fixture = fixture.replace("SOURCE", source)
with tempfile.TemporaryDirectory(prefix="mounted-melee-") as directory:
    directory = Path(directory)
    cpp = directory / "mounted_melee.cpp"
    cpp.write_text(fixture)
    for label, flags in [
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        exe = directory / label
        subprocess.run(["g++", "-std=c++17", *flags, "-Wall", "-Wextra", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

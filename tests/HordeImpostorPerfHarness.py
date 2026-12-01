"""Check production crowd forces and visibility work against gameplay contracts."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HordeImpostors.cpp").read_text()
grid = source[source.index("\tstatic void BuildGrid("):source.index("\n\t//the costly half")]
nearest = source[source.index("\tbool TakeNearest("):source.index("\n\tbool TakeContact(")]
visual = source[source.index("\t\t\tbool sprite ="):source.index("\n\t\tunsigned offset =")]
visual = visual.rsplit("\n\t\t}", 1)[0]
steering = source[source.index("\tstatic void Steer("):source.index("\n\tstatic void Replenish(")]
individualise = source[source.index("\tstatic void Individualise("):source.index("\n\tstatic void Respawn(")]
motion = source[source.index("\t\t\tunsigned band ="):source.index("\t\t\tbool sprite =")]
constants = "\n".join(line for line in source.splitlines() if re.match(
    r"\s*(?:constexpr|static const)\s+(?:float|unsigned)\s+"
    r"(?:kPoses|kLodDistance|kLodStride|kHiddenSteerSeconds|kStandoffBand|kReachMin|kWalkShare|kCycleSeconds|kGaitSpeed)\b", line))
assert source.index("if (obstacleDistance < keep)") < source.index("unsigned band =")
assert not re.search(r"\b(?:continue|return)\b", motion), "steering must not skip movement or animation"
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>
#include "drivables/HordeElementPolicy.h"
#include "drivables/HordeImpostors.h"
#define __thiscall
namespace HordeElementPolicy = Drivables::HordeElementPolicy;
using Params = Drivables::HordeImpostors::Params;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiBound { NiVector3 center; float radius; NiBound(float x,float y,float z,float r):center{x,y,z},radius(r){} };
struct NiMatrix33 { float heading = 0; };
struct Transform { NiVector3 translate; NiMatrix33 rotate; float scale = 1; };
struct Node { bool hidden = false; Transform m_transformLocal; void SetHidden(bool value) { hidden = value; } };
struct Data {};
struct Shape { Data* geometryData = nullptr; };
struct Impostor {
    NiVector3 position;
    bool removed = false, sprite = false, clawing = false;
    float scale = 1, heading = 0, phase = 0;
    float steerTime = 0, steerDelay = 0, wanderPhase = 0, targetHeading = 0;
    float moveX = 0, moveY = 0, drive = .4f, speedScale = 1, reach = 1, margin = 0, groundZ = 0;
    bool steeringDeferred = false;
    int pose = -1;
    unsigned gait = 0, level = 0, shownGait = 0;
    Node* node = nullptr;
    Shape* shape = nullptr;
    HordeElementPolicy::State elements;
};
constexpr float kSeparation = 48, kGridCell = kSeparation;
constexpr unsigned kGridSpan = 200, kAttackGait = 2;
constexpr float kSpriteHysteresis = 100, kSpriteBoundHeight = 64, kSpriteBoundRadius = 128;
constexpr float kViewMargin = 128, kViewSpread = .2f, kBudgetBin = 16;
constexpr unsigned kBudgetBins = 512, kSpriteAngles = 16, kSpriteFrames = 32;
static short s_grid[kGridSpan*kGridSpan], s_next[6000];
static unsigned s_pairTests = 0, s_frame = 0, s_meshes = 0, updates = 0, replacements = 0;
static unsigned s_spriteBins[kBudgetBins] = {};
static unsigned s_band[3] = {}, s_steers = 0, s_deferredSteers = 0, terrainCalls = 0;
static float terrainHeight = 12;
static std::mt19937 s_rng{17};
struct NiPoint2 { float x, y; };
struct TES {
    bool GetTerrainHeight(NiPoint2*, float* height) { ++terrainCalls; *height = terrainHeight; return true; }
} terrain;
static bool s_spritesReady = true, s_elementsReady = true, s_attackReady = true, inView = true;
static Data poseData;
static Data* s_poseData[2][3][32];
static std::vector<Impostor> s_impostors;
static unsigned s_promoted = 0;
static bool playerPresent = true;
struct PlayerCharacter {
    NiVector3 position;
    static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return playerPresent ? &player : nullptr; }
static void Destroy(Impostor&) {}
struct Request { NiVector3 position; unsigned cell; float scale; unsigned bin; };
static std::vector<Request> s_spriteRequests;
struct Batch {
    unsigned calls = 0;
    float ViewTurns(const NiVector3&, float) { ++calls; return 0; }
    void Add(const NiVector3&, unsigned, float) { ++calls; }
} s_sprites, s_elements;
namespace HordeView {
bool Visible(const NiBound& b, float margin) {
    assert(b.radius == 128 && margin >= 128);
    return inView;
}
}
static void MakeZRotation(NiMatrix33* matrix, float heading) { matrix->heading = heading; }
static uintptr_t kAddr_MakeZRotation = reinterpret_cast<uintptr_t>(&MakeZRotation);
static void NiReplaceObject(Data** target, Data* data) { *target = data; ++replacements; }
static void UpdateDownward(Node* node) { assert(!node->hidden); ++updates; }
'''
draw = "\nstatic void Draw(float distance, float spriteCutoff, unsigned band) {\nfor (unsigned i=0;i<s_impostors.size();++i) {\nauto& imp=s_impostors[i];\n" + visual + "\n}\n}\n"
simulate = r'''
static void Simulate(size_t i, float distance, float obstacleDistance, const Params& params, float dt) {
    auto& imp = s_impostors[i];
    PlayerCharacter* pc = &player;
    TES* tes = &terrain;
    float dx = pc->position.x - imp.position.x, dy = pc->position.y - imp.position.y;
    float keep = params.obstacleRadius + 24;
    float movement = imp.elements.frost > 0 ? HordeElementPolicy::kSlow : 1;
''' + motion + '\n}\n'
tests = r'''
static void Forces() {
    std::mt19937 rng(17);
    std::uniform_real_distribution<float> place(-300,300);
    for (unsigned pass=0;pass<12;++pass) {
        s_impostors.assign(1000,{});
        for (auto& imp:s_impostors) { imp.position={place(rng),place(rng),0}; imp.removed=(rng()%11)==0; }
        NiVector3 origin{};
        BuildGrid(origin);
        for (unsigned i=0;i<s_impostors.size();++i) {
            float x=0,y=0;
            Separate(i,origin,x,y);
            double wantX=0,wantY=0;
            for (unsigned j=0;j<s_impostors.size();++j) {
                if (i==j || s_impostors[j].removed) continue;
                float dx=s_impostors[i].position.x-s_impostors[j].position.x;
                float dy=s_impostors[i].position.y-s_impostors[j].position.y;
                float d2=dx*dx+dy*dy;
                if (d2>=48*48 || d2<1e-3f) continue;
                double d=std::sqrt(double(d2));
                wantX+=dx/d*(48-d)/48;
                wantY+=dy/d*(48-d)/48;
            }
            assert(std::fabs(x-wantX)<.00002 && std::fabs(y-wantY)<.00002);
        }
    }
}
static void Visibility() {
    Node node; Shape shape;
    for (auto& level:s_poseData) for (auto& gait:level) for (auto& pose:gait) pose=&poseData;
    s_impostors.assign(1,{});
    auto& imp=s_impostors[0];imp.node=&node;imp.shape=&shape;
    imp.position={10,20,30};imp.heading=.75f;imp.phase=.5f;
    inView=false;
    Draw(200,1800,0);
    assert(node.hidden && !updates && !replacements && !s_meshes && s_spriteRequests.empty());
    assert(imp.position.x==10 && imp.phase==.5f && imp.heading==.75f && imp.pose==-1);
    inView=true;
    Draw(200,1800,0);
    assert(!node.hidden && updates==1 && replacements==1 && imp.pose==16 && s_meshes==1);
    assert(node.m_transformLocal.translate.x==10 && node.m_transformLocal.rotate.heading==.75f);
    inView=false; imp.position.x=50;imp.phase=.8f;imp.gait=1;
    Draw(200,1800,0);
    assert(node.hidden && updates==1 && replacements==1);
    inView=true;
    Draw(200,1800,0);
    assert(!node.hidden && updates==2 && replacements==2 && imp.pose==25 && imp.shownGait==1);
    assert(node.m_transformLocal.translate.x==50);
    inView=false;imp.elements.fire=1;
    Draw(2200,1800,1);
    assert(node.hidden && imp.sprite && !s_sprites.calls && !s_elements.calls && s_spriteRequests.empty());
    inView=true;
    Draw(2200,1800,1);
    assert(node.hidden && s_spriteRequests.size()==1 && s_sprites.calls==1 && s_elements.calls==1);
    inView=false;imp.elements={};
    Draw(200,1800,0);
    assert(!imp.sprite && node.hidden && imp.pose==-1);
    inView=true;
    Draw(200,1800,0);
    assert(!node.hidden && imp.pose==25 && updates==3);
}
static void Nearest() {
    NiVector3 at; float heading=0;
    s_impostors.assign(4,{});
    s_impostors[0].position={1,0,0};s_impostors[0].removed=true;
    s_impostors[1].position={2,0,0};s_impostors[1].elements.fire=1;
    s_impostors[2].position={3,4,7};s_impostors[2].heading=.5f;
    s_impostors[3].position={6,0,0};
    assert(!TakeNearest(0,at,heading) && !TakeNearest(-10,at,heading));
    assert(!TakeNearest(NAN,at,heading) && !TakeNearest(5,at,heading));
    playerPresent=false;
    assert(!TakeNearest(100,at,heading));playerPresent=true;
    assert(TakeNearest(5.01f,at,heading) && at.x==3 && at.y==4 && at.z==7 && heading==.5f);
    assert(s_impostors.size()==3 && s_promoted==1 && s_impostors[2].position.x==6);
    assert(TakeNearest(7,at,heading) && at.x==6 && s_promoted==2);
    assert(!TakeNearest(100,at,heading));
}
static void Steering() {
    Params params;
    constexpr float dt = 1.0f / 75;
    Impostor recycled;
    recycled.steerDelay = 1;
    recycled.steeringDeferred = true;
    Individualise(recycled);
    assert(recycled.steerDelay == 0 && !recycled.steeringDeferred);
    for (bool visible : {true, false}) for (unsigned band = 0; band < 3; ++band) {
        float distance = 1000.0f * (band + 1);
        s_impostors.assign(1, {});
        auto& imp = s_impostors[0];
        imp.position = {distance, 0, 0};
        s_steers = s_deferredSteers = terrainCalls = 0;
        inView = visible;
        for (s_frame = 0; s_frame < 150; ++s_frame) {
            BuildGrid(player.position);
            NiVector3 before = imp.position;
            float phase = imp.phase;
            Simulate(0, distance, 3000, params, dt);
            assert(imp.position.x != before.x || imp.position.y != before.y);
            assert(imp.phase != phase && imp.position.z == terrainHeight);
        }
        assert(terrainCalls == s_steers);
        assert(std::fabs(imp.wanderPhase + .7f * imp.steerTime - 1.4f) < .00001f);
        if (visible) {
            unsigned stride = band == 2 ? kFarStride : band == 1 ? kLodStride : 1;
            assert(s_steers == 150 / stride && !s_deferredSteers);
        } else {
            assert(s_steers >= 16 && s_steers <= 21 && s_deferredSteers > 0);
        }
    }
    for (unsigned mode = 0; mode < 4; ++mode) {
        s_impostors.assign(1, {});
        auto& imp = s_impostors[0];
        imp.position = {3000, 0, 0};
        imp.steerTime = .07f;
        imp.steerDelay = .09f;
        imp.steeringDeferred = true;
        params.obstacleSpeed = mode == 2 ? 5000 : 0;
        inView = mode == 0;
        s_frame = 1;
        unsigned before = s_steers;
        BuildGrid(player.position);
        Simulate(0, 3000, mode == 1 ? 100 : mode == 2 ? 1000 : 3000, params, dt);
        assert(s_steers == before + (mode != 3));
        assert(imp.steeringDeferred == (mode == 3));
        if (mode != 3) assert(imp.steerTime == 0 && imp.groundZ == terrainHeight);
    }
    params.obstacleSpeed = 0;
    s_impostors.assign(128, {});
    for (unsigned i = 0; i < s_impostors.size(); ++i) {
        auto& imp = s_impostors[i];
        imp.position = {1500 + float(i % 16) * 100, float(i / 16) * 100, 0};
        imp.phase = float(i) / s_impostors.size();
    }
    inView = true;
    s_frame = 0;
    BuildGrid(player.position);
    for (unsigned i = 0; i < s_impostors.size(); ++i) Simulate(i, 1000, 3000, params, dt);
    inView = false;
    unsigned peak = 0, total = 0;
    for (s_frame = 1; s_frame <= 75; ++s_frame) {
        unsigned before = s_steers;
        BuildGrid(player.position);
        for (unsigned i = 0; i < s_impostors.size(); ++i) Simulate(i, 1000, 3000, params, dt);
        unsigned calls = s_steers - before;
        total += calls;
        if (calls > peak) peak = calls;
    }
    assert(peak < 32 && total >= 1000 && total <= 1400);
    printf("hidden steering: %u calls over 75 frames for 128 fakes, peak %u per frame\n", total, peak);
    for (float frameTime : {1.0f / 30, 1.0f / 50, 1.0f / 144, .1f}) {
        for (unsigned band = 0; band < 3; ++band) {
            s_impostors.assign(1, {});
            s_impostors[0].position = {3000, 0, 0};
            s_steers = 0;
            for (s_frame = 0; s_frame < 300; ++s_frame) {
                BuildGrid(player.position);
                Simulate(0, 1000.0f * (band + 1), 3000, params, frameTime);
            }
            unsigned stride = band == 2 ? kFarStride : band == 1 ? kLodStride : 1;
            assert(s_steers > 0 && s_steers <= 300 / stride);
            assert(s_steers <= 300 * frameTime / kHiddenSteerSeconds + 1);
        }
    }
}
int main() {
    Forces();Visibility();Nearest();Steering();
    puts("horde impostors: forces, promotion, visibility, elements, steering cadence, continuous motion, immediate recovery and staggered work passed");
}
'''
with tempfile.TemporaryDirectory(prefix="horde-impostor-perf-") as directory:
    path = Path(directory)
    (path / "test.cpp").write_text(fixture + constants + grid + nearest + draw + individualise + steering + simulate + tests)
    exe = path / "test"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(root), str(path / "test.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

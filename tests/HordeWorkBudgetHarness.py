"""Exercise production budgets and extracted fake/real horde spawn scheduling."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
impostors = (root / 'drivables/HordeImpostors.cpp').read_text()
actors = (root / 'drivables/Horde.cpp').read_text()


def block(source, marker):
    begin = source.index(marker)
    opening = source.index('{', begin)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


spawn = block(actors, 'static unsigned Spawn(')
spawn, changed = re.subn(
    r'\(\(TESObjectREFR\*\(__cdecl\*\)\(TESObjectREFR\*, TESForm\*, UInt32, UInt32, UInt32, float\)\)\s*kAddr_PlaceAtMe\)',
    'MockPlaceAtMe', spawn)
assert changed == 1, 'replace only the PlaceAtMe engine boundary'

fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>
#include "drivables/HordeWorkBudget.h"
#include "drivables/HordeElementPolicy.h"
#include "drivables/HordeImpostors.h"
namespace HordeWorkBudget = Drivables::HordeWorkBudget;
namespace HordeElementPolicy = Drivables::HordeElementPolicy;
using Params = Drivables::HordeImpostors::Params;
using UInt32 = uint32_t;
struct NiVector3 { float x=0, y=0, z=0; };
struct TESForm {};
TESForm world;
struct Cell { TESForm* worldSpace=&world; } cell;
struct TESObjectREFR {
    unsigned refID = 0;
    NiVector3 position, rotation;
    bool IsActor() const { return true; }
};
struct Actor : TESObjectREFR {};
struct PlayerCharacter : Actor { Cell* parentCell=&cell; static PlayerCharacter* GetSingleton(); } pc;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &pc; }
float CameraYaw(PlayerCharacter*) { return 0; }
float Value(float value, float) { return value; }
constexpr float kBehindSpread=1.4f, kCameraExclusion=1.75f;
constexpr unsigned kPointAttempts=8, kMaxImpostors=6000;
std::mt19937 s_rng{12};
unsigned probes=0, created=0, destroyed=0, individualised=0, placements=0;
bool ground=true, create=true, place=true;
std::vector<unsigned> attempts;
struct Node {
    bool hidden=false;
    unsigned id=0;
    void Hide() { hidden=true; attempts.push_back(id); }
} nodes[kMaxImpostors];
struct Impostor {
    Node* node=nullptr;
    NiVector3 position;
    float groundZ=0, heading=0, grip=0;
    bool clawing=false, removed=false;
    HordeElementPolicy::State elements;
};
std::vector<Impostor> s_impostors;
size_t s_respawnCursor=0;
unsigned s_culled=0;
bool Create(Impostor& imp) {
    if (!create) return false;
    assert(created<kMaxImpostors);
    nodes[created].id=created;
    imp.node=&nodes[created++];
    return true;
}
void Destroy(Impostor&) { ++destroyed; }
void Individualise(Impostor&) { ++individualised; }
namespace HordeBoundary { bool allowed=true; bool AllowsSpawn(float, float) { return allowed; } }
namespace Traffic { bool GroundSnap(NiVector3&, float) { ++probes; return ground; } }
namespace HordeImpostors { bool TakeNearest(float, NiVector3&, float&) { return false; } }
Actor placed[kMaxImpostors];
TESObjectREFR* MockPlaceAtMe(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float) {
    assert(placements<kMaxImpostors);
    Actor* actor=&placed[placements++];
    actor->refID=placements;
    return place ? actor : nullptr;
}
void TeleportActor(Actor* actor, const NiVector3& point) { actor->position=point; }
void Log(const char*, ...) {}
'''

fake = '\n'.join(block(impostors, marker) for marker in (
    'bool PickSpawnPoint(', 'static void Respawn(', 'static void RemoveBody(', 'static void Replenish('))
cull = r'''
void DistanceCull(const Params& params) {
    for (auto& imp:s_impostors) {
        if (imp.removed) continue;
        float distance=std::hypot(imp.position.x-pc.position.x, imp.position.y-pc.position.y);
''' + block(impostors, 'if (distance > params.cull)') + '\n}\n}\n'
real = r'''
namespace Real {
unsigned s_epoch=1, s_runSerial=1, s_spawned=0, s_placeFailures=0;
TESForm* s_pool=nullptr;
TESForm* s_world=&world;
std::vector<UInt32> s_ghouls;
struct { float spawnNear=500, spawnFar=900, ringDistance=1200; } s_globals;
bool CurrentRun(unsigned epoch, unsigned run) { return epoch==s_epoch && run==s_runSerial; }
''' + block(actors, 'static bool PickPoint(') + '\n' + spawn + '\n}\n'

tests = r'''
void Reset() {
    HordeWorkBudget::Reset();
    s_impostors.clear();
    s_respawnCursor=0;
    probes=created=destroyed=individualised=placements=s_culled=0;
    ground=create=place=HordeBoundary::allowed=true;
    attempts.clear();
    Real::s_ghouls.clear();
    Real::s_spawned=Real::s_placeFailures=0;
}
unsigned Alive() {
    return unsigned(std::count_if(s_impostors.begin(), s_impostors.end(), [](const auto& imp) { return !imp.removed; }));
}
void Frame(float dt=1.f/60) {
    HordeWorkBudget::Begin(dt);
    probes=0;
    attempts.clear();
}
void CheckFrame(unsigned before) {
    assert(probes<=HordeWorkBudget::kProbesPerFrame);
    assert(individualised-before<=HordeWorkBudget::kRespawnsPerFrame);
    assert(attempts.size()<=HordeWorkBudget::kRespawnsPerFrame);
}
void Budget() {
    using namespace HordeWorkBudget;
    ::Reset();
    assert(!TakeActor() && !TakeRespawn() && !TakeProbe());
    Begin(1.f);
    unsigned fake=0, real=0;
    while (TakeProbe()) ++fake;
    assert(fake==kProbesPerFrame-kActorProbeReserve && !RespawnsLeft());
    while (TakeProbe(true)) ++real;
    assert(real==kActorProbeReserve && fake+real==kProbesPerFrame);
    Begin(1.f);
    unsigned work=0;
    while (TakeRespawn()) ++work;
    assert(work==kRespawnsPerFrame);
    while (TakeActor()) {}
    fake=0;
    while (TakeProbe()) ++fake;
    assert(fake==kProbesPerFrame);
    for (float dt:{0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        Begin(dt);
        assert(!TakeActor() && !TakeRespawn() && !TakeProbe(true));
    }
    for (unsigned fps:{10u, 16u, 20u, 30u, 40u, 60u, 90u, 120u, 240u}) {
        ::Reset();
        unsigned total=0;
        double elapsed=0;
        for (unsigned frame=0;frame<fps*8;++frame) {
            float dt=1.f/float(fps);
            Begin(dt);
            elapsed+=dt;
            unsigned work=0;
            while (TakeActor()) ++work;
            assert(work<=kActorsPerFrame);
            total+=work;
            assert(total<=unsigned(std::floor(elapsed*kActorsPerSecond+0.001)));
        }
        unsigned expected=unsigned(std::min(float(fps*kActorsPerFrame),kActorsPerSecond)*8);
        assert(total+2>=expected);
    }
    ::Reset();
    for (float dt:{0.1f, 0.25f, 2.f, 10000.f, std::numeric_limits<float>::max()}) {
        Begin(dt);
        unsigned work=0;
        while (TakeActor()) ++work;
        assert(work==kActorsPerFrame);
        Begin(0.00001f);
        work=0;
        while (TakeActor()) ++work;
        assert(work<=1);
        Begin(0.00001f);
        assert(!TakeActor());
    }
}
void GradualFill() {
    Reset();
    Params params;
    params.count=2000;
    unsigned frames=0;
    while (Alive()<params.count) {
        Frame();
        unsigned before=individualised;
        Replenish(params);
        CheckFrame(before);
        assert(s_impostors.size()<=params.count);
        assert(++frames<=200);
    }
    assert(frames>1 && s_impostors.size()==2000 && created==2000 && !destroyed);
    for (auto& imp:s_impostors) imp.position={params.cull+100,0,0};
    Frame();
    unsigned before=individualised;
    Replenish(params);
    DistanceCull(params);
    assert(!Alive() && !probes && individualised==before && s_culled==2000);
    assert(s_impostors.size()==2000 && created==2000 && !destroyed);
    Frame();
    Replenish(params);
    CheckFrame(before);
    assert(Alive()==HordeWorkBudget::kRespawnsPerFrame);
    while (Alive()<params.count) {
        Frame();
        before=individualised;
        Replenish(params);
        CheckFrame(before);
    }
    assert(created==2000 && s_impostors.size()==2000);
    s_impostors[0].elements.fire=1;
    s_impostors[0].position={params.cull+100,0,0};
    Frame();
    DistanceCull(params);
    assert(!s_impostors[0].removed && s_impostors[0].node->hidden && !probes);
    params.count=17;
    Frame();
    Replenish(params);
    assert(s_impostors.size()==17 && destroyed==1983);
}
void FailuresAndFairness() {
    Reset();
    Params params;
    params.count=64;
    for (unsigned i=0;i<params.count;++i) {
        Impostor imp;
        assert(Create(imp));
        imp.removed=true;
        s_impostors.push_back(imp);
    }
    ground=false;
    std::vector<unsigned> seen(params.count);
    unsigned expected=0;
    for (unsigned frame=0;frame<40;++frame) {
        Frame(1.f/30);
        Replenish(params);
        CheckFrame(0);
        assert(!attempts.empty());
        for (unsigned id:attempts) {
            assert(id==expected);
            expected=(expected+1)%params.count;
            ++seen[id];
        }
        assert(probes==HordeWorkBudget::kProbesPerFrame-HordeWorkBudget::kActorProbeReserve);
        ground=true;
        unsigned made=Real::Spawn(&pc,1000);
        assert(made>0 && made<=HordeWorkBudget::kActorsPerFrame);
        assert(probes<=HordeWorkBudget::kProbesPerFrame);
        ground=false;
    }
    assert(std::all_of(seen.begin(),seen.end(),[](unsigned count){return count>0;}));
    assert(!Alive() && created==64 && s_impostors.size()==64);
    ground=true;
    for (unsigned frame=0;frame<4;++frame) {
        Frame();
        unsigned before=individualised;
        Replenish(params);
        CheckFrame(before);
    }
    assert(Alive()==64);
    Reset();
    create=false;
    Frame();
    Replenish(params);
    assert(s_impostors.empty() && !probes && !created);
    create=true;
    HordeBoundary::allowed=false;
    Frame();
    Replenish(params);
    assert(!Alive() && !probes && s_impostors.size()==HordeWorkBudget::kRespawnsPerFrame);
    HordeBoundary::allowed=true;
    while (Alive()<params.count) {
        Frame();
        unsigned before=individualised;
        Replenish(params);
        CheckFrame(before);
    }
    assert(s_impostors.size()==64 && created==64);
}
void RealPlacements() {
    for (unsigned fps:{10u, 16u, 20u, 30u, 40u, 60u, 90u, 120u, 240u}) {
        Reset();
        double elapsed=0;
        for (unsigned frame=0;frame<fps*4;++frame) {
            Frame(1.f/float(fps));
            elapsed+=1.f/float(fps);
            unsigned before=placements;
            Real::Spawn(&pc,1000);
            Real::Spawn(&pc,1000);
            assert(placements-before<=HordeWorkBudget::kActorsPerFrame);
            assert(placements<=unsigned(std::floor(elapsed*HordeWorkBudget::kActorsPerSecond+0.001)));
            assert(probes<=HordeWorkBudget::kProbesPerFrame);
        }
        assert(placements>0 && placements==Real::s_ghouls.size());
        unsigned expected=unsigned(std::min(float(fps*HordeWorkBudget::kActorsPerFrame),HordeWorkBudget::kActorsPerSecond)*4);
        assert(placements+2>=expected);
    }
    Reset();
    place=false;
    Frame(1000);
    for (unsigned i=0;i<10;++i) assert(!Real::Spawn(&pc,1000));
    assert(placements==HordeWorkBudget::kActorsPerFrame && Real::s_ghouls.empty());
    Reset();
    ground=false;
    Frame(1.f/60);
    NiVector3 at;
    for (unsigned i=0;i<20;++i) PickSpawnPoint(2600,3800,at,nullptr);
    assert(probes==HordeWorkBudget::kProbesPerFrame);
    assert(!Real::PickPoint(&pc,at) && probes==HordeWorkBudget::kProbesPerFrame);
}
int main() {
    Budget();
    GradualFill();
    FailuresAndFairness();
    RealPlacements();
    puts("horde budget: shared failed probes, actor reserve, 16 fake respawns, deferred distance culls, round-robin fairness, gradual 2000 fill and real frame/rate limits passed");
}
'''

with TemporaryDirectory(prefix='horde-budget-') as directory:
    path = Path(directory)
    source = path / 'budget.cpp'
    source.write_text(fixture + fake + cull + real + tests)
    executable = path / 'budget'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie', '-I', str(root),
                    str(source), str(root / 'drivables/HordeWorkBudget.cpp'), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)

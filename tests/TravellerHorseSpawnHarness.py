"""Execute horse creation through callback mutation, reset and recycled-identity cases."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/TravellerHorseSpawn.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <set>
using UInt32 = std::uint32_t;
struct TESForm {
    UInt32 refID = 0;
    virtual bool IsActor() { return false; }
    virtual bool GetIsReference() { return false; }
    virtual ~TESForm() = default;
};
struct TESObjectREFR : TESForm {
    TESForm* baseForm = nullptr;
    bool disabled = false, deleted = false;
    void* parentCell = this;
    struct { float z = 1.25f; } rotation;
    bool GetIsReference() override { return true; }
    bool GetDisabled() { return disabled; }
    bool IsDeleted() { return deleted; }
};
struct Actor : TESObjectREFR {
    bool dead = false;
    bool IsActor() override { return true; }
    bool GetDead() { return dead; }
};
namespace Drivables {
namespace TravellerHorseSpawn { UInt32 Create(UInt32, UInt32); }
constexpr UInt32 kAddr_PlaceAtMe = 0x5C4B30;
struct Config { bool livingMount = true; } config;
constexpr UInt32 riderID = 0x41000100, horseID = 0xFF000123, baseID = 0x42000100;
TESForm riderBase, horseBase, otherBase;
std::unique_ptr<Actor> rider, horse, replacement;
std::map<UInt32, TESForm*> forms;
unsigned world = 1, spawnCalls = 0, forgetCalls = 0, retired = 0;
bool registered = true, nullSpawn = false;
float inheritedHeading = 0;
std::function<void()> atSpawn;
std::function<void(unsigned)> atForget;
std::set<UInt32> caches[5];
void Log(const char*, ...) {}
TESForm* LookupForm(UInt32 id) { auto it=forms.find(id); return it==forms.end()?nullptr:it->second; }
Config* ProfileForForm(UInt32 id) { return id == baseID ? &config : nullptr; }
UInt32 SpawnedActorWorld() { return world; }
bool IsLivingMountActor(TESObjectREFR* ref)
{ return ref && ref->IsActor() && ref->baseForm == &horseBase && config.livingMount; }
bool SafeDeleteSpawnedRef(TESObjectREFR* ref)
{
    assert(ref == horse.get() && ref != rider.get() && ref != replacement.get());
    assert(LookupForm(horseID) == ref);
    ++retired;
    ref->disabled = true;
    return true;
}
void Forget(unsigned cache, UInt32 id)
{
    assert(id == horseID);
    caches[cache].erase(id);
    ++forgetCalls;
    if (atForget) atForget(cache);
}
namespace HorseAppearance { bool IsBase(UInt32 id) { return registered && id == baseID; } }
namespace HorseOwnership { void Forget(UInt32 id) { Drivables::Forget(0, id); } }
namespace VehicleAccess { void Forget(UInt32 id) { Drivables::Forget(1, id); } }
namespace TrafficLeftovers { void Forget(UInt32 id) { Drivables::Forget(2, id); } }
namespace RiderBrain {
    void ForgetParked(UInt32 id) { Drivables::Forget(3, id); }
    void ForgetVehicle(UInt32 id) { Drivables::Forget(4, id); }
}
template<class Result>
Result CdeclCall(UInt32 address, TESObjectREFR* anchor, TESForm* base,
    int count, int distance, int direction, float health)
{
    assert(address == kAddr_PlaceAtMe && anchor == rider.get() && base == &horseBase);
    assert(count == 1 && distance == 0 && direction == 0 && health == 0);
    ++spawnCalls;
    inheritedHeading = anchor->rotation.z;
    if (nullSpawn) return nullptr;
    horse = std::make_unique<Actor>();
    horse->refID = horseID; horse->baseForm = &horseBase;
    horse->rotation.z = inheritedHeading;
    forms[horseID] = horse.get();
    TESObjectREFR* returned = horse.get();
    if (atSpawn) atSpawn();
    return static_cast<Result>(returned);
}
void Fresh()
{
    forms.clear(); horse.reset(); replacement.reset(); rider = std::make_unique<Actor>();
    riderBase.refID = riderID + 1; horseBase.refID = baseID; otherBase.refID = baseID + 1;
    rider->refID = riderID; rider->baseForm = &riderBase;
    forms[riderID] = rider.get(); forms[baseID] = &horseBase;
    world = 1; spawnCalls = forgetCalls = retired = 0;
    registered = config.livingMount = true; nullSpawn = false;
    atSpawn = {}; atForget = {};
    for (auto& cache : caches) { cache.clear(); cache.insert(horseID); cache.insert(riderID); }
}
}
'''

tests = r'''
int main()
{
    using namespace Drivables;
    using TravellerHorseSpawn::Create;
    Fresh();
    assert(Create(baseID, riderID) == horseID);
    assert(spawnCalls == 1 && forgetCalls == 5 && retired == 0);
    assert(horse->rotation.z == 1.25f && !rider->disabled && !rider->deleted);
    for (auto& cache : caches) assert(!cache.count(horseID) && cache.count(riderID));
    for (unsigned reason = 0; reason < 9; ++reason) {
        Fresh();
        if (reason == 0) rider->disabled = true;
        if (reason == 1) rider->deleted = true;
        if (reason == 2) rider->dead = true;
        if (reason == 3) rider->parentCell = nullptr;
        if (reason == 4) forms.erase(riderID);
        if (reason == 5) forms.erase(baseID);
        if (reason == 6) config.livingMount = false;
        if (reason == 7) registered = false;
        if (reason == 8) rider->rotation.z = NAN;
        assert(!Create(baseID, riderID) && !spawnCalls && !retired && !forgetCalls);
    }
    Fresh(); nullSpawn = true;
    assert(!Create(baseID, riderID) && spawnCalls == 1 && !retired && !forgetCalls);
    Fresh();
    atSpawn = [] { ++world; forms.clear(); rider.reset(); horse.reset(); };
    assert(!Create(baseID, riderID) && !retired && !forgetCalls);
    Fresh();
    atSpawn = [] { rider->disabled = true; };
    assert(!Create(baseID, riderID) && retired == 1 && !forgetCalls && rider->disabled);
    Fresh();
    atSpawn = [] { forms.erase(riderID); rider.reset(); };
    assert(!Create(baseID, riderID) && retired == 1 && !forgetCalls);
    Fresh();
    atSpawn = [] { horse->baseForm = &otherBase; };
    assert(!Create(baseID, riderID) && retired == 1 && !forgetCalls);
    Fresh();
    atSpawn = [] { assert(!TravellerHorseSpawn::Create(baseID, riderID)); };
    atForget = [](unsigned) { assert(!TravellerHorseSpawn::Create(baseID, riderID)); };
    assert(Create(baseID, riderID) == horseID && spawnCalls == 1 && forgetCalls == 5);

    for (unsigned stage = 0; stage < 5; ++stage) {
        for (unsigned mutation = 0; mutation < 5; ++mutation) {
            Fresh();
            atForget = [stage, mutation](unsigned cache) {
                if (cache != stage) return;
                if (mutation == 0) rider->disabled = true;
                if (mutation == 1) { ++world; forms.clear(); horse.reset(); rider.reset(); }
                if (mutation == 2) {
                    replacement = std::make_unique<Actor>();
                    replacement->refID = horseID; replacement->baseForm = &horseBase;
                    forms[horseID] = replacement.get(); horse.reset();
                }
                if (mutation == 3) horse->baseForm = &otherBase;
                if (mutation == 4) config.livingMount = false;
            };
            assert(!Create(baseID, riderID) && forgetCalls == stage + 1);
            assert(retired == (mutation == 0 || mutation == 4 ? 1u : 0u));
            if (replacement) assert(!replacement->deleted && !replacement->disabled);
            if (rider) assert(!rider->deleted);
        }
    }
    Fresh();
    assert(Create(baseID, riderID) == horseID);
    std::puts("PASS traveller horse spawn: direct placement, registered horse, all callback boundaries and exact retirement");
}
'''

with TemporaryDirectory(prefix='traveller-horse-spawn-') as directory:
    path = Path(directory)
    cpp = path / 'test.cpp'
    cpp.write_text(fixture + source + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                         '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

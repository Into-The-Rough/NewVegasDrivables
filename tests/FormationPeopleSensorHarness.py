"""Exercise the production actor reader with native-query boundaries and model bounds."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = re.sub(r'^#include[^\n]*\n', '', (root / 'drivables/WanderPeople.cpp').read_text(), flags=re.M)
fixture = r'''
#include "dynamics/FormationPeople.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
using UInt32 = std::uint32_t;
struct NiVector3 { float x=0,y=0,z=0; };
struct BSBound { NiVector3 centre, dimensions; };
struct Process { BSBound* bound=nullptr; BSBound* GetBoundingBox() { return bound; } };
struct Cell { void* worldSpace=nullptr; };
struct TESForm { UInt32 refID=0; bool actor=true; bool IsActor() { return actor; } };
struct TESObjectREFR : TESForm {
    Cell* parentCell=nullptr;
    NiVector3 position;
    bool deleted=false, disabled=false;
    bool IsDeleted() { return deleted; }
    bool GetDisabled() { return disabled; }
};
void MutateList();
struct Actor : TESObjectREFR {
    Process* baseProcess=nullptr;
    bool dead=false, ghost=false, mutate=false;
    float scale=1;
    bool GetDead() { return dead; }
    bool GetIsGhost() { if (mutate) MutateList(); return ghost; }
    float GetScale() { return scale; }
};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); };
struct Node { Actor* data=nullptr; Node* next=nullptr; };
struct List { Node* head=nullptr; Node* Head() { return head; } };
struct ProcessManager { List highActors; static ProcessManager* Get(); } manager;
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
ProcessManager* ProcessManager::Get() { return &manager; }
void MutateList() { manager.highActors.head->next=nullptr; }
std::map<UInt32, TESForm*> forms;
TESForm* LookupForm(UInt32 id) { return forms.count(id) ? forms[id] : nullptr; }
namespace Drivables {
std::set<UInt32> rides, passengers, proxies, vehicles;
bool playerMounted=false;
UInt32 GetPlayerVehicle() { return playerMounted ? 99 : 0; }
bool IsRegisteredVehicleActor(TESObjectREFR* a) { return vehicles.count(a->refID); }
bool IsCombatSurrogate(UInt32 id) { return proxies.count(id); }
namespace SeatOccupancy { bool IsSeatedOccupant(UInt32 id) { return passengers.count(id); } }
UInt32 ownRider=0;
UInt32 RideVehicleForDriver(UInt32 id) { return rides.count(id) ? 99 : id && id == ownRider ? 1 : 0; }
std::set<UInt32> ridden;
bool RideVehicleRidden(UInt32 id) { return ridden.count(id); }
UInt32 RideDriverForVehicle(UInt32) { return 0; }
UInt32 hostile=0;
namespace Hostility { bool RunDown(unsigned, unsigned id) { return id && id == hostile; } }
}
#include "drivables/WanderPeople.h"
'''
checks = r'''
int main() {
    using namespace Drivables;
    Cell cell, adjacent, other;
    cell.worldSpace=adjacent.worldSpace=&cell; other.worldSpace=&other;
    Actor mount, first, brahmin;
    mount.refID=1; mount.parentCell=&cell;
    player.refID=20; player.parentCell=&cell; player.position={1000,0,0};
    first.refID=2; first.parentCell=&cell; first.position={1000,1000,0};
    brahmin.refID=3; brahmin.parentCell=&adjacent; brahmin.position={0,500,0};
    BSBound bounds; bounds.centre={10,0,0}; bounds.dimensions={40,100,80};
    Process process; process.bound=&bounds;
    mount.baseProcess=player.baseProcess=first.baseProcess=brahmin.baseProcess=&process;
    brahmin.scale=2;
    Node nodes[4]={{&mount,&nodes[1]},{&player,&nodes[2]},{&first,&nodes[3]},{&brahmin,nullptr}};
    manager.highActors.head=nodes;
    for (Actor* a : {&mount,(Actor*)&player,&first,&brahmin}) forms[a->refID]=a;
    auto sense = [&]() {
        FormationPeople::Clearance out;
        WanderPeople::Following(out,&mount,0,130,110,60);
        return out;
    };
    auto seen=sense();
    //the enclosing horizontal radius includes the model's off-centre bounds and ref/base scale
    assert(std::fabs(seen.ahead-(370-std::sqrt(50.0f*50+100.0f*100)*2)) < 0.001f);
    rides.insert(3); assert(sense().ahead==FormationPeople::kClear); rides.clear();
    //a ridden mount is traffic, not a body to wait for
    ridden.insert(3); assert(sense().ahead==FormationPeople::kClear); ridden.clear();
    for (bool* flag : {&brahmin.disabled,&brahmin.deleted,&brahmin.dead,&brahmin.ghost}) {
        *flag=true; assert(sense().ahead==FormationPeople::kClear); *flag=false;
    }
    for (std::set<UInt32>* set : {&rides,&passengers,&proxies,&vehicles}) {
        set->insert(3); assert(sense().ahead==FormationPeople::kClear); set->clear();
    }
    brahmin.parentCell=&other; assert(sense().ahead==FormationPeople::kClear); brahmin.parentCell=&adjacent;
    brahmin.position.z=300; assert(sense().ahead==FormationPeople::kClear); brahmin.position.z=0;
    forms.erase(3); assert(sense().ahead==FormationPeople::kClear); forms[3]=&brahmin;
    //a virtual query changing the list cannot discard an actor already captured as an id
    first.mutate=true; assert(sense().ahead==seen.ahead); first.mutate=false;
    manager.highActors.head=nullptr;
    player.position={0,500,0};
    assert(sense().ahead<FormationPeople::kClear);
    playerMounted=true; assert(sense().ahead==FormationPeople::kClear);
    //the lane reader keeps riders, ridden mounts and parked vehicle actors, which are traffic to it, and leaves out
    //the ride's own rider, passengers, surrogates and anyone the rider may run down
    manager.highActors.head=nodes; nodes[0].next=&nodes[1]; playerMounted=false; player.position={1000,0,0};
    WanderPeople::Body found[8];
    auto read=[&](unsigned rider=7, unsigned capacity=8) { return WanderPeople::Bodies(found,capacity,&mount,rider,600); };
    auto holds=[&](unsigned count, UInt32 id) { for (unsigned i=0;i<count;++i) if (found[i].ref==id) return true; return false; };
    unsigned count=read();
    assert(count==2 && holds(count,20) && holds(count,3) && !holds(count,2) && !holds(count,1));
    for (unsigned i=0;i<count;++i) if (found[i].ref==3)
        assert(found[i].x==0 && found[i].y==500 && std::fabs(found[i].radius-std::sqrt(50.0f*50+100.0f*100)*2)<0.001f);
    for (std::set<UInt32>* set : {&rides,&ridden,&vehicles}) { set->insert(3); count=read(); assert(holds(count,3)); set->clear(); }
    for (std::set<UInt32>* set : {&passengers,&proxies}) { set->insert(3); count=read(); assert(!holds(count,3)); set->clear(); }
    hostile=3; count=read(); assert(!holds(count,3)); hostile=0;
    ownRider=3; count=read(); assert(!holds(count,3)); ownRider=0;
    count=read(3); assert(!holds(count,3) && holds(count,20));
    brahmin.position.z=1300; count=read(); assert(!holds(count,3)); brahmin.position.z=300; count=read(); assert(holds(count,3)); brahmin.position.z=0;
    assert(read(7,1)==1);
    playerMounted=true; count=read(); assert(!holds(count,20));
    std::puts("PASS actor bounds, scale, exclusions, adjacent cells and snapshot lifetime");
}
'''
with tempfile.TemporaryDirectory(prefix='formation-sensor-') as folder:
    path = Path(folder)
    cpp = path / 'test.cpp'
    cpp.write_text(fixture + source + checks)
    for name, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie'])]:
        exe = path / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

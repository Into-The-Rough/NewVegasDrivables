"""Exercise the production traveller reader against actor/package fixtures."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/TravellerEligibility.cpp").read_text()
source = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
using UInt32 = unsigned;
constexpr UInt32 playerRefID = 0x14;
enum { kFormType_TESNPC, kFormType_TESFaction, kFormType_Character, kFormType_Creature };
struct TESForm {
    UInt32 refID = 0, typeID = kFormType_TESNPC;
    bool quest = false, actor = false;
    virtual ~TESForm() = default;
    bool IsPersistentOrQuestItem() { return quest; }
    bool IsActor() { return actor; }
};
struct TESFaction : TESForm { TESFaction() { typeID = kFormType_TESFaction; } };
struct TESActorBaseData { enum { kFlags_Respawn = 8 }; UInt32 flags = kFlags_Respawn; };
struct TESActorBase : TESForm { TESActorBaseData baseData; };
struct TESObjectCELL { bool interior = false; void* worldSpace = nullptr; bool IsInterior() { return interior; } };
struct TESObjectREFR : TESForm {
    bool deleted = false, disabled = false;
    TESForm* baseForm = nullptr;
    TESObjectCELL* parentCell = nullptr;
    TESObjectREFR* linked = nullptr;
    bool IsDeleted() { return deleted; }
    bool GetDisabled() { return disabled; }
};
struct TESPackage {
    enum { kPackageType_Travel, kPackageType_Follow, kPackageType_Patrol, kPackageType_Sandbox, kPackageType_InGameDialogue, kPackageType_MovementBlocked, kPackageType_Dialogue, kPackageType_Combat };
    struct LocationData { UInt32 radius = 0; };
    unsigned refID = 0, packageFlags = 0;
    int type = kPackageType_Travel;
    TESObjectREFR* target = nullptr;
    TESObjectREFR* place = nullptr;
    LocationData* location = nullptr;
};
struct ActorPackageData {
    int type = TESPackage::kPackageType_Patrol;
    TESObjectREFR* point = nullptr;
    virtual ~ActorPackageData() = default;
    virtual UInt32 GetPackageType() { return type; }
};
struct PackageInfo { TESPackage* package = nullptr; ActorPackageData* actorPkgData = nullptr; };
struct BaseProcess {
    UInt32 processLevel = 0;
    PackageInfo currentPackage;
    TESPackage *package = nullptr, *interrupt = nullptr;
    TESPackage* GetStablePackage() { return package; }
    TESPackage* GetCurrentPackage() { return interrupt ? interrupt : package; }
    TESPackage* GetInterruptPackage() { return interrupt; }
};
struct Actor : TESObjectREFR {
    enum { kLifeState_Alive = 0 };
    UInt32 lifeState = 0, sitSleepState = 0;
    bool isTeammate = false, isInCombat = false, child = false, ghost = false, essential = false;
    BaseProcess* baseProcess = nullptr;
    bool node = true;
    std::set<UInt32> factions;
    Actor() { actor = true; typeID = kFormType_Character; }
    bool GetIsChildSize(bool) { return child; }
    bool GetIsGhost() { return ghost; }
    void* GetRefNiNode() { return node ? this : nullptr; }
};
template<class R> R ThisCall(UInt32 address, Actor* actor) {
    assert(address == 0x87F3D0); return actor->essential;
}
template<class R> R ThisCall(UInt32 address, Actor* actor, TESFaction* faction) {
    assert(address == 0x8B8E90); return actor->factions.count(faction->refID) != 0;
}
template<class R> R ThisCall(UInt32 address, ActorPackageData* data) {
    assert(address == 0x9F3390); return data->point;
}
std::map<UInt32, TESForm*> forms;
TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
struct Node { Actor* data = nullptr; Node* next = nullptr; };
struct ProcessManager {
    struct { Node head; Node* Head() { return &head; } } highActors;
    static ProcessManager* Get() { static ProcessManager manager; return &manager; }
};
std::set<UInt32> riding;
namespace Drivables { void Log(const char*,...) {} bool ActorIsRiding(UInt32 id) { return riding.count(id) != 0; } }
namespace Drivables::RiderPackageRefs {
    TESObjectREFR* Linked(TESObjectREFR* actor) { return actor->linked; }
    TESObjectREFR* Target(TESPackage* package, Actor*) { return package->target; }
    TESObjectREFR* Location(TESPackage* package, Actor*) { return package->place; }
}
#include "drivables/TravellerEligibility.h"
'''
tests = r'''
using namespace Drivables::TravellerEligibility;
static void SelfLed(TESFaction& ncr) {
    ProcessManager::Get()->highActors.head = {};
    Actor lone; TESActorBase base; TESObjectCELL cell; BaseProcess process;
    TESObjectREFR marker, point; TESPackage trip; TESPackage::LocationData near; ActorPackageData patrol;
    lone.refID = 0x12009000; lone.baseForm = &base; lone.parentCell = &cell; lone.baseProcess = &process;
    lone.factions.insert(ncr.refID);
    marker.refID = 0x12009100; marker.parentCell = &cell;
    point.refID = 0x12009200; point.parentCell = &cell;
    near.radius = 800; trip.place = &marker; trip.location = &near;
    process.package = &trip; lone.linked = &marker;
    Candidate out;
    // travel to a linked marker: the actor leads itself to its package destination
    assert(Read(&lone, out) && out.SelfLed() && out.actorID == lone.refID && out.leaderID == lone.refID);
    assert(out.destinationID == marker.refID && out.radius == 800 && out.category == kNCR);
    lone.sitSleepState = 3; assert(!Read(&lone, out) && Read(&lone, out, true) && out.SelfLed()); lone.sitSleepState = 0;
    lone.linked = nullptr; assert(Read(&lone, out) && out.destinationID == marker.refID);
    trip.location = nullptr; assert(Read(&lone, out) && out.radius == 0); trip.location = &near;
    // patrol: the current point of the running instance data, not the chain start
    trip.type = TESPackage::kPackageType_Patrol; patrol.point = &point;
    assert(!Read(&lone, out) && !strcmp(out.rejection, "no leg destination"));
    process.currentPackage = {&trip, &patrol};
    assert(Read(&lone, out) && out.SelfLed() && out.destinationID == point.refID && out.radius == 0);
    TESPackage other; process.currentPackage.package = &other; assert(!Read(&lone, out)); process.currentPackage.package = &trip;
    patrol.type = TESPackage::kPackageType_Sandbox; assert(!Read(&lone, out)); patrol.type = TESPackage::kPackageType_Patrol;
    patrol.point = nullptr; assert(!Read(&lone, out)); patrol.point = &point;
    process.currentPackage.actorPkgData = nullptr; assert(!Read(&lone, out)); process.currentPackage.actorPkgData = &patrol;
    assert(Read(&lone, out));
    // rejected: no moving package
    for (int type : {TESPackage::kPackageType_Sandbox, TESPackage::kPackageType_Dialogue}) {
        trip.type = type; assert(!Read(&lone, out) && !strcmp(out.rejection, "rider package changed") && !out.actorID);
    }
    trip.type = TESPackage::kPackageType_Follow; trip.target = &marker;
    assert(!Read(&lone, out) && !strcmp(out.rejection, "no leg destination"));
    trip.type = TESPackage::kPackageType_Travel;
    trip.packageFlags = 0x4000; assert(!Read(&lone, out)); trip.packageFlags = 0;
    // rejected: no usable destination
    trip.place = nullptr; assert(!Read(&lone, out) && !strcmp(out.rejection, "no leg destination"));
    trip.place = &lone; assert(!Read(&lone, out)); trip.place = &marker;
    marker.deleted = true; assert(!Read(&lone, out)); marker.deleted = false;
    marker.parentCell = nullptr; assert(!Read(&lone, out));
    TESObjectCELL inside; inside.interior = true; marker.parentCell = &inside; assert(!Read(&lone, out));
    TESObjectCELL elsewhere; elsewhere.worldSpace = &elsewhere; marker.parentCell = &elsewhere; assert(!Read(&lone, out));
    marker.parentCell = &cell; assert(Read(&lone, out));
    // a lone rider still needs its own faction and rider state
    lone.factions.clear(); assert(!Read(&lone, out) && !out.actorID); lone.factions.insert(ncr.refID);
    lone.isInCombat = true; assert(!Read(&lone, out)); lone.isInCombat = false;
    // an npc that follows it makes it a group leader, which rides its own leg all the same and has that npc among its people
    Actor walker; walker.refID = 0x1200A000; walker.linked = &lone; forms[walker.refID] = &walker;
    Node walkerNode{&walker};
    ProcessManager::Get()->highActors.head = {&lone, &walkerNode};
    UInt32 people[4] = {};
    assert(Read(&lone, out) && out.SelfLed() && out.destinationID == marker.refID);
    assert(People(&lone, people, 4) == 1 && people[0] == walker.refID && People(&lone, people, 0) == 0);
    walker.disabled = true; assert(People(&lone, people, 4) == 0); walker.disabled = false;
    walker.deleted = true; assert(People(&lone, people, 4) == 0); walker.deleted = false;
    walker.lifeState = 2; assert(People(&lone, people, 4) == 0); walker.lifeState = 0;
    walker.linked = &marker; assert(People(&lone, people, 4) == 0); walker.linked = &lone;
    // creature followers are none of its people
    walker.typeID = kFormType_Creature; assert(People(&lone, people, 4) == 0 && Read(&lone, out) && out.SelfLed());
    walker.typeID = kFormType_Character; assert(People(&lone, people, 4) == 1);
    // the follower itself stays a group rider behind its actor leader
    TESPackage tail; tail.type = TESPackage::kPackageType_Follow; tail.target = &lone;
    BaseProcess walkerProcess; walkerProcess.package = &tail;
    walker.baseForm = &base; walker.parentCell = &cell; walker.baseProcess = &walkerProcess;
    walker.factions.insert(ncr.refID);
    assert(Read(&walker, out) && !out.SelfLed() && out.leaderID == lone.refID && !out.destinationID);
    forms.erase(walker.refID);
    ProcessManager::Get()->highActors.head = {};
}
int main() {
    TESFaction ncr, legion, civilian;
    ncr.refID = 0xA46E7; legion.refID = 0xEE68A; civilian.refID = 0x13F8B6;
    forms[ncr.refID] = &ncr; forms[legion.refID] = &legion; forms[civilian.refID] = &civilian;
    Actor follower, leader; TESActorBase base; TESObjectCELL cell;
    BaseProcess followProcess, leadProcess; TESPackage follow, travel;
    follower.refID = 0x12001234; leader.refID = 0x12005678;
    follower.baseForm = leader.baseForm = &base;
    follower.parentCell = leader.parentCell = &cell;
    follower.baseProcess = &followProcess; leader.baseProcess = &leadProcess;
    followProcess.package = &follow; leadProcess.package = &travel;
    follow.type = TESPackage::kPackageType_Follow; follow.target = &leader;
    follower.linked = &leader; follower.factions.insert(ncr.refID);
    Candidate out;
    assert(Read(&follower, out) && out.actorID == follower.refID && out.leaderID == leader.refID && out.category == kNCR);
    // Source identity is the placed reference, even if the resolved base is generated.
    base.refID = 0xFF001000;
    assert(Read(&follower, out) && out.actorID >> 24 == 0x12);
    follower.factions.insert(civilian.refID);
    assert(Read(&follower, out) && out.category == kCivilian);
    follower.factions.insert(legion.refID);
    assert(Read(&follower, out) && out.category == kLegion);
    follower.factions.clear();
    assert(!Read(&follower, out) && !out.actorID && !out.leaderID);
    follower.factions.insert(ncr.refID);
    assert(InFaction(&follower, &ncr));
    follower.factions.erase(ncr.refID); assert(!InFaction(&follower, &ncr));
    follower.factions.insert(ncr.refID);
    for (bool* flag : { &follower.disabled, &follower.deleted, &follower.isTeammate,
                       &follower.isInCombat, &follower.child, &follower.essential, &follower.ghost,
                       &cell.interior, &base.quest, &leader.disabled, &leader.isInCombat }) {
        *flag = true; assert(!Read(&follower, out)); *flag = false;
    }
    // a base that never respawns rides like any other
    base.baseData.flags = 0; assert(Read(&follower, out)); base.baseData.flags = 8;
    for (UInt32 state : {1u, 2u, 3u, 4u, 5u}) {
        follower.lifeState = state; assert(!Read(&follower, out, true));
    }
    follower.lifeState = 0;
    follower.sitSleepState = 3; follower.ghost = true;
    assert(!Read(&follower, out) && Read(&follower, out, true));
    follower.sitSleepState = 4; assert(!Read(&follower, out, true));
    follower.sitSleepState = 0; follower.ghost = false;
    follow.packageFlags = 0x4000; assert(!Read(&follower, out, true)); follow.packageFlags = 0;
    travel.packageFlags = 0x4000; assert(!Read(&follower, out)); travel.packageFlags = 0;
    followProcess.interrupt = &follow; assert(!Read(&follower, out)); followProcess.interrupt = nullptr;
    TESPackage pause;
    for (auto* process : {&followProcess, &leadProcess}) {
        process->interrupt = &pause;
        for (int type : {TESPackage::kPackageType_InGameDialogue, TESPackage::kPackageType_MovementBlocked, TESPackage::kPackageType_Follow}) {
            pause.type = type; pause.refID = 0xFF002999;
            assert(!Read(&follower, out));
            for (unsigned tick=0; tick<120; ++tick) assert(Read(&follower, out, true));
            pause.packageFlags = 0x4000; assert(!Read(&follower, out, true)); pause.packageFlags = 0;
            process->package->packageFlags = 0x4000; assert(!Read(&follower, out, true)); process->package->packageFlags = 0;
            leader.disabled = true; assert(!Read(&follower, out, true)); leader.disabled = false;
            follower.isInCombat = true; assert(!Read(&follower, out, true)); follower.isInCombat = false;
        }
        for (int type : {TESPackage::kPackageType_Dialogue, TESPackage::kPackageType_Combat, TESPackage::kPackageType_Travel}) {
            pause.type=type; assert(!Read(&follower, out, true));
        }
        pause.type=TESPackage::kPackageType_Follow; pause.refID=0x0B001234;
        assert(!Read(&follower,out,true));
        process->interrupt = nullptr;
        assert(Read(&follower, out, true));
    }
    // a mounted leader's own ride holds a created follow over his order, his follower still mounts
    pause.type = TESPackage::kPackageType_Follow; pause.refID = 0xFF002999; leadProcess.interrupt = &pause;
    assert(!Read(&follower, out) && !strcmp(out.rejection, "leader package changed"));
    riding.insert(leader.refID); assert(Read(&follower, out)); riding.clear();
    pause.type = TESPackage::kPackageType_Combat; riding.insert(leader.refID); assert(!Read(&follower, out)); riding.clear();
    leadProcess.interrupt = nullptr;
    leadProcess.processLevel = 1; assert(!Read(&follower, out)); leadProcess.processLevel = 0;
    follower.node = false; assert(!Read(&follower, out)); follower.node = true;
    TESObjectREFR marker; follower.linked = &marker;
    follow.type = TESPackage::kPackageType_Patrol;
    assert(!Read(&follower, out) && !strcmp(out.rejection, "no leg destination"));
    follower.linked = &follower;
    assert(!Read(&follower, out) && !strcmp(out.rejection, "no leg destination"));
    follower.linked = &leader;
    assert(Read(&follower, out));
    follow.type = TESPackage::kPackageType_Travel; assert(Read(&follower, out));
    follow.type = TESPackage::kPackageType_Sandbox; assert(!Read(&follower, out));
    follow.type = TESPackage::kPackageType_Follow; follow.target = &marker;
    assert(!Read(&follower, out)); follow.target = &leader;
    leader.refID = playerRefID; assert(!Read(&follower, out)); leader.refID = 0x12005678;
    Actor player, creature; player.refID = playerRefID; creature.typeID = kFormType_Creature;
    Node last{&leader}, creatureNode{&creature, &last}, playerNode{&player, &creatureNode}, empty{nullptr, &playerNode};
    ProcessManager::Get()->highActors.head = {&follower, &empty};
    UInt32 ids[3] = {0, 0, 0xDEADBEEF};
    assert(Snapshot(ids, 2) == 2 && ids[0] == follower.refID && ids[1] == leader.refID && ids[2] == 0xDEADBEEF);
    assert(Snapshot(ids, 1) == 1 && Snapshot(nullptr, 2) == 0 && Snapshot(ids, 0) == 0);
    empty.next = &empty;
    assert(Snapshot(ids, 3) == 1);
    SelfLed(ncr);
    puts("traveller eligibility: actor state, orders, factions, groups, lone legs and bounded snapshots passed");
}
'''
with TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "test.cpp").write_text(fixture + source + tests)
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root),
                    str(path / "test.cpp"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)

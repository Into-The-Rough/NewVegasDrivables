"""Run the production mounted-traveller lifecycle against controlled engine calls."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
runtime = (root / "drivables/MountedTravellers.cpp").read_text()
runtime = re.sub(r'^#include[^\n]*\n', '', runtime, flags=re.MULTILINE)

stub = r'''
#pragma once
#include <cstdint>
using UInt32 = std::uint32_t;
using UInt8 = std::uint8_t;
struct NVSESerializationInterface {
    bool (*OpenRecord)(UInt32, UInt32);
    bool (*WriteRecordData)(const void*, UInt32);
    UInt32 (*ReadRecordData)(void*, UInt32);
    bool (*ResolveRefID)(UInt32, UInt32*);
};
'''

fixture = r'''
#include "nvse/PluginAPI.h"
#include "drivables/MountedTravellers.h"
#include "drivables/TravellerEligibility.h"
#include "drivables/TravellerSettings.h"
#include "drivables/TravellerLedger.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
struct NiVector3 { float x=0, y=0, z=0; };
struct TESForm {
    UInt32 refID=0; bool actor=false;
    bool IsActor() const { return actor; }
    bool GetIsReference() const { return actor; }
};
struct Cell { void* worldSpace=nullptr; bool interior=false, attached=true; bool IsInterior() const { return interior; } bool IsAttached() const { return attached; } } cell;
struct Process { unsigned processLevel=0; } process;
struct TESObjectREFR : TESForm {
    TESForm* baseForm=nullptr;
    Cell* parentCell=&cell;
    NiVector3 position;
    bool deleted=false, disabled=false, node=true, seen=false;
    bool IsDeleted() const { return deleted; }
    bool GetDisabled() const { return disabled; }
    void* GetRefNiNode() const { return node ? (void*)this : nullptr; }
};
class Actor : public TESObjectREFR {
public:
    bool dead=false, suitable=true, isInCombat=false;
    Process* baseProcess=&process;
    UInt32 leader=0, destination=0;
    float radius=0;
    Drivables::TravellerEligibility::Category category=Drivables::TravellerEligibility::kCivilian;
    bool GetDead() const { return dead; }
};
class PlayerCharacter : public Actor {
public:
    static PlayerCharacter* GetSingleton();
};
namespace Test {
    std::map<UInt32, Actor> actors;
    std::map<UInt32, TESForm> bases;
    PlayerCharacter player;
    std::vector<UInt32> candidates;
    std::map<UInt32, UInt32> rides;
    std::set<UInt32> retained, claimed, queued;
    std::vector<UInt32> deleted, leftovers;
    std::vector<std::string> events;
    struct Asked { float side=0, back=0, cruise=0; UInt32 leader=0, destination=0; };
    std::map<UInt32, Asked> requests;
    std::map<UInt32, float> cruise;
    Drivables::TravellerSettings::Values settings;
    unsigned cap=8, ordinary=0, picks=0, spawns=0, starts=0, stops=0, steps=0, assigns=0, releases=0;
    UInt32 nextHorse=10000, playerHorse=0, lastDestination=0;
    bool source=true, world=true, racing=false, sourceAllowed=true, horseAllowed=true, traffic=true;
    bool pointSeen=false, clear=true, startOK=true, spawnOK=true, settingsPending=false;
    bool fired=false;
    std::string resetAt;
    Actor& Add(UInt32 id, UInt32 base, UInt32 leader=0) {
        TESForm& form=bases[base]; form.refID=base;
        Actor& actor=actors[id]; actor=Actor{}; actor.actor=true; actor.refID=id;
        actor.baseForm=&form; actor.leader=leader; actor.position.x=2000;
        return actor;
    }
    void Trip(const char* call) {
        events.emplace_back(call);
        if (!fired && resetAt==call) {
            fired=true;
            Drivables::MountedTravellers::Reset();
            rides.clear(); queued.clear();
            Drivables::MountedTravellers::Update(3.0f);
        }
    }
}
PlayerCharacter* PlayerCharacter::GetSingleton() { return &Test::player; }
TESForm* LookupForm(UInt32 id) {
    auto actor=Test::actors.find(id);
    return actor==Test::actors.end() ? nullptr : &actor->second;
}
void Log(const char*, ...) {}
namespace Drivables {
namespace HorseTakeover { unsigned pending=0; bool Waiting(unsigned id){ return pending && pending==id; } }
enum { kRide_Traveller=5, kNav_Destination=2 };
struct RideRequest {
    TESObjectREFR* vehicle=nullptr; Actor* driver=nullptr;
    UInt32 source=0, navMode=0, destRefID=0, groupLeaderVehID=0;
    float groupSide=0, groupBack=0, cruise=0;
};
UInt32 GetPlayerVehicle() { return Test::playerHorse; }
bool ActorIsRiding(UInt32 rider) {
    for (auto& pair:Test::rides) if (pair.second==rider) return true;
    return false;
}
UInt32 RideStateForVehicle(UInt32 horse) { return Test::rides.count(horse); }
bool RideVehicleRidden(UInt32 horse) { return RideStateForVehicle(horse)!=0; }
bool StartRide(const RideRequest& request, const char**) {
    assert(request.vehicle && request.driver && request.vehicle->refID!=request.driver->refID);
    bool alone=request.driver->leader==request.driver->refID;
    assert(request.source==kRide_Traveller && request.navMode==kNav_Destination);
    if (alone) assert(!request.groupLeaderVehID && request.destRefID==request.driver->destination);
    else assert(request.groupLeaderVehID==request.driver->leader && request.destRefID==request.driver->leader);
    Test::lastDestination=request.destRefID;
    Test::requests[request.vehicle->refID]={request.groupSide,request.groupBack,request.cruise,request.groupLeaderVehID,request.destRefID};
    ++Test::starts;
    if (Test::startOK) Test::rides[request.vehicle->refID]=request.driver->refID;
    Test::Trip("start"); return Test::startOK;
}
bool SetRideCruise(UInt32 horse, float cruise) {
    if (!Test::rides.count(horse)) return false;
    Test::cruise[horse]=cruise; return true;
}
bool StopRideByVehicle(UInt32 horse, bool) {
    ++Test::stops; Test::rides.erase(horse); Test::Trip("stop"); return true;
}
bool RequestRideDismount(UInt32 horse) {
    ++Test::steps; Test::rides.erase(horse); Test::Trip("dismount"); return true;
}
bool SafeDeleteSpawnedRef(TESObjectREFR* ref) {
    assert(ref && ref->baseForm && ref->baseForm->refID==500);
    assert(!Test::claimed.count(ref->refID) && !Test::retained.count(ref->refID) && ref->refID!=Test::playerHorse);
    Test::deleted.push_back(ref->refID); ref->deleted=true; Test::Trip("delete"); return true;
}
namespace TravellerSettings {
const Values& Current() { return Test::settings; }
void Init() {}
void Reload() { Test::settingsPending=true; }
bool ProcessPending() { bool result=Test::settingsPending; Test::settingsPending=false; return result; }
}
namespace TravellerSources {
bool Ready() { return Test::source; }
bool Allows(Actor*) { return Test::sourceAllowed; }
const char* Origin(UInt32) { return "test"; }
bool HorseAllowed(UInt32) { return Test::horseAllowed; }
UInt32 PickHorse() { ++Test::picks; return 500; }
void InitOrReload() {}
}
namespace TravellerEligibility {
void LogStop(Actor*, const char*) {}
bool Read(Actor* actor, Candidate& result, bool) {
    if (!actor || actor->dead || actor->disabled || actor->deleted || !actor->suitable || !actor->node
        || !actor->baseProcess || actor->baseProcess->processLevel || !actor->leader) return false;
    result.actorID=actor->refID; result.leaderID=actor->leader; result.category=actor->category;
    if (actor->leader==actor->refID) { result.destinationID=actor->destination; result.radius=actor->radius; }
    return true;
}
UInt32 People(Actor* leader, UInt32* out, UInt32 capacity) {
    UInt32 count=0;
    for (auto& pair:Test::actors)
        if (count<capacity && pair.first!=leader->refID && pair.second.leader==leader->refID && !pair.second.dead && !pair.second.disabled)
            out[count++]=pair.first;
    return count;
}
UInt32 Snapshot(UInt32* out, UInt32 capacity) {
    UInt32 count=std::min(capacity,(UInt32)Test::candidates.size());
    std::copy_n(Test::candidates.begin(),count,out); return count;
}
}
namespace TravellerHorseSpawn {
UInt32 Create(UInt32 base, UInt32 rider) {
    ++Test::spawns;
    UInt32 id=0;
    if (Test::spawnOK) { id=Test::nextHorse++; Test::Add(id,base).position=Test::actors.at(rider).position; }
    Test::Trip("spawn"); return id;
}
}
namespace Traffic {
bool Enabled() { return Test::traffic; }
bool WorldAllowed() { return Test::world; }
UInt32 SpawnBudget() {
    unsigned used=Test::ordinary+MountedTravellers::ActiveCount();
    return Test::cap>used ? Test::cap-used : 0;
}
float HorseCruise(Actor*) { return 3; }
}
namespace TrafficNotices {
void Spawned(const NiVector3&, TESObjectREFR*, TESObjectREFR*) {}
void Ended(TESObjectREFR*, TESObjectREFR*, const char*) {}
}
namespace TrafficOwnership {
void Assign(TESObjectREFR* horse, Actor* rider) {
    assert(horse->baseForm->refID==500 && rider->baseForm->refID==300);
    ++Test::assigns; Test::Trip("assign");
}
bool Release(UInt32 horse, TESObjectREFR* rider, bool deleting) {
    assert(Test::actors.at(horse).baseForm->refID==500 && rider->baseForm->refID==300 && !deleting);
    ++Test::releases; Test::Trip("release"); return true;
}
}
namespace TrafficLeftovers {
enum { kLeftover };
void Add(UInt32 horse, unsigned, bool vehicle) {
    assert(vehicle && Test::actors.at(horse).baseForm->refID==500);
    Test::leftovers.push_back(horse); Test::Trip("leftover");
}
}
namespace RideRequests {
bool Cancel(UInt32 horse) { Test::queued.erase(horse); return true; }
bool DriverQueued(UInt32 actor) { return Test::queued.count(actor)!=0; }
}
namespace RiderBrain { void ForgetParked(UInt32) {} }
namespace SpawnSafety {
void Begin(bool) {}
bool InView(TESObjectREFR* actor) { return actor && actor->seen; }
bool PointInView(const NiVector3&) { return Test::pointSeen; }
bool Clear(const NiVector3&, const char**) { return Test::clear; }
}
namespace VehicleAccess { bool IsRetained(UInt32 id) { return Test::retained.count(id)!=0; } }
namespace RideClaims { bool PlayerClaims(UInt32 id) { return Test::claimed.count(id)!=0; } }
namespace Racing { bool Active() { return Test::racing; } }
}
'''

checks = r'''
using namespace Drivables;
using TravellerLedger::Entry;
using TravellerLedger::Fate;
static void Fresh() {
    MountedTravellers::Reset();
    Test::actors.clear(); Test::bases.clear(); Test::candidates.clear(); Test::rides.clear();
    HorseTakeover::pending=0;
    Test::retained.clear(); Test::claimed.clear(); Test::queued.clear();
    Test::deleted.clear(); Test::leftovers.clear(); Test::events.clear(); Test::requests.clear(); Test::cruise.clear();
    Test::settings={}; Test::settings.chance=100;
    Test::cap=8; Test::ordinary=Test::picks=Test::spawns=Test::starts=Test::stops=Test::steps=0;
    Test::assigns=Test::releases=0; Test::nextHorse=10000; Test::playerHorse=0;
    Test::source=Test::world=Test::sourceAllowed=Test::horseAllowed=Test::clear=Test::startOK=Test::spawnOK=Test::traffic=true;
    Test::racing=Test::pointSeen=Test::settingsPending=Test::fired=false;
    Test::resetAt.clear(); Test::player=PlayerCharacter{};
    cell.interior=false; process.processLevel=0;
}
static Entry Seed(bool withHorse=true, UInt32 leader=100, UInt32 rider=200, UInt32 horse=1000) {
    Test::Add(leader,300); Test::Add(rider,300,leader);
    Entry entry; entry.leader=leader; entry.rider=rider; entry.riderBase=300;
    entry.horseBase=500; entry.horse=withHorse ? horse : 0; entry.roll=5;
    if (withHorse) Test::Add(horse,500);
    assert(TravellerLedger::Put(entry)); return entry;
}
static Entry Get(UInt32 rider=200) { Entry result; assert(TravellerLedger::Get(rider,result)); return result; }
static void Tick(float dt=2.1f) { MountedTravellers::Update(dt); }
static void Retirement() {
    for (unsigned cause=0;cause<3;++cause) {
        Fresh(); Seed(); Test::rides[1000]=200;
        if (cause==0) Test::actors.at(200).disabled=true;
        if (cause==1) Test::actors.at(200).node=false;
        if (cause==2) Test::actors.at(200).baseProcess=nullptr;
        Tick(); assert(Test::stops==1 && Test::steps==0 && Test::deleted.empty());
        Tick(); assert(Test::deleted==std::vector<UInt32>{1000});
        assert(!Get().horse && Get().fate==Fate::Available && MountedTravellers::ActiveCount()==0);
        assert(!Test::actors.at(200).deleted && Test::actors.at(200).disabled==(cause==0));
    }
    Fresh(); Seed(); Test::rides[1000]=200; Test::settings.enabled=false;
    Tick(); assert(Test::steps==1 && !Test::stops);
    Test::actors.at(1000).seen=true; Tick(); assert(Test::deleted.empty());
    Test::actors.at(1000).seen=false; Tick(); assert(Test::deleted.size()==1 && !Get().horse);
    Fresh(); Seed(); Test::actors.at(1000).baseForm=&Test::bases.at(300);
    Tick(); assert(!Get().horse && Test::deleted.empty());
    Fresh(); Entry unknown=Seed(); unknown.horseBase=0; assert(TravellerLedger::Put(unknown));
    Test::settings.enabled=false;
    Tick(); assert(!Get().horse && Test::deleted.empty() && !Test::stops && !Test::steps);
    Fresh(); Seed(); Test::rides[1000]=200; Test::actors.at(1000).isInCombat=true;
    Tick(); assert(Test::steps==1 && Test::deleted.empty());
    Test::actors.at(1000).isInCombat=false; Test::actors.at(1000).seen=true;
    Test::candidates={200};
    for(unsigned i=0;i<40;++i) Tick();
    assert(!Test::starts && !Test::spawns && Test::deleted.empty());
    Test::actors.at(1000).seen=false; Tick();
    assert(!Get().horse && Test::deleted==std::vector<UInt32>{1000});
    Tick(); assert(!Test::starts && !Test::spawns);
}
static void ClaimsAndDeaths() {
    Fresh(); Seed(); Test::rides[1000]=200;
    HorseTakeover::pending=1000; Test::claimed.insert(1000);
    Tick(); Tick();
    assert(Get().fate==Fate::Available && !Test::stops && !Test::releases && Test::deleted.empty());
    HorseTakeover::pending=0; MountedTravellers::ClaimHorse(1000);
    assert(Get().fate==Fate::Claimed && !Test::stops && !Test::releases && Test::deleted.empty());

    for (unsigned kind=0;kind<3;++kind) {
        Fresh(); Seed(); Test::rides[1000]=200;
        if (kind==0) Test::claimed.insert(1000);
        if (kind==1) Test::retained.insert(1000);
        if (kind==2) Test::playerHorse=1000;
        Test::settings.enabled=false;
        Tick(); Tick();
        assert(Get().fate==Fate::Claimed && !MountedTravellers::ActiveCount());
        assert(Test::deleted.empty() && Test::leftovers.empty() && !Test::stops && !Test::releases);
    }
    for (bool riderDead:{false,true}) {
        Fresh(); Seed(); Test::rides[1000]=200; Test::actors.at(riderDead ? 200 : 1000).dead=true;
        Tick(); Tick();
        assert(Get().fate==(riderDead ? Fate::RiderDead : Fate::HorseDead));
        assert(Test::stops==1 && Test::releases==1 && Test::leftovers==std::vector<UInt32>{1000});
        assert(Test::deleted.empty() && !Test::actors.at(200).deleted);
        Test::actors.at(200).dead=false; Test::actors.at(1000).dead=false;
        Test::candidates={200}; Tick(); assert(!Test::spawns && !Test::starts);
    }
}
static void Choices() {
    Fresh(); Seed(false); Test::candidates={200}; Test::settings.chance=5;
    for (unsigned i=0;i<10;++i) Tick();
    assert(!Test::spawns && Get().roll==5 && !Test::picks);
    Test::settings.chance=6; Tick();
    assert(Test::spawns==1 && Test::starts==1 && Test::assigns==1 && !Test::picks);
    UInt32 original=Get().horse;
    Test::actors.at(200).disabled=true; Tick(); Tick();
    assert(!Get().horse && Test::deleted==std::vector<UInt32>{original});
    Test::actors.at(200).disabled=false; Tick();
    assert(Test::spawns==1 && !Get().horse);
    for(unsigned i=0;i<31;++i) Tick();
    assert(Test::spawns==2 && Test::starts==2 && !Test::picks && Get().roll==5 && Get().horse!=original);
    Fresh(); Seed(false); Test::candidates={200}; Test::spawnOK=false;
    Tick(); Tick(); assert(Test::spawns==2 && !Test::starts && !Get().horse && !MountedTravellers::ActiveCount());
    assert(Get().roll==5 && Get().horseBase==500 && !Test::picks);
}
static void Gates() {
    for (unsigned gate=0;gate<13;++gate) {
        Fresh(); Seed(false); Test::candidates={200};
        if (gate==0) Test::settings.enabled=false;
        if (gate==1) Test::settings.civilian=false;
        if (gate==2) Test::source=false;
        if (gate==3) Test::world=false;
        if (gate==4) Test::ordinary=Test::cap;
        if (gate==5) Test::racing=true;
        if (gate==6) Test::pointSeen=true;
        if (gate==7) Test::sourceAllowed=false;
        if (gate==8) Test::horseAllowed=false;
        if (gate==9) cell.interior=true;
        Cell other; other.worldSpace=&other;
        if (gate==10) Test::actors[200].parentCell=&other;
        if (gate==11) Test::actors[100].parentCell=&other;
        //road traffic off is the master switch, the travellers' own toggle on or not
        if (gate==12) Test::traffic=false;
        Tick(); assert(!Test::spawns && !Test::starts);
    }
    //a rider already out steps off once unseen when road traffic is turned off, like its own toggle
    Fresh(); Seed(); Test::rides[1000]=200; Test::traffic=false;
    Tick(); assert(Test::steps==1 && !Test::stops);
    Test::actors.at(1000).seen=true; Tick(); assert(Test::deleted.empty());
    Test::actors.at(1000).seen=false; Tick(); assert(Test::deleted.size()==1 && !Get().horse);
    Fresh(); Test::cap=3; Test::ordinary=2;
    Seed(false,100,200); Seed(false,101,201); Seed(false,102,202);
    Test::candidates={200,201,202}; Tick();
    assert(Test::spawns==1 && MountedTravellers::ActiveCount()==1);
}
static void RestoreWithHistory() {
    Fresh();
    for (unsigned i=0;i<64;++i) {
        Entry past=Seed(true,100+i,200+i,1000+i); past.fate=Fate::Claimed;
        assert(TravellerLedger::Put(past));
    }
    Entry live=Seed(true,10000,20000,30000); Test::rides[live.horse]=live.rider;
    Tick(); assert(MountedTravellers::ActiveCount()==1 && MountedTravellers::OwnsPair(live.rider,live.horse));
    assert(Test::deleted.empty() && Test::leftovers.empty());
}
static void Reentry() {
    for (const char* action:{"spawn","assign","start"}) {
        Fresh(); Seed(false); Test::candidates={200}; Test::resetAt=action;
        Tick(); assert(Test::fired && !MountedTravellers::ActiveCount());
        Entry entry; assert(!TravellerLedger::Get(200,entry));
        assert(Test::events.back()==action);
        assert(Test::deleted.empty() && Test::leftovers.empty());
    }
    for (const char* action:{"stop","release"}) {
        Fresh(); Seed(); Test::rides[1000]=200; Test::actors.at(200).dead=true; Test::resetAt=action;
        Tick(); assert(Test::fired && !MountedTravellers::ActiveCount());
        assert(Test::events.back()==action && Test::leftovers.empty() && Test::deleted.empty());
    }
    Fresh(); Seed(); Test::rides[1000]=200; Test::actors.at(200).disabled=true; Test::resetAt="stop";
    Tick(); assert(Test::fired && Test::events.back()=="stop" && Test::deleted.empty());
    Fresh(); Seed(); Test::resetAt="start";
    Tick(); assert(Test::fired && Test::events.back()=="start" && Test::deleted.empty());
    Entry old; assert(!TravellerLedger::Get(200,old));
}
static Actor& Lone(float legLength, UInt32 rider=200, UInt32 marker=900) {
    Actor& walker=Test::Add(rider,300,rider);
    walker.destination=marker;
    Test::Add(marker,700).position.x=walker.position.x+legLength;
    Test::candidates={rider};
    return walker;
}
static void LoneLegs() {
    // one leg: placed, ridden to the package destination without a leader, stepped off there
    Fresh(); Lone(12000); Tick();
    assert(Test::spawns==1 && Test::starts==1 && Test::lastDestination==900);
    Entry leg=Get(200); assert(leg.rider==200 && leg.horse && MountedTravellers::OwnsPair(200,leg.horse));
    Tick(); assert(Test::starts==1 && !Test::steps);
    Test::actors.at(200).position.x=Test::actors.at(900).position.x-400; Tick();
    assert(Test::steps==1 && Test::deleted.empty());
    Test::actors.at(leg.horse).seen=true; Tick(); assert(Test::deleted.empty());
    Test::actors.at(leg.horse).seen=false; Tick();
    assert(Test::deleted==std::vector<UInt32>{leg.horse} && !Get(200).horse && Get(200).fate==Fate::Available);
    Test::actors.at(200).position.x=2000; Test::actors.at(900).position.x=20000;
    for(unsigned i=0;i<20;++i) Tick();
    assert(Test::spawns==1 && Test::starts==1);
    for(unsigned i=0;i<20;++i) Tick();
    assert(Test::spawns==2 && Test::starts==2 && Get(200).horse!=leg.horse);
    // the package radius widens the reach
    Fresh(); Lone(12000).radius=3000; Tick(); assert(Test::starts==1);
    Test::actors.at(200).position.x=Test::actors.at(900).position.x-2900; Tick(); assert(Test::steps==1);
    // a short leg is walked
    Fresh(); Lone(3400); for(unsigned i=0;i<5;++i) Tick(); assert(!Test::spawns && !Test::starts);
    Fresh(); Lone(3600); Tick(); assert(Test::spawns==1 && Test::starts==1);
    // a package change mid-leg ends the leg
    Fresh(); Lone(12000); Tick(); assert(Test::starts==1);
    Test::Add(901,700).position.x=9000; Test::actors.at(200).destination=901; Tick();
    assert(Test::steps==1 && Test::starts==1);
    // a lone ride that ends early is not restarted, its horse retires unseen
    Fresh(); Lone(12000); Tick(); UInt32 horse=Get(200).horse; Test::rides.clear();
    for(unsigned i=0;i<4;++i) Tick();
    assert(Test::starts==1 && Test::deleted==std::vector<UInt32>{horse} && !Get(200).horse);
    // interrupted mid-leg: the rider gets off and the horse retires
    Fresh(); Lone(12000); Tick(); horse=Get(200).horse; Test::actors.at(200).suitable=false; Tick();
    assert(Test::steps==1); Tick(); assert(Test::deleted==std::vector<UInt32>{horse});
    // a restored horse rides the leg again after a load, nothing remembers the old ride
    Fresh(); Lone(12000);
    Entry saved; saved.leader=saved.rider=200; saved.riderBase=300; saved.horseBase=500; saved.horse=1000; saved.roll=5;
    Test::Add(1000,500); assert(TravellerLedger::Put(saved));
    Tick(); assert(Test::starts==1 && Test::lastDestination==900 && Test::rides.at(1000)==200);
    // a lone rider already there keeps its restored horse out of the saddle
    Fresh(); Lone(300); Test::Add(1000,500); assert(TravellerLedger::Put(saved));
    Tick(); assert(!Test::starts); Tick(); assert(Test::deleted==std::vector<UInt32>{1000});
}
static void Groups() {
    // a group that wins its roll rides as one: the leader to his own leg, each follower in a place of its own beside him
    Fresh(); Seed(false); Test::Add(201,300,100); Test::Add(202,300,100);
    Actor& leader=Test::actors.at(100); leader.leader=100; leader.destination=900;
    Test::Add(900,700).position.x=leader.position.x+12000;
    Test::candidates={100,200,201,202}; Tick();
    assert(Test::spawns==4 && Test::starts==4 && MountedTravellers::ActiveCount()==4);
    assert(Get(100).roll==5 && Get(201).roll==5 && Get(202).roll==5 && Get(100).leader==100 && Get(201).leader==100);
    UInt32 mount=Get(100).horse;
    // his people were still on foot as he mounted, so he set off at their pace
    assert(!Test::requests.at(mount).leader && Test::requests.at(mount).destination==900 && Test::requests.at(mount).cruise==1.0f);
    auto first=Test::requests.at(Get(200).horse), second=Test::requests.at(Get(201).horse), third=Test::requests.at(Get(202).horse);
    assert(first.leader==100 && first.side==450 && first.back==300 && first.cruise==3);
    assert(second.side==-450 && second.back==300 && third.side==450 && third.back==600);
    // every one of his people mounted, he rides his own pace
    Tick(); assert(Test::cruise.at(mount)==3 && Test::starts==4);
    // one of them back on foot, he holds a walking pace and the others keep their places
    Test::actors.at(201).suitable=false; Tick(); Tick();
    assert(Test::steps==1 && Test::cruise.at(mount)==1.0f && !Get(201).horse && MountedTravellers::ActiveCount()==3);
    // the one who walked takes the place left open when it rides again
    Test::actors.at(201).suitable=true;
    for(unsigned i=0;i<31;++i) Tick();
    assert(Test::spawns==5 && Test::starts==5 && Test::requests.at(Get(201).horse).side==-450 && Test::requests.at(Get(201).horse).back==300);
    Tick(); assert(Test::cruise.at(mount)==3);
    // a leader who mounts last sets off at his own pace
    Fresh(); Seed(false); Test::actors.at(100).leader=100; Test::actors.at(100).destination=900;
    Test::Add(900,700).position.x=14000;
    Test::candidates={200,100}; Tick();
    assert(Test::starts==2 && Test::requests.at(Get(100).horse).cruise==3);
    // a group that loses its roll walks as one, a later member holds the same roll
    Fresh(); Seed(false); Test::Add(201,300,100); Test::candidates={200,201}; Test::settings.chance=5;
    for (unsigned i=0;i<5;++i) Tick();
    assert(!Test::spawns && Get(201).roll==5);
    Test::settings.chance=6; Tick(); assert(Test::spawns==2 && Test::starts==2);
    // a leader with no people of his own rides his leg at his own pace
    Fresh(); Lone(12000); Tick(); assert(Test::requests.at(Get(200).horse).cruise==3);
}
int main() {
    Retirement(); ClaimsAndDeaths(); Choices(); Gates(); RestoreWithHistory(); Reentry(); LoneLegs(); Groups();
    puts("MountedTravellersHarness: passed");
}
'''

with tempfile.TemporaryDirectory() as directory:
    temp = Path(directory)
    (temp / "nvse").mkdir()
    (temp / "nvse/PluginAPI.h").write_text(stub)
    (temp / "harness.cpp").write_text(fixture + runtime + checks)
    subprocess.run([
        "g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
        "-I", str(temp), "-I", str(root), str(temp / "harness.cpp"),
        str(root / "drivables/TravellerLedger.cpp"), "-o", str(temp / "harness"),
    ], check=True)
    subprocess.run([str(temp / "harness")], check=True)

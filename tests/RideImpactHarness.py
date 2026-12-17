"""Exercise the kit and mount hit paths with party changes and reentrant engine calls."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def source(path):
    return (root / path).read_text()


def production(path):
    return re.sub(r'^#(?:include|pragma).*', '', source(path), flags=re.M)


def part(text, start, stop):
    pos = text.index(start)
    return text[pos:text.index(stop, pos)]


core = source("Drivables.cpp")
solo = source("drivables/MountSolo.cpp")
assert "MountStrike::Deliver(" in core and solo.count("DeliverMountKick(mount, pc,") == 2
kits = source("drivables/HungParts.cpp")
cuts = part(kits, "static bool Cuts(", "static void Train(")
assert cuts.index("SpikeRam::kMinSpeed") < cuts.index("SpikeRam::Cut(")
spikes = production("drivables/SpikeRam.cpp")
pair = source("drivables/JourneyPair.cpp")
fixture = r"""
#include <cassert>
#define DRIVABLES_BUILD_MODE 2
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <cstdio>
#include "drivables/SpikeRam.h"
#include "drivables/JourneyPair.h"
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm {
    UInt32 refID=0;
    bool IsActor() {return true;}
    bool GetIsReference() {return true;}
} base{8};
struct TESObjectREFR : TESForm {
    TESForm* baseForm=&base;
    NiVector3 position;
    void* parentCell=&base;
    bool deleted=false;
    bool IsDeleted() {return deleted;}
    bool GetDisabled() {return false;}
    void* GetRefNiNode() {return this;}
};
struct Actor;
unsigned attacks,hits,limbs,damage,pushes,trophies,blood,probes,world,assigned,crew,parked;
bool ride=true;
enum Stage {Normal,JoinOnReaction,LeaveOnReaction,ReplaceOnHit,JoinOnLimb,ResetOnDamage} stage;
struct Process {
    void PushActorAway(Actor*,float,float,float,float) {++pushes;}
} process;
struct Actor : TESObjectREFR {
    bool team=false,dead=false;
    Process* baseProcess=&process;
    bool GetDead(){return dead;}
    const char* GetName(){return "test";}
    float AdjustPushForce(float force){return force;}
    void DamageActorValue(unsigned,float,Actor*){
        ++limbs;
        if (stage==JoinOnLimb) team=true;
    }
    void DamageHealthAndFatigue(float,float,Actor*){
        ++damage;
        if (stage==ResetOnDamage) ++world;
    }
} mount,ally,other,replacement;
struct PlayerCharacter : Actor {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
Actor* driver=&player;
Actor* forms[10];
TESForm* LookupForm(unsigned id){return forms[id];}
struct Node {Actor* data;Node* next;};
Node second{&other,nullptr},first{&ally,&second};
struct ProcessManager {
    struct { Node* Head(){return &first;} } highActors;
    static ProcessManager* Get(){static ProcessManager pm;return &pm;}
};
unsigned SpawnedActorWorld() {return world;}
namespace Drivables {
struct Config {};
struct Session {struct {float speed;} planarMotion;} session;
Session* s_cur=&session;
template<class... Args> void Log(const char*,Args...) {}
template<class Result,class... Args> void ThisCall(unsigned addr,Actor* self,Actor* target,Args...) {
    if (addr==0x8987F0) {
        assert(target==&player);
        ++attacks;
        if(stage==JoinOnReaction) self->team=true;
        if(stage==LeaveOnReaction) ride=false;
    } else {
        assert(addr==0x899CB0 && self==&player);
        ++hits;
        if(stage==ReplaceOnHit) forms[target->refID]=&replacement;
    }
}
namespace PlayerSide {bool Holds(Actor* who){return who && (who==&player || who->team);}}
namespace RideCrews {
    constexpr unsigned kSeats=3;
    unsigned Members(unsigned vehicle,unsigned (&seats)[3]){
        seats[0]=0; seats[1]=0; seats[2]=vehicle==2?crew:0; return seats[2]!=0;
    }
}
namespace SeatOccupancy {
    unsigned OccupantVehicle(unsigned id){return id==assigned ? 2 : 0;}
    bool IsSeatedOccupant(unsigned){return false;}
}
namespace RiderBrain {bool IsParked(unsigned id,unsigned vehicle){return vehicle==2 && parked==id;}}
namespace RideContinuation {
    unsigned CapturePlayer(Actor*){return world;}
    bool CurrentPlayer(unsigned captured){return ride && captured==world;}
}
bool IsLivingMountActor(Actor* a){return a==&mount;}
bool IsRegisteredVehicleActor(Actor*){return false;}
namespace RaceActorCollision {bool Ignores(unsigned,Actor*){return false;}}
bool IsCombatSurrogate(unsigned){return false;}
unsigned RideVehicleForDriver(unsigned){return 0;}
Actor* CurrentDriverActor(){return driver;}
unsigned VehicleFilterInfo(TESObjectREFR*,unsigned){return 0;}
bool ProbeRay(float,float,float,float,float,float,unsigned,float* fraction,unsigned* actor){
    ++probes; *fraction=.5f; *actor=3; return true;
}
void PlayRandomFromFolder(const char*,float,NiVector3*){}
constexpr unsigned kAVCode_LeftMobilityCondition=1,kAVCode_RightMobilityCondition=2;
namespace HungParts {
    enum {kSide=1,kFront,kRear};
    bool Spiked(unsigned,bool){return true;}
    bool Grinds(unsigned,bool){return true;}
    void Bloody(unsigned,unsigned){++blood;}
}
namespace RunOverPush {void Strike(Actor*,TESObjectREFR*,float,float,float,bool,const Config&) {++pushes;}}
namespace JourneyPair {
""" + part(pair, "Identity Capture(", "Identity Rider(") + part(pair, "TESObjectREFR* Resolve(", "bool Move(") + """
}
}
""" + production("drivables/VehicleReference.h") + production("src/RideImpact.h") + production("src/MountStrike.h")
fixture += part(spikes, "namespace Drivables::SpikeRam", "static bool Sever(")
fixture += "static void Butcher(const Watched&) {++trophies;}\n" + spikes[spikes.index("static Watched* Slot("):]
fixture += r"""
using namespace Drivables;
void Reset() {
    SpikeRam::Reset();
    attacks=hits=limbs=damage=pushes=trophies=blood=probes=assigned=crew=parked=0;
    stage=Normal;ride=true;driver=&player;
    session.planarMotion.speed=500;
    player.refID=1; mount.refID=2;
    ally={};ally.refID=3;ally.position={0,80,0};
    other={};other.refID=4;other.position={5,90,0};
    replacement=ally;
    forms[1]=&player;forms[2]=&mount;forms[3]=&ally;forms[4]=&other;
    first.next=nullptr;
}
void Protect(int index) {
    if(index==0) ally.team=true;
    if(index==1) assigned=ally.refID;
    if(index==2) crew=ally.refID;
    if(index==3) parked=ally.refID;
}
bool Strike(bool cut,float speed) {
    Config cfg;
    return cut ? SpikeRam::Cut(&mount,cfg,{},{},42,speed) : SpikeRam::Swipe(&mount,cfg,{},{},42,speed);
}
void Kick(bool front=true){MountStrike::Deliver(&mount,&player,front,0,20);}
int main() {
    for (int i=0;i<4;++i) {
        for (bool cut : {true,false}) {
            Reset(); Protect(i);
            assert(!Strike(cut,300));
            SpikeRam::Struck(&mount,&ally);
            SpikeRam::Update(.01f);
            assert(!pushes && !limbs && !damage && !blood);
            Reset(); assert(Strike(cut,300));
            Protect(i); SpikeRam::Update(.01f);
            assert(pushes==1 && !limbs && !damage && !blood);
        }
        Reset(); Protect(i); Kick(); assert(!attacks && !hits && !pushes && !damage);
        first.next=&second; Kick(); assert(attacks==1 && hits==1 && pushes==1 && damage==1);
        Reset(); Protect(i); ally.position.y=-80; Kick(false); assert(!attacks);
    }
    for (float speed : {0.f, -250.f, 5.f, NAN, INFINITY}) {
        Reset(); assert(!Strike(true,speed) && !Strike(false,speed)); assert(!probes);
    }
    Reset(); session.planarMotion.speed=0; SpikeRam::Struck(&mount,&ally); SpikeRam::Update(.01f);
    assert(!blood && !damage);
    Reset(); assert(Strike(true,300)); SpikeRam::Update(.01f); assert(damage==1 && limbs==1 && pushes==1);
    Reset(); assert(Strike(true,300)); forms[3]=&replacement; SpikeRam::Update(.01f); assert(!blood && !limbs);
    Reset(); assert(Strike(true,300)); stage=JoinOnLimb; SpikeRam::Update(.01f); assert(limbs==1 && !damage);
    Reset(); assert(Strike(false,300)); ally.team=true; ally.dead=true; SpikeRam::Update(.01f);
    assert(!trophies && !blood);
    Reset(); driver=&other; ally.team=true; SpikeRam::Struck(&mount,&ally); SpikeRam::Update(.01f);
    assert(limbs==1 && damage==1);
    Reset(); driver=&other; other.team=true; ally.team=true; SpikeRam::Struck(&mount,&ally); SpikeRam::Update(.01f);
    assert(!limbs && !damage);
    for (auto event : {JoinOnReaction,LeaveOnReaction,ReplaceOnHit,ResetOnDamage}) {
        Reset(); stage=event; Kick(); assert(attacks==1 && !pushes);
        assert(hits==(event==ReplaceOnHit || event==ResetOnDamage));
        assert(damage==(event==ResetOnDamage));
    }
    puts("PASS kit speed, followers, seat assignments, returning crew, unrelated drivers, mount strike callbacks and identity reuse");
}
"""
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / "ride-impact"
    subprocess.run(["g++", "-x", "c++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-Wno-multichar",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie", "-I", str(root),
                    "-", "-o", str(exe)], input=fixture, text=True, check=True)
    subprocess.run([exe], check=True)

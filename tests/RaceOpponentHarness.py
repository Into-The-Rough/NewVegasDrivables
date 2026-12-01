#!/usr/bin/env python3
"""exercise production run-over and opponent presence decisions with engine calls stubbed."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]


def function(source, name):
    match = re.search(r'\b'+name+r'\([^;{}]*\)\s*\{', source)
    assert match, name
    depth = 1
    for pos in range(match.end(), len(source)):
        if source[pos] == '{': depth += 1
        if source[pos] == '}': depth -= 1
        if not depth: return source[match.start():pos+1]
    raise AssertionError(name)


physics = (root/'drivables/HavokPhysics.cpp').read_text()
combat = function((root/'drivables/VehicleCombat.cpp').read_text(), 'UpdateRunOver')
race = (root/'drivables/Racing.cpp').read_text()
core = (root/'Drivables.cpp').read_text()
sweep = 'void '+function(physics, 'HkForwardSweep')
driver = 'UInt32 '+function(core, 'RideVehicleForDriver')
update = function(race, 'Update')
end = update.index('if (i && (!session')
presence = re.search(r'r\.car\.present\s*=[^;]+;', function(race, 'ReadCar')).group()
assert 'GetRefNiNode()' in presence and 'ReadyForDrive' not in presence
ended = update[end:update.index('Sample sample = Project', end)]
assert 'RetireCar' not in ended, 'an ended ride must leave its car visible'
collect, dispatch = combat.split('float hitSpeed', 1)
for part in (collect, dispatch):
    assert 'RideVehicleForDriver(' in part and 'SeatOccupancy::IsSeatedOccupant(' in part
assert all('RaceActorCollision::Ignores(' in part for part in (collect,dispatch))
assert dispatch.index('RideVehicleForDriver(') < dispatch.index('RunOverPush::Hit(')

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#define __declspec(x)
using UInt32=uint32_t; using UInt8=uint8_t;
struct Point { float x=0,y=0,z=0; };
struct Actor;
struct Process { void PushActorAway(Actor*,float,float,float,float); } process;
struct TESForm { UInt32 refID=0; bool actor=false; bool IsActor(){return actor;} };
struct NiNode { UInt32 m_flags=0; } node;
struct hkpWorldObject { UInt8 layerType=8;unsigned short group=7; } hitBody;
struct TESObjectREFR:TESForm { Point position; bool loaded=true; TESForm* baseForm=nullptr; NiNode* GetRefNiNode(){return loaded?&node:nullptr;} };
int pushes=0, damages=0;
void AfterPush();
void AfterDamage();
struct Actor:TESObjectREFR {
    Process* baseProcess=&process; bool dead=false, isTeammate=false; unsigned lifeState=0;
    bool GetDead(){return dead;}
    float AdjustPushForce(float f){return f;}
    void DamageHealthAndFatigue(float,float,Actor*){++damages;AfterDamage();}
};
void Process::PushActorAway(Actor*,float,float,float,float){++pushes;AfterPush();}
struct PlayerCharacter:Actor { static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
Actor victim;
TESObjectREFR vehicle;
UInt32 rayID=0, passengerID=0, surrogateID=0, registeredID=0;
constexpr UInt32 kMaxAiSessions=8;
struct Bank { bool driving=false; struct { UInt32 refID=0;UInt32 RefID()const{return refID;} } aiNpc; UInt32 vehRefID=0;struct{float speed=1800,fvWX=0,fvWY=0;}planarMotion; };
Bank s_aiSessions[kMaxAiSessions];
Bank s_playerSession;
Bank session; Bank* s_cur=&session;
UInt32 s_vehRefID=10, world=1;
bool rebound=false, active=true;
int pushEffect=0, damageEffect=0;
Actor replacement;
UInt32 SpawnedActorWorld(){return world;}
TESObjectREFR* ResolveVehicleRef(){return s_vehRefID==vehicle.refID?&vehicle:nullptr;}
void AfterPush(){if(pushEffect==1)++world;else if(pushEffect==2)s_vehRefID=0;else if(pushEffect==3)rebound=true;else if(pushEffect==4)victim.dead=true;else if(pushEffect==5)victim.baseProcess=nullptr;}
void AfterDamage(){if(damageEffect==1)++world;else if(damageEffect==2)s_vehRefID=0;}
TESForm* LookupForm(UInt32 id){return id==victim.refID?(rebound?&replacement:&victim):id==player.refID?&player:nullptr;}
namespace SeatOccupancy {bool IsSeatedOccupant(UInt32 id){return id&&id==passengerID;}}
bool IsCombatSurrogate(UInt32 id){return id&&id==surrogateID;}
bool IsRegisteredVehicleActor(TESObjectREFR* ref){return ref->refID==registeredID;}
Actor* CurrentDriverActor(){return &player;}
bool HkActive(){return active;}
constexpr UInt8 kCombatProxy_Ram=4;
unsigned knocks=0, provokes=0;
bool SecondKnock(UInt32){return ++knocks>=2;}
void ProvokeRider(UInt32,UInt8 reason){assert(reason==kCombatProxy_Ram);++provokes;}
UInt32 VehicleFilterInfo(TESObjectREFR*,int){return 37;}
struct Config {
    bool parkedBump=true;
    float runOverMinSpeed=100,runOverForce=5,runOverDamageMinSpeed=200;
    float runOverDamageMult=.12f,runOverCooldown=2,mass=1000;
} s_cfg;
namespace RunOverPush {
float LaunchSpeed(float speed,float,float){return speed;}
void Strike(Actor* actor,TESObjectREFR*,float force,float x,float y,bool,const Config&){actor->baseProcess->PushActorAway(actor,x,y,0,force);}
void Hit(Actor* actor,TESObjectREFR* vehicle,float force,float x,float y,bool ragdoll,bool,const Config& c){Strike(actor,vehicle,force,x,y,ragdoll,c);}
}
float EffectiveDynamicsHalfTrack(const Config&,float f){return f;}
float EffectiveDynamicsFrontDistance(const Config&){return 150;}
float EffectiveDynamicsRearDistance(const Config&){return 150;}
float&s_speed=session.planarMotion.speed;float s_fAlpha=0;float&s_fvWX=session.planarMotion.fvWX;float&s_fvWY=session.planarMotion.fvWY;float s_hkImpScale=1;
UInt8* s_hkBody=nullptr; UInt8* s_hkWorldObj=nullptr;
bool s_hkImpulsedThisFrame=false;
constexpr float kHavokPerGameVel=1;
constexpr UInt32 kFunc_ApplyLinearImpulse=0;
struct Hit { UInt32 refID=0;float cooldown=0; } s_recentHits[16];
UInt32 s_recentHitCount=0;
bool ProbeRay(float,float,float,float,float,float,UInt32,float*,UInt32* id,TESObjectREFR**,int*,UInt8** body){*id=rayID;*body=(UInt8*)&hitBody;return true;}
namespace RaceActorCollision {bool active=false; bool Ignores(unsigned id,TESObjectREFR* r){return active && id==10 && r && r->IsActor() && !static_cast<Actor*>(r)->GetDead() && !IsRegisteredVehicleActor(r);}}
namespace OrganicHits {float ActorMass(Actor*){return 80;} void Hit(UInt32,float,float,Point){}}
bool s_engineOn=true;
namespace CarCrush {bool IsCrushed(UInt32){return false;}bool IsReady(UInt32){return false;}}
namespace CarCrushClimb {bool Supports(const Config&){return false;}}
namespace OneBody { bool Bump(UInt32,float){return false;} }
namespace PedestrianImpact { unsigned Prepare(TESObjectREFR*,Actor*){return 0;}bool Arm(unsigned){return false;} }
namespace RoadsideFx { struct Impact {Point p,dir;float speed;}; }
struct PropImpactResult { bool broke=false,accepted=false;float workKJ=0; };
PropImpactResult DestroyRoadsideProp(TESObjectREFR*,float,const RoadsideFx::Impact*){return {};}
namespace RoadsideContact { float Retain(float,float){return 1;} }
void HkApplySpeedChange(UInt8*,float,float,float,float){}
template<class R,class... A> R ThisCall(UInt32,A...){return R();}
template<class... A> void Log(const char*,A...){}
struct Racer { struct { bool present=true;Point p; } car; float unloaded=0,hp=-1,fuel=-1;UInt32 vehicle=10;bool remote=false;char name[10]={}; };
Racer s_racers[4];
int retirements=0;
void RetireCar(Racer& r){++retirements;r.vehicle=0;}
float VehicleHealth(UInt32){return 75;}
float VehicleFuel(UInt32){return 40;}
float Distance(Point a,Point b){return std::hypot(a.x-b.x,a.y-b.y);}
'''

tests = r'''
void clear(){
    RaceActorCollision::active=false;pushes=damages=0;s_recentHitCount=0;passengerID=surrogateID=registeredID=0;
    s_playerSession={};
    rebound=false;active=true;world=1;s_vehRefID=10;s_cur=&session;pushEffect=damageEffect=0;
    victim={};victim.refID=100;victim.actor=true;rayID=100;
    for(auto& b:s_aiSessions)b={};
}
void noHit(){HkForwardSweep(&vehicle,false);assert(pushes==0&&damages==0&&s_recentHitCount==0);}
int main(){
    vehicle.refID=10;player.refID=20;player.actor=true;
    for(unsigned bank=0;bank<kMaxAiSessions;++bank){
        clear();s_aiSessions[bank].driving=true;s_aiSessions[bank].vehRefID=30+bank;
        s_aiSessions[bank].aiNpc.refID=100;noHit();
    }
    puts("PASS all eight seated driver banks reject pedestrian push/damage");
    clear();passengerID=100;noHit();
    clear();surrogateID=100;noHit();
    clear();registeredID=100;noHit();
    clear();rayID=20;s_playerSession.driving=true;noHit();
    clear();rayID=20;HkForwardSweep(&vehicle,false);assert(pushes==1&&damages==1);
    clear();RaceActorCollision::active=true;noHit();
    RaceActorCollision::active=false;HkForwardSweep(&vehicle,false);assert(pushes==1&&damages==1);
    puts("PASS active race suppresses sweep push and damage; ordinary driving restored afterwards");
    puts("PASS passenger, combat surrogate, vehicle actor and player excluded");
    clear();victim.dead=true;noHit();
    clear();victim.baseProcess=nullptr;noHit();
    clear();victim.loaded=false;HkForwardSweep(&vehicle,false);assert(!pushes&&!damages);
    clear();HkForwardSweep(&vehicle,false);assert(pushes==1&&damages==1);
    puts("PASS loaded pedestrian still takes one run-over hit; unavailable actors are not pushed");
    clear();s_aiSessions[3].aiNpc.refID=100;s_aiSessions[3].vehRefID=33;
    HkForwardSweep(&vehicle,false);assert(pushes==1&&damages==1);
    puts("PASS former driver on foot is eligible again");
    for(int effect=1;effect<=5;++effect){clear();pushEffect=effect;HkForwardSweep(&vehicle,false);assert(pushes==1&&damages==0);}
    for(int effect=1;effect<=2;++effect){clear();damageEffect=effect;HkForwardSweep(&vehicle,false);assert(pushes==1&&damages==1);}
    puts("PASS push callbacks cannot damage a rebound/dead actor or continue across world/ride teardown");
    knocks=provokes=0;clear();HkForwardSweep(&vehicle,true);assert(pushes==1&&damages==0&&provokes==0);
    clear();HkForwardSweep(&vehicle,true);assert(pushes==1&&damages==0&&provokes==1);
    clear();victim.isTeammate=true;HkForwardSweep(&vehicle,true);assert(pushes==1&&damages==0&&provokes==2);
    puts("PASS push-only sweep never damages, every later knock goes to ProvokeRider, which owns the player side check");
    Racer r;victim.loaded=true;readPresence(r,&victim);assert(r.car.present);
    victim.loaded=false;readPresence(r,&victim);assert(!r.car.present);
    puts("PASS scene availability determines presence independently of hull configuration");
}
'''

with TemporaryDirectory(prefix='race-opponents-') as temp:
    cpp=Path(temp)/'test.cpp';exe=Path(temp)/'test'
    cpp.write_text(fixture+driver+sweep+
                   'void readPresence(Racer& r,TESObjectREFR* veh){'+presence+'}\n'+tests)
    subprocess.run(['g++','-std=c++17','-g','-O1','-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS contact collection/action exclusion and ended-ride lifetime integration contracts')

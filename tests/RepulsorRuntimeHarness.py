#!/usr/bin/env python3
"""exercise the repulsor's victim selection, assault ordering, falloff and cooldown."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/Repulsor.cpp').read_text()
body=source[source.index('namespace Drivables::Repulsor'):]
fixture=r'''
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
using UInt8=unsigned char;
using UInt32=uintptr_t;
using DWORD=unsigned long;
DWORD tick=100000;
DWORD GetTickCount(){return tick;}
struct NiVector3 { float x=0,y=0,z=0; };
struct NiNode {};
struct TESWorldSpace {};
struct TESObjectCELL { TESWorldSpace* worldSpace=nullptr; };
struct TESActorBaseData { enum {kFlags_NoKnockdowns=1<<26,kFlags_NotPushable=1<<27}; UInt32 flags=0; };
struct TESForm { UInt32 refID=0; virtual bool IsActor(){return false;} virtual ~TESForm(){} };
struct TESActorBase:TESForm { TESActorBaseData baseData; };
struct Actor;
std::vector<const char*> events; std::vector<UInt32> order;
struct BaseProcess { UInt32 processLevel=0; float lastForce=0; NiVector3 lastOrigin;
 void PushActorAway(Actor* a,float x,float y,float z,float f);};
TESObjectCELL cellA,cellB; TESWorldSpace worldA;
struct TESObjectREFR:TESForm { NiVector3 position; TESObjectCELL* parentCell=&cellA; };
struct Actor:TESObjectREFR {
 enum {kLifeState_Alive=0}; bool isTeammate=false,deleted=false,disabled=false,ghost=false,knocked=false,seated=false;
 UInt32 lifeState=0; BaseProcess process; BaseProcess* baseProcess=&process; TESForm* baseForm=nullptr; NiNode node;
 bool IsActor() override {return true;} bool IsCreature(){return false;}
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;} NiNode* GetRefNiNode(){return &node;}
 bool GetIsGhost(){return ghost;} bool GetHasKnockedState(){return knocked;} UInt32 GetSitSleepState(){return seated;}
 float AdjustPushForce(float f){return f*10;}
};
void BaseProcess::PushActorAway(Actor* a,float x,float y,float z,float f){lastForce=f;lastOrigin={x,y,z};a->knocked=true;events.push_back("push");order.push_back(a->refID);}
struct PlayerCharacter:Actor { static PlayerCharacter* GetSingleton(); };
PlayerCharacter player; PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
template<typename T> struct ListNode { T data; ListNode* next; };
struct ActorList { ListNode<Actor*>* head=nullptr; ListNode<Actor*>* Head(){return head;} };
struct ProcessManager { ActorList highActors; static ProcessManager* Get(); };
ProcessManager manager; ProcessManager* ProcessManager::Get(){return &manager;}
Actor actors[40]; ListNode<Actor*> nodes[40]; TESObjectREFR bike;
TESForm* LookupForm(UInt32 id){ if(id==bike.refID)return &bike; for(auto& a:actors) if(a.refID==id) return &a; return nullptr; }
constexpr unsigned LAYER_CAMERAPICK=37;
namespace Drivables {
 UInt32 wallFrom=0;unsigned rayCount=0;
 bool IsRegisteredVehicleActor(TESObjectREFR* r){return r->refID==0x500;}
 bool IsLivingMountActor(TESObjectREFR* r){return r->refID>=0x600&&r->refID<0x610;}
 UInt32 riddenHorse=0,tetheredHorse=0,pettedHorse=0,ownedHorse=0,crashRefused=0; unsigned crashes=0;
 bool AnySessionDriving(UInt32 id){return id==riddenHorse;}
 void* SessionForVehicle(UInt32 id){return id==riddenHorse?(void*)1:nullptr;}
 bool HorsePettingActive(UInt32 id){return id==pettedHorse;}
 namespace HorseFalls { bool Holds(unsigned){return false;} bool BeginCrash(Actor* a){if(a->refID==crashRefused)return false;++crashes;return true;} }
 namespace HorseTethers { bool Contains(UInt32 id){return id==tetheredHorse;} }
 namespace HorseOwnership { bool IsOwned(TESObjectREFR* r){return r->refID==ownedHorse;} }
 bool IsCombatSurrogate(UInt32 id){return id==0x502;}
 bool IsAiSessionDriver(UInt32 id){return id==0x503;}
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8 layer){return layer;}
 bool ProbeRay(float x0,float,float,float x1,float y1,float,UInt32,float* frac,UInt32* hit,TESObjectREFR**,int*,UInt8**,NiVector3*,bool,bool* complete){
  ++rayCount;*complete=true;
  for(auto& a:actors) if(a.position.x==x1&&a.position.y==y1){ if(a.refID==wallFrom){*frac=.5f;*hit=0;return true;} *frac=.99f;*hit=a.refID;return true;}
  *frac=1;return false;}
 void Log(const char*,...){}
 namespace Records { unsigned knockdowns=0; void Knockdowns(unsigned count){knockdowns+=count;} }
 struct Config { UInt32 repulsor=1; float repulsorRadius=600,repulsorForce=14,repulsorCooldown=4; };
}
unsigned attacked=0; bool resetDuringAttack=false; UInt32 knockOnAttack=0;
namespace Drivables::Repulsor { void Reset(); }
template<typename R> R ThisCall(UInt32 address,Actor* victim,PlayerCharacter* attacker,void* effect){
 if(address!=0x8987F0||attacker!=&player||effect)std::abort();
 ++attacked;events.push_back("attack");order.push_back(victim->refID);
 if(victim->refID==knockOnAttack)victim->knocked=true;
 if(resetDuringAttack)Drivables::Repulsor::Reset();
 return R();}
#include "drivables/Repulsor.h"
#include "dynamics/RepulsorPolicy.h"
using namespace Drivables;
'''
tests=r'''
using namespace Drivables::Repulsor;
void Check(bool value,const char* name){if(!value){printf("FAIL %s\n",name);std::exit(1);}printf("PASS %s\n",name);}
Actor& Add(unsigned i,UInt32 id,float x,float y=0){Actor& a=actors[i];a.baseProcess=&a.process;a.refID=id;a.position={x,y,0};nodes[i].data=&a;nodes[i].next=manager.highActors.head;manager.highActors.head=&nodes[i];return a;}
void Clear(){for(auto& a:actors)a=Actor();for(auto& n:nodes)n={};manager.highActors.head=nullptr;events.clear();order.clear();attacked=0;rayCount=0;wallFrom=0;}
int main(){
 bike.refID=0x900; player.refID=0x14; Config cfg;
 Check(RepulsorPolicy::ForceAt(100,600,14)==14&&RepulsorPolicy::ForceAt(600,600,14)>5.5f&&RepulsorPolicy::ForceAt(600,600,14)<5.7f&&RepulsorPolicy::ForceAt(601,600,14)==0,"force is full in the core and eases to the rim");
 Check(RepulsorPolicy::FlashAt(0)==1&&RepulsorPolicy::FlashAt(.3f)>.49f&&RepulsorPolicy::FlashAt(.6f)==0&&RepulsorPolicy::FlashAt(NAN)==0,"flash envelope decays over its window");
 Check(RepulsorPolicy::Radius(NAN)==600&&RepulsorPolicy::Radius(99999)==3000&&RepulsorPolicy::Cooldown(-1)==0,"authored values clamp");
 Add(0,0x100,200); Add(1,0x101,-550,100); Add(2,0x102,700);
 Actor& mate=Add(3,0x103,150); mate.isTeammate=true;
 Actor& heavy=Add(4,0x104,120); TESActorBase base; base.baseData.flags=TESActorBaseData::kFlags_NoKnockdowns; heavy.baseForm=&base;
 Actor& dead=Add(5,0x105,130); dead.lifeState=1;
 Add(6,0x500,100); Add(8,0x502,100); Add(9,0x503,100);
 Actor& walled=Add(10,0x10A,300,300); wallFrom=0x10A;
 Actor& close=Add(11,0x10B,30);
 Actor& away=Add(12,0x10C,100); away.parentCell=&cellB;
 Actor& sitting=Add(13,0x10D,100); sitting.seated=true;
 Actor& fixed=Add(14,0x10E,100); TESActorBase anchored; anchored.baseData.flags=TESActorBaseData::kFlags_NotPushable; fixed.baseForm=&anchored;
 Check(Fire(&bike,&player,cfg),"a ready pulse fires");
 Check(attacked==3&&events.size()==6&&crashes==0,"three eligible actors are assaulted and shoved");
 bool paired=true; for(size_t i=0;i<events.size();i+=2) paired=paired&&!strcmp(events[i],"attack")&&!strcmp(events[i+1],"push")&&order[i]==order[i+1];
 Check(paired,"each assault lands before its shove");
 Check(actors[0].knocked&&actors[1].knocked&&close.knocked,"near, rim and point-blank actors go down");
 Check(!actors[2].knocked&&!mate.knocked&&!heavy.knocked&&!dead.knocked&&!walled.knocked&&!away.knocked&&!sitting.knocked&&!fixed.knocked,"out of range, companions, no-knockdown, dead, walled, other world, seated and unpushable are spared");
 Check(!actors[6].knocked&&!actors[8].knocked&&!actors[9].knocked,"vehicles, surrogates and ai drivers are spared");
 Check(actors[0].process.lastForce==140&&actors[1].process.lastForce<actors[0].process.lastForce,"falloff scales the engine push force");
 Check(actors[0].process.lastOrigin.x==0&&actors[0].process.lastOrigin.z==-RepulsorPolicy::kOriginDrop,"the shove comes from the hull, low enough to lift");
 Check(Flash(0x900)==1&&Flash(0x901)==0,"the firing bike flashes, others do not");
 tick+=300; Check(Flash(0x900)>.49f&&Flash(0x900)<.51f,"flash decays with time");
 Clear(); Add(0,0x100,200);
 tick+=1000; Check(!Fire(&bike,&player,cfg)&&attacked==0,"cooldown refuses a second pulse");
 tick+=3000; Check(Fire(&bike,&player,cfg)&&attacked==1,"the pulse rearms after the cooldown");
 Clear(); for(unsigned i=0;i<40;++i)Add(i,0x200+i,100+i);
 tick+=5000; Fire(&bike,&player,cfg);
 Check(attacked<=RepulsorPolicy::kMaxPushes&&rayCount<=RepulsorPolicy::kMaxRays,"victims and rays are capped");
 Clear(); Add(0,0x100,200); Add(1,0x101,250); resetDuringAttack=true;
 tick+=5000; Check(Fire(&bike,&player,cfg)&&attacked==1&&events.size()==1,"a reset inside the assault abandons the pulse");
 resetDuringAttack=false; Check(Flash(0x900)==0,"reset clears the flash");
 Clear(); Add(0,0x100,200); knockOnAttack=0x100;
 tick+=5000; Fire(&bike,&player,cfg); Check(attacked==1&&events.size()==1,"an actor ragdolled by its own reaction is not shoved twice");
 Clear(); crashes=0;
 Actor& wild=Add(0,0x600,200); TESActorBase horseBase; horseBase.baseData.flags=TESActorBaseData::kFlags_NoKnockdowns; wild.baseForm=&horseBase;
 Actor& mine=Add(1,0x601,220); mine.baseForm=&horseBase; mine.isTeammate=true; ownedHorse=0x601;
 Actor& ridden=Add(2,0x602,240); ridden.baseForm=&horseBase; riddenHorse=0x602;
 Actor& tied=Add(3,0x603,260); tied.baseForm=&horseBase; tetheredHorse=0x603;
 Actor& petted=Add(4,0x604,280); petted.baseForm=&horseBase; pettedHorse=0x604;
 Actor& stuck=Add(5,0x605,300); stuck.baseForm=&horseBase; crashRefused=0x605;
 tick+=5000; Fire(&bike,&player,cfg);
 Check(wild.knocked&&mine.knocked&&crashes==2,"free horses fall through the horse-fall registry despite no-knockdown");
 bool wildAssaulted=false,mineAssaulted=false; for(size_t i=0;i<events.size();++i) if(!strcmp(events[i],"attack")){wildAssaulted|=order[i]==0x600;mineAssaulted|=order[i]==0x601;}
 Check(wildAssaulted&&!mineAssaulted,"a wild horse is assaulted, the player's own horse is not");
 Check(!ridden.knocked&&!tied.knocked&&!petted.knocked,"ridden, tethered and petted horses are spared");
 Check(!stuck.knocked,"a horse the fall registry refuses is not shoved");
 return 0;
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'harness.cpp'
    cpp.write_text(fixture+body+tests)
    exe=Path(tmp)/'harness'
    subprocess.run(['g++','-std=c++17','-O1','-Wall','-Wno-unused-function','-Wno-unused-variable','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

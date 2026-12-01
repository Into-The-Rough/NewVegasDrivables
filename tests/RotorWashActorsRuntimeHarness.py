#!/usr/bin/env python3
"""run the production wash dispatch against actor/process and callback contracts."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/RotorWashActors.cpp").read_text()
body = source[source.index("namespace Drivables::RotorWashActors"):]
fixture = r'''
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include "dynamics/RotorWashActors.h"
using UInt32=uint32_t; using UInt8=uint8_t; using SInt32=int32_t;
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float X,float Y,float Z):x(X),y(Y),z(Z){} };
struct NiNode {};
struct BSBound { NiVector3 dimensions{20,20,20}; };
struct TESObjectCELL { void* worldSpace=nullptr; };
TESObjectCELL cell, elsewhere;
struct TESForm { UInt32 refID=0; bool actorForm=false; bool IsActor(){return actorForm;} bool GetIsReference(){return true;} };
struct TESObjectREFR: TESForm { NiVector3 position{20,0,0}; TESObjectCELL* parentCell=&cell; };
struct Actor;
unsigned pushes=0, rolls=0, hostileCalls=0, rays=0;
std::function<void()> callback;
struct BaseProcess {
 int processLevel=0; BSBound bounds;
 BSBound* GetBoundingBox(){return &bounds;}
 void PushActorAway(Actor*,float,float,float,float force){if(force<=0) std::abort();++pushes;}
};
struct Owner { float aggression=0; float GetActorValue(int){return aggression;} };
struct Actor:TESObjectREFR {
 enum {kLifeState_Alive};
 BaseProcess process; BaseProcess* baseProcess=&process;
 Owner avOwner; int lifeState=0; bool disabled=false,deleted=false,ghost=false,knocked=false,seated=false,combat=false,creature=false,vehicle=false,mount=false,surrogate=false,hostile=false;
 float scale=1;
 Actor(){actorForm=true;}
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 NiNode* GetRefNiNode(){static NiNode n;return &n;}
 bool GetIsGhost(){return ghost;} bool GetHasKnockedState(){return knocked;}
 int GetSitSleepState(){return seated;} bool IsInCombat(bool){return combat;}
 bool IsCreature(){return creature;} float GetScale(){return scale;}
 float AdjustPushForce(float force){return force;}
};
struct PlayerCharacter:Actor { static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;} };
struct Entry { Actor* data=nullptr; Entry* next=nullptr; };
struct List { Entry entries[300]; Entry* Head(){return entries;} };
struct ProcessManager { List highActors; static ProcessManager* Get(){static ProcessManager pm;return &pm;} };
struct InterfaceManager { int currentMode=1; static InterfaceManager* GetSingleton(){static InterfaceManager ui;return &ui;} };
bool console=false, menu=false, obstructed=false, queryComplete=true;
bool ConsoleIsOpen(){return console;}
constexpr int kAVCode_Aggression=0,LAYER_CAMERAPICK=37;
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
unsigned roll=0;
unsigned GetRandomUInt(unsigned bound){if(bound!=100)std::abort();++rolls;return roll;}
template<class R> R ThisCall(UInt32 address,Actor* actor,PlayerCharacter*,UInt8 a,SInt32*,UInt8 b){
 if(address!=0x8B06D0 || a || b) std::abort();
 ++hostileCalls; bool hostile=actor->hostile; if(callback) callback();return hostile;
}
namespace Drivables {
namespace ConfigMenu { bool IsOpen(){return menu;} }
bool IsRegisteredVehicleActor(TESObjectREFR* a){return ((Actor*)a)->vehicle;}
bool IsLivingMountActor(TESObjectREFR* a){return ((Actor*)a)->mount;}
bool IsCombatSurrogate(UInt32 id){return forms.count(id) && ((Actor*)forms[id])->surrogate;}
UInt32 VehicleFilterInfo(TESObjectREFR*,UInt32 layer){return layer;}
bool ProbeRay(float,float,float,float,float,float,UInt32,float* fraction,UInt32* hitID,void*,void*,void*,void*,bool,bool* complete){++rays;*complete=queryComplete;*fraction=obstructed?.4f:1;*hitID=0;return obstructed;}
void Log(const char*,...) {}
}
#include "drivables/RotorWashActors.h"
'''
tests = r'''
using namespace Drivables::RotorWashActors;
Field field;
TESObjectREFR hull;
Actor actor;
void Setup(){
 Reset();actor=Actor();actor.baseProcess=&actor.process;actor.refID=123;hull.refID=456;
 forms.clear();forms[123]=&actor;forms[456]=&hull;
 auto& list=ProcessManager::Get()->highActors;
 list.entries[0]={&actor,nullptr};
 field.hullID=456;field.surface={0,0,0};field.hub={0,0,500};field.strength=1;
 pushes=rolls=hostileCalls=rays=0;roll=0;callback={};obstructed=menu=console=false;queryComplete=true;
}
void Tick(){Update(&field,1,.25f);}
void Check(bool value,const char* name){if(!value){printf("FAIL %s\n",name);std::exit(1);}printf("PASS %s\n",name);}
int main(){
 Setup();Tick();Check(pushes==1,"calm NPC receives native push");
 for(int i=0;i<200;++i)Tick();Check(pushes==1 && rolls==1,"no rerolls or repeat knockdowns while continuously exposed");
 actor.position.x=1000;for(int i=0;i<8;++i)Tick();actor.position.x=20;Tick();Check(pushes==2,"new encounter after cooldown can react");
 Setup();actor.position.x=749;Tick();Check(pushes==1,"750-unit wash reaches beyond the old 300-unit circle");
 Setup();actor.position.x=751;Tick();Check(pushes==0,"wash remains bounded at 750 units");
 Setup();field.surface={162,367,0};field.hub={162,367,500};actor.position={0,0,0};Tick();
 Check(pushes==1,"aircraft centreline lies inside rotor wash");
 Setup();roll=99;for(int i=0;i<100;++i)Tick();Check(pushes==0 && rolls==1,"failed NPC chance remains failed throughout visit");
 Setup();actor.creature=true;roll=99;Tick();Check(pushes==1 && rolls==0,"small creature does not use NPC chance");
 Setup();actor.creature=true;actor.process.bounds.dimensions.z=100;Tick();Check(pushes==0,"large creatures excluded");
 Setup();actor.avOwner.aggression=1;Tick();Check(pushes==1 && hostileCalls==1,"friendly NPC with nonzero aggression receives native push");
 Setup();actor.avOwner.aggression=2;Tick();Check(pushes==1 && hostileCalls==1,"native hostility decides eligibility for higher aggression too");
 Setup();actor.avOwner.aggression=1;actor.hostile=true;Tick();Check(pushes==0 && rolls==0,"hostile NPC with nonzero aggression never rolls or receives push");
 Setup();actor.avOwner.aggression=1;actor.combat=true;Tick();Check(pushes==0 && rays==0,"friendly combatant with nonzero aggression is rejected before queries");
 Setup();actor.combat=true;Tick();Check(pushes==0,"combatants excluded");
 Setup();actor.hostile=true;Tick();Check(pushes==0,"faction hostility excluded even at zero aggression");
 Setup();actor.ghost=true;Tick();Check(pushes==0,"ghosts excluded");
 Setup();actor.knocked=true;Tick();Check(pushes==0,"recovering actors excluded");
 Setup();actor.seated=true;Tick();Check(pushes==0,"seated actors excluded");
 Setup();actor.vehicle=true;Tick();Check(pushes==0,"vehicle actors excluded");
 Setup();actor.mount=true;Tick();Check(pushes==0,"living mounts excluded");
 Setup();actor.surrogate=true;Tick();Check(pushes==0,"combat surrogates excluded");
 Setup();actor.lifeState=1;Tick();Check(pushes==0,"dead or restrained actors excluded");
 Setup();actor.process.processLevel=1;Tick();Check(pushes==0,"only loaded high-process actors dispatched");
 Setup();actor.parentCell=&elsewhere;Tick();Check(pushes==0,"unrelated cells excluded");
 Setup();obstructed=true;Tick();Check(pushes==0,"solid obstruction blocks wash");
 Setup();queryComplete=false;Tick();Check(pushes==0,"failed collision query cannot push an actor");
 Setup();obstructed=true;Tick();Check(rolls==0,"blocked actor has not spent a chance");
 obstructed=false;Tick();Check(pushes==1 && rolls==1,"clear line of sight can retry during the same visit");
 Setup();queryComplete=false;Tick();queryComplete=true;Tick();Check(pushes==1,"failed query retries without consuming the encounter");
 Setup();actor.combat=true;Tick();actor.combat=false;Tick();Check(pushes==1,"a combat rejection does not consume a later peaceful opportunity");
 Setup();actor.avOwner.aggression=1;actor.hostile=true;Tick();actor.hostile=false;Tick();
 Check(pushes==1 && rolls==1,"native hostility rejection does not consume a later friendly opportunity");
 Setup();actor.position.z=-200;Tick();Check(pushes==0,"actors below a roof are excluded");
 Setup();field.hub.z=1200;Tick();Check(pushes==0,"high-altitude dust never knocks actors down");
 Setup();field.strength=.4f;Tick();Check(pushes==0,"weak spooling wash is harmless");
 Setup();callback=[](){Reset();};Tick();Check(pushes==0,"world reset during hostility callback aborts dispatch");
 Setup();callback=[](){forms.erase(123);};Tick();Check(pushes==0,"deleted actor is resolved again after callback");
 Setup();callback=[](){actor.combat=true;};Tick();Check(pushes==0,"combat beginning during callback is respected");
 Setup();callback=[](){actor.position.x=10000;};Tick();Check(pushes==0,"teleport during callback invalidates wash");
 Setup();callback=[](){actor.parentCell=&elsewhere;};Tick();Check(pushes==0,"cell change during callback invalidates wash");
 Setup();callback=[](){Tick();};Tick();Check(pushes==1 && hostileCalls==1,"recursive callback cannot enter wash update");
 Setup();console=true;Tick();Check(pushes==0,"console pauses reactions");
 Setup();menu=true;Tick();Check(pushes==0,"configuration menu pauses reactions");
 Setup();for(int i=0;i<2;++i)Update(&field,1,.1f);Check(pushes==0,"actor scan is cadence limited");
 Setup();
 Actor crowd[12];auto& list=ProcessManager::Get()->highActors;
 for(unsigned i=0;i<12;++i){crowd[i].refID=1000+i;forms[1000+i]=&crowd[i];list.entries[i]={&crowd[i],i<11?&list.entries[i+1]:nullptr};}
 Tick();Check(pushes==2,"two native pushes maximum per scan");
 Tick();Tick();Tick();Tick();Tick();Check(pushes==12 && rolls==12,"budget deferral preserves every actor's opportunity");
 Setup();
 for(unsigned i=0;i<12;++i){crowd[i]=Actor();crowd[i].baseProcess=&crowd[i].process;crowd[i].refID=1000+i;forms[1000+i]=&crowd[i];list.entries[i]={&crowd[i],i<11?&list.entries[i+1]:nullptr};}
 obstructed=true;Tick();Check(rays==8 && rolls==0,"obstruction queries have a fixed budget without consuming encounters");
 obstructed=false;for(unsigned i=0;i<6;++i)Tick();Check(pushes==12,"rotating scan reaches actors deferred behind blocked candidates");
 return 0;
}
'''
with TemporaryDirectory(prefix="rotor-wash-contract-") as temp:
    cpp=Path(temp)/"test.cpp"
    exe=Path(temp)/"test"
    cpp.write_text(fixture+body+tests)
    subprocess.run(["g++","-std=c++17","-O2","-I",str(ROOT),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

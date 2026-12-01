"""Exercise production blast accounting with native hit/LOS/event boundaries stubbed."""
import subprocess
from CycleQueueHarness import extract, root

src=(root/'drivables/RaceDynamite.cpp').read_text()
apply=extract(src,'void ApplyExplosion(').replace(
    '*(UInt8*)kExplosionHitCall!=0xE8 || kExplosionHitCall+5+*(SInt32*)(kExplosionHitCall+1)!=(UInt32)HitHook',
    '!hookIntact')
fixture=r'''
#include "dynamics/RaceDynamite.h"
#include <cassert>
#include <cstdio>
#include <type_traits>
#include <cstdint>
#define __fastcall
#define __thiscall
using UInt32=unsigned;using UInt8=unsigned char;using namespace RaceDynamite;
struct TESForm{unsigned refID=0;};
struct TESObjectREFR:TESForm{
 TESForm* baseForm=nullptr;Point position;virtual bool IsActor(){return false;}virtual bool IsExplosion(){return false;}
};
struct Actor:TESObjectREFR{bool dead=false;float health=100;bool IsActor(){return true;}bool GetDead(){return dead;}};
struct Explosion:TESObjectREFR{float radius=750;TESObjectREFR* sourceRef=nullptr;bool IsExplosion(){return true;}};
struct ActorHitData{enum{kFlag_IsExplosionHit=0x2000};Actor* source=nullptr;Actor* target=nullptr;Explosion* explosion=nullptr;float healthDmg=0;unsigned flags=0;};
using HitFn=void(*)(Actor*,ActorHitData*,UInt8);
Actor actors[3],surrogate;Explosion blast;TESForm base;
unsigned hitCalls[4]{},impulses=0,supplements=0;
bool hookIntact=true,blocked=false,resetInOriginal=false,resetInHit=false,validExplosion=true,protectSelf=false;
unsigned s_generation=1,s_count=2,s_explosion=100,s_mainThreadId=1;
bool s_active=true,s_hookReady=true;
Rider s_riders[kRacers];
unsigned GetCurrentThreadId(){return 1;}
TESObjectREFR* Ref(unsigned id){
 if(id==blast.refID)return validExplosion?&blast:nullptr;
 for(auto& a:actors)if(a.refID==id)return &a;
 return nullptr;
}
bool IsCombatSurrogate(unsigned id){return id==surrogate.refID;}
bool Blocked(Explosion*,const Rider& r){return blocked && r.actor==actors[1].refID;}
template<class...A>void Log(const char*,A...){}
void NativeHit(Actor* a,ActorHitData* hit,UInt8){
 unsigned index=a==&surrogate?3:unsigned(a-actors);++hitCalls[index];
 if(!protectSelf || a!=hit->source)a->health-=hit->healthDmg;
 if(resetInHit)++s_generation;
}
struct Detour{std::uintptr_t GetOverwrittenAddr(){return (std::uintptr_t)NativeHit;}}s_hit;
namespace Racing{void DynamiteBlast(unsigned,unsigned,Point,float){++impulses;}}
template<class T>T ThisCall(unsigned address,Explosion*){assert(address==0x9B0F80);return 75;}
template<class T>void ThisCall(unsigned address,ActorHitData* hit){assert(address==0x9B4D90);*hit={};}
template<class T>T CdeclCall(unsigned address,float radius,float distance){assert(address==0x647920);return 1-distance*distance/(radius*radius);}
template<class T>void CdeclCall(unsigned address,ActorHitData* hit,Actor* source,Actor* target,Explosion* explosion,float damage){
 assert(address==0x9B5770);*hit={source,target,explosion,damage,ActorHitData::kFlag_IsExplosionHit};++supplements;
}
'''+extract(src,'struct BlastContext {')+r''';
thread_local BlastContext* s_blast=nullptr;
'''+extract(src,'static void __fastcall HitHook(')+apply+r'''
void Original(Explosion* e){
 ActorHitData hit{&actors[0],&actors[0],e,75,ActorHitData::kFlag_IsExplosionHit};
 HitHook(&actors[0],nullptr,&hit,0);hit.target=&surrogate;HitHook(&surrogate,nullptr,&hit,0);
 if(resetInOriginal)++s_generation;
}
void clear(){
 for(unsigned i=0;i<3;++i){actors[i].refID=10+i;actors[i].health=100;actors[i].dead=false;hitCalls[i]=0;}
 surrogate.refID=999;surrogate.health=100;hitCalls[3]=0;
 base.refID=s_explosion;blast.refID=200;blast.baseForm=&base;blast.position={0,0,70};blast.sourceRef=&actors[0];
 for(unsigned i=0;i<s_count;++i){s_riders[i]={};s_riders[i].eligible=true;s_riders[i].actor=actors[i].refID;s_riders[i].car.id=50+i;s_riders[i].car.p={0,0,0};}
 impulses=supplements=0;blocked=resetInOriginal=resetInHit=protectSelf=false;validExplosion=hookIntact=true;s_blast=nullptr;
}
int main(){
 clear();ApplyExplosion(&blast,Original);
 assert(hitCalls[0]==1 && hitCalls[1]==1 && supplements==1 && impulses==2 && surrogate.health==100 && !s_blast);
 clear();blocked=true;ApplyExplosion(&blast,Original);assert(hitCalls[0]==1 && !hitCalls[1] && impulses==1);
 clear();s_riders[1].eligible=false;ApplyExplosion(&blast,Original);assert(!hitCalls[1]);
 clear();resetInOriginal=true;ApplyExplosion(&blast,Original);assert(!supplements && !impulses && !s_blast);
 clear();resetInHit=true;ApplyExplosion(&blast,Original);assert(!supplements && !impulses && !s_blast);
 clear();hookIntact=false;ApplyExplosion(&blast,Original);assert(!supplements && !impulses && surrogate.health==25);
 clear();protectSelf=true;ApplyExplosion(&blast,Original);assert(actors[0].health==100 && hitCalls[0]==1 && actors[1].health==25);
 clear();BlastContext outside;outside.explosion=900;s_blast=&outside;ApplyExplosion(&blast,Original);assert(s_blast==&outside && !outside.count);s_blast=nullptr;
 puts("production blasts: native-hit dedupe, missing mounted rider, wall, recovery, surrogate hull dedupe, callback reset, nested context and captured no-self-damage handler passed");
}
'''
out=root/'build/cycle_dynamite_20260916';cpp=out/'blast.cpp';exe=out/'blast'
cpp.write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)

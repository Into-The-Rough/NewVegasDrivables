"""Exercise production ray continuation against native pick ownership contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
module = (ROOT / 'drivables/SceneQueries.cpp').read_text()
start = module.index('\tconstexpr int kRayPasses =')
production = module[start:module.index('\n\tbool ProbeWaterHeight(', start)]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#define __thiscall
using UInt8=uint8_t;using UInt32=uint32_t;using SInt32=int32_t;
struct NiVector3 {float x,y,z;NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}};
struct TESForm {};
struct TESObjectCELL {};
struct TESObjectREFR {UInt32 refID=0;virtual bool IsActor(){return false;}};
struct NPC:TESObjectREFR {bool IsActor()override{return true;}};
struct Creature:TESObjectREFR {bool IsActor()override{return true;}};
struct hkCdBody {TESObjectREFR* owner=nullptr;TESObjectREFR* GetParentRef(){return owner;}};
struct alignas(16) Body {UInt8 prefix[16]{};hkCdBody collidable;};
struct bhkPickData {NiVector3 normal;float fraction=1;SInt32 shapeKeys[8];hkCdBody* rootCollidable=nullptr;bool budgetExceeded=false;};
#include "drivables/SceneQueries.h"
struct TES {static TES* GetSingleton(){static TES tes;return &tes;}};
struct Hit {Body* body;TESObjectREFR* node=nullptr;float fraction=.2f;bool budget=false;};
static std::vector<Hit> hits;
static unsigned calls=0;
void Ctor(bhkPickData* pick){*pick={};}
void SetPoint(bhkPickData*,NiVector3*){}
void Filter(bhkPickData*,UInt32){}
UInt8* Cast(UInt8*,bhkPickData* pick){
 unsigned i=calls++;
 if(i>=hits.size())return nullptr;
 const auto& hit=hits[i];pick->budgetExceeded=hit.budget;pick->fraction=hit.fraction;
 pick->rootCollidable=hit.body?&hit.body->collidable:nullptr;pick->normal={0,-1,0};
 return reinterpret_cast<UInt8*>(hit.node);
}
const auto kAddr_PickDataCtor=reinterpret_cast<uintptr_t>(&Ctor);
const auto kAddr_PickSetFrom=reinterpret_cast<uintptr_t>(&SetPoint);
const auto kAddr_PickSetTo=reinterpret_cast<uintptr_t>(&SetPoint);
const auto kAddr_PickSetFilter=reinterpret_cast<uintptr_t>(&Filter);
const auto kAddr_TESCastPick=reinterpret_cast<uintptr_t>(&Cast);
template<class R> R CdeclCall(uintptr_t address,UInt8* node){assert(address==0x56F930);return reinterpret_cast<R>(node);}
TESObjectREFR* HkWorldObjGetParentRef(UInt8* body){return reinterpret_cast<Body*>(body)->collidable.owner;}
TESObjectREFR* SceneNodeGetParentRef(UInt8* node){return reinterpret_cast<TESObjectREFR*>(node);}
bool StruckFaceSupports(hkCdBody*,const NiVector3&,float,float,float,float,float,float){return false;}
int PickMaterialFromResult(UInt8*,hkCdBody*,SInt32*,float,float,float,bool*,UInt32*){return 0;}
namespace Drivables::SceneQueries {
GroundQueryStats s_groundQueryStats;
bool PickSupportRay(UInt8*,const Context&,const RayRequest&,bhkPickData&){assert(false);return false;}
'''
tests = r'''
}
int main(){
 using namespace Drivables::SceneQueries;
 NPC npc;Creature creature;TESObjectREFR scenery;
 npc.refID=100;creature.refID=200;scenery.refID=300;
 Body person{},animal{},wall{},unowned{};
 person.collidable.owner=&npc;animal.collidable.owner=&creature;wall.collidable.owner=&scenery;
 float fraction=1;bool complete=false;UInt32 owner=999,actor=999;
 auto query=[&](bool ignoreActors=true,UInt32 ignoreA=0,UInt32 ignoreB=0){
  calls=0;owner=actor=999;complete=false;
  return ProbeRay({},{{0,0,0},{0,1000,0},37,true,ignoreA,ignoreB,ignoreActors},
   {&fraction,&actor,nullptr,nullptr,nullptr,nullptr,&complete,nullptr,&owner});
 };
 for(Body* body:{&person,&animal}){
  hits={{body}};
  assert(!query()&&complete&&owner==0&&actor==0&&calls==2);
  assert(query(false)&&complete&&owner==body->collidable.owner->refID&&actor==owner&&calls==1);
  hits={{body},{&wall,nullptr,.5f}};
  assert(query()&&complete&&owner==300&&actor==0&&calls==2);
  assert(std::fabs(fraction-.605f)<.00001f);
 }
 hits={{&person},{&animal},{&wall}};
 assert(query()&&complete&&owner==300&&calls==3);
 hits={{&unowned,&creature},{&wall}};
 assert(query()&&complete&&owner==300&&calls==2);
 hits={{&unowned,&scenery}};
 assert(query()&&complete&&owner==300&&calls==1);
 hits={{&wall}};
 assert(query()&&complete&&owner==300&&calls==1);
 hits={{&unowned}};
 assert(query()&&complete&&owner==0&&calls==1);
 hits={{&person},{&animal},{&wall}};
 assert(query(false,100,200)&&complete&&owner==300&&calls==3);
 hits={{&person},{nullptr,nullptr,.2f,true}};
 assert(!query()&&!complete&&owner==0&&calls==2);
 hits.assign(20,{&person});
 assert(!query()&&!complete&&calls==8&&owner==0);
 hits={{&person,nullptr,.99f}};
 assert(!query()&&complete&&calls==1&&owner==0);
 hits.clear();
 assert(!query()&&complete&&owner==0&&calls==1);
 puts("actor probes: NPCs, creatures, scenery behind actors, node fallback, default callers, self-skip and bounded failure passed");
}
'''
with TemporaryDirectory(prefix='horse-actor-probes-') as directory:
    source, binary = Path(directory) / 'probe.cpp', Path(directory) / 'probe'
    source.write_text(fixture + production + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

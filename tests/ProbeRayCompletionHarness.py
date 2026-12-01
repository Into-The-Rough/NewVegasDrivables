#!/usr/bin/env python3
"""check native pick completion and recursive self-skip propagation in production ProbeRay."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from HookIntegrityHarness import block
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'Drivables.cpp').read_text()
start=source.index('\tbool ProbeRay(float x0')
adapter=block(source,'\tbool ProbeRay(float x0')
module=(ROOT/'drivables/SceneQueries.cpp').read_text()
start=module.index('\tconstexpr int kRayPasses')
body=module[start:module.index('\n\tbool ProbeWaterHeight(',start)]
header=(ROOT/'drivables/SceneQueries.h').read_text()
start=header.index('\tstruct Context')
context=header[start:header.index('\n\tstruct GroundRequest',start)]
start=header.index('\tstruct RayRequest')
records=header[start:header.index('\n\tbool ProbeGroundSelected',start)]
fixture=r'''
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cassert>
#include <cmath>
#define __thiscall
using UInt8=uint8_t;using UInt32=uint32_t;using SInt32=int32_t;
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm{};
struct TESObjectREFR{UInt32 refID=0;bool IsActor(){return true;}};
struct hkCdBody{TESObjectREFR* GetParentRef(){return nullptr;}};
template<class R,class... A> R CdeclCall(uintptr_t,A...){return R();}
struct bhkPickData{NiVector3 normal;float fraction;SInt32 shapeKeys[8];hkCdBody* rootCollidable;bool budgetExceeded;};
unsigned calls=0;int scenario=0;
struct {unsigned budget=0;}s_groundQueryStats;
UInt8 world,storage[128];UInt8* tes=&world;UInt8* s_hkBody=nullptr;
struct TES{static TES* GetSingleton(){return (TES*)tes;}};
void Ctor(bhkPickData* p){*p={};}
void SetPoint(bhkPickData*,NiVector3*){}
void Filter(bhkPickData*,UInt32){}
UInt8* Cast(UInt8*,bhkPickData* p){
 ++calls;p->fraction=scenario==4?.99f:.5f;p->normal={0,0,1};
 if(scenario==0)return nullptr;
 if(scenario==1||(scenario==3&&calls==2)){p->budgetExceeded=true;return nullptr;}
 p->rootCollidable=(hkCdBody*)(storage+16);
 if(s_hkBody&&calls==2)p->rootCollidable=(hkCdBody*)(storage+80);
 return nullptr;
}
uintptr_t kAddr_PickDataCtor=(uintptr_t)&Ctor,kAddr_PickSetFrom=(uintptr_t)&SetPoint,kAddr_PickSetTo=(uintptr_t)&SetPoint,kAddr_PickSetFilter=(uintptr_t)&Filter,kAddr_TESCastPick=(uintptr_t)&Cast;
bool StruckFaceSupports(hkCdBody*,const NiVector3&,float,float,float,float,float,float){return false;}
namespace LooseBodies{bool SeeThrough(UInt8*,TESObjectREFR*){return false;}}
TESObjectREFR* HkWorldObjGetParentRef(UInt8*){return nullptr;}
TESObjectREFR* SceneNodeGetParentRef(UInt8*){return nullptr;}
int PickMaterialFromResult(UInt8*,hkCdBody*,SInt32*,float,float,float,bool* =nullptr,UInt32* =nullptr){return 0;}
'''
tests=r'''
int main(){
 float fraction=1;bool complete=true;
 auto query=[&](){calls=0;return ProbeRay(0,0,0,100,0,0,37,&fraction,nullptr,nullptr,nullptr,nullptr,nullptr,true,&complete,nullptr);};
 scenario=0;assert(!query()&&complete);
 puts("PASS completed native miss is distinct from failure");
 scenario=1;assert(!query()&&!complete&&s_groundQueryStats.budget==1);
 puts("PASS native budget exhaustion is incomplete");
 scenario=2;assert(query()&&complete&&fraction==.5f);
 puts("PASS completed hit preserves native fraction");
 tes=nullptr;assert(!query()&&!complete);tes=&world;
 puts("PASS unavailable world is incomplete");
 s_hkBody=storage;assert(query()&&complete&&calls==2&&fraction>.74f&&fraction<.76f);
 puts("PASS recursive self-skip composes the hit fraction");
 scenario=3;assert(!query()&&!complete&&calls==2);
 puts("PASS recursive query failure propagates to the caller");
 scenario=4;assert(!query()&&complete&&calls==1);
 puts("PASS a skipped body at the ray's end is a completed miss");
 s_hkBody=nullptr;scenario=0;
 assert(!ProbeRay(0,0,0,100,0,0,37,&fraction,nullptr,nullptr,nullptr,nullptr,nullptr,true,nullptr,nullptr));
 puts("PASS existing callers can omit completion storage");
}
'''
with TemporaryDirectory(prefix='pick-completion-contract-') as temp:
    cpp=Path(temp)/'test.cpp';exe=Path(temp)/'test'
    support_stub = 'bool PickSupportRay(UInt8*,const Context&,const RayRequest&,bhkPickData&){assert(false);return false;}\n'
    cpp.write_text(fixture+'namespace SceneQueries {\n'+context+records+support_stub+body+'\n}\n'+adapter+tests)
    subprocess.run(['g++','-std=c++17','-O2',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

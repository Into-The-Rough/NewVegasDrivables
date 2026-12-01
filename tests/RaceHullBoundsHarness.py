"""Exercise the production native-bounds adapter with a recording getAabb virtual."""
from pathlib import Path
import subprocess
from CycleQueueHarness import extract, root

source=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "dynamics/FlightShellTypes.h"
using UInt8=unsigned char;
using UInt32=std::uintptr_t;
using SInt32=std::int32_t;
#define __thiscall
#define _finite std::isfinite
struct TESObjectREFR {};
struct NiAVObject {};
struct hkpRigidBody {
 char prefix[16]{};void* shape=nullptr;
 struct {struct {alignas(16) float transform[16]{};} motionState;} motion;
} body;
unsigned calls=0,threadID=7;
bool bodyPresent=true;
float captured[16]{};
void getAabb(void*,const float* transform,float tolerance,float* bounds){
 assert(tolerance==0);++calls;memcpy(captured,transform,sizeof(captured));
 bounds[0]=-10;bounds[1]=-6;bounds[2]=1;bounds[4]=10;bounds[5]=6;bounds[6]=10;
}
unsigned GetCurrentThreadId(){return threadID;}
namespace Drivables {
UInt8* HkResolveBody(TESObjectREFR*,UInt8**,NiAVObject**){return bodyPresent?(UInt8*)&body:nullptr;}
}
namespace FlightQuery {
constexpr unsigned kCapExactCast=1;
constexpr UInt32 kVtbl_hkpListShape=0;
unsigned s_caps=1,s_mainThreadId=7;
'''+extract((root/'drivables/FlightQuery.cpp').read_text(),'bool ReadShapeAabb(').replace('int listChild)', 'int listChild=-1)')+r'''
}
int main(){
 std::uintptr_t vtable[8]{};vtable[7]=(std::uintptr_t)&getAabb;
 auto* shape=vtable;body.shape=&shape;
 const float pose[16]={0,0,1,0,1,0,0,0,0,1,0,0,100,200,300,0};
 memcpy(body.motion.motionState.transform,pose,sizeof(pose));
 TESObjectREFR ref;FlightShell::Vec3 lo,hi;
 assert(FlightQuery::ReadShapeAabb(&ref,lo,hi,false));
 for(unsigned i=0;i<16;++i)assert(captured[i]==(i==0||i==5||i==10?1.f:0.f));
 assert(FlightQuery::ReadShapeAabb(&ref,lo,hi,true));
 assert(memcmp(captured,pose,sizeof(pose))==0 && calls==2);
 constexpr float unit=static_cast<float>(69.99125671386719/10.0);
 assert(FlightShell::kGameUnitsPerHavokPos==unit);
 assert(lo.x==-10*unit && lo.y==-6*unit && lo.z==unit && hi.x==10*unit && hi.y==6*unit && hi.z==10*unit);
 threadID=9;assert(!FlightQuery::ReadShapeAabb(&ref,lo,hi,true));threadID=7;
 bodyPresent=false;assert(!FlightQuery::ReadShapeAabb(&ref,lo,hi,true));bodyPresent=true;
 FlightQuery::s_caps=0;assert(!FlightQuery::ReadShapeAabb(&ref,lo,hi,true));FlightQuery::s_caps=1;
 body.motion.motionState.transform[0]=NAN;assert(!FlightQuery::ReadShapeAabb(&ref,lo,hi,true));
 assert(calls==2);
 puts("PASS native getAabb slot, live full transform, original local mode, unit conversion and failure gates");
}
'''
out=root/'build/cycle_crashes_20260915';out.mkdir(parents=True,exist_ok=True)
cpp=out/'bounds.cpp';exe=out/'bounds';cpp.write_text(source)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)

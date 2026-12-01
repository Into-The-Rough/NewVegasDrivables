"""Exercise the production arrival adapter and collector against native call contracts."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def block(text, marker):
    start = text.index(marker)
    brace = text.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


query = (root / 'drivables/HopperArrivalQuery.cpp').read_text()
collector = (root / 'drivables/FlightQuery.cpp').read_text()
header = (root / 'drivables/FlightQuery.h').read_text()
code = r'''
#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "dynamics/FlightShellTypes.h"
#include "dynamics/LooseBody.h"
#include "dynamics/LandingFootprint.h"
using UInt8=uint8_t;using SInt8=int8_t;using UInt16=uint16_t;using UInt32=uint32_t;
#define _finite std::isfinite
struct NiVector3 {float x=0,y=0,z=0;};
struct hkMatrix3x4;
struct Cell {
 void* worldSpace=this;bool interior=false,attached=true;
 bool IsInterior(){return interior;}bool IsAttached(){return attached;}
} cell;
struct TESObjectREFR {
 UInt32 refID=0;TESObjectREFR* baseForm=nullptr;Cell* parentCell=&cell;bool actor=false;
 bool IsActor(){return actor;}
} obstacle;
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* playerPtr=&player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerPtr;}
struct OSGlobals {UInt32 mainThreadID=7;static OSGlobals* GetSingleton();} os;
OSGlobals* OSGlobals::GetSingleton(){return &os;}
struct TES {void* currentInterior=nullptr;static TES* GetSingleton();} tes;
TES* TES::GetSingleton(){return &tes;}
unsigned threadID=7,boxCalls=0,collidableCalls=0,castCalls=0,identityScans=0;
unsigned GetCurrentThreadId(){return threadID;}
struct hkpWorld {unsigned criticalOperationsLockCount=0;} firstWorld,secondWorld;
struct bhkWorldM {hkpWorld* refObject=&firstWorld;static bhkWorldM* GetSingleton();} wrapper;
bhkWorldM* bhkWorldM::GetSingleton(){return &wrapper;}
struct hkpBoxShape {UInt32 vtable=0;UInt16 sizeAndFlags=1,refCount=0;char tail[40]{};};
static_assert(sizeof(hkpBoxShape)==0x30);
struct hkpMotion {enum {kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};};
constexpr unsigned LAYER_CHARCONTROLLER=30,LAYER_DEADBIP=29,LAYER_DOORDETECTION=34;
TESObjectREFR* currentRef=nullptr;
namespace Drivables {
 constexpr unsigned kFunc_CdBodyRoot=0x624020;
 TESObjectREFR* HkWorldObjGetParentRef(UInt8*){return currentRef;}
 namespace SeatOccupancy {bool IsSeatedOccupant(unsigned){++identityScans;return true;}}
 bool IsRegisteredVehicleActor(TESObjectREFR*){++identityScans;return true;}
 namespace OneBody {bool IsHull(unsigned){++identityScans;return true;}}
 namespace TyreContactPartners {bool Ignores(const void*,const void*,const void*){return false;}}
 namespace RaceActorCollision {bool Ignores(unsigned,TESObjectREFR*){return false;}}
}
bool IsParkedHullRefID(unsigned){++identityScans;return true;}
template<class T>T ThisCall(unsigned address,void* p){assert(address==0x624020);return static_cast<T>(p);}
bool AnomalyWindow(){return false;}
void Log(const char*,...){}
namespace FlightQuery {
unsigned caps=7;
unsigned Capabilities(){return caps;}
const void* s_collectorVtbl[3]{};
'''
for marker in ['\tenum Capability', '\tstruct Params', '\tstruct HkCdPointView',
               '\tstruct alignas(16) HkLinearCastInput', '\tstruct FixedCollector']:
    code += block(header, marker) + ';\n'
code += block(collector, '\tvoid FixedCollector::Prepare') + '\n'
code += block(collector, '\tvoid FixedCollector::Classify') + '\n}\n'
code += r'''
float expectedWidth=36,expectedHeight=200;
NiVector3 expectedGround{100,200,300};
hkpWorld* expectedWorld=&firstWorld;
enum Contact {None,Wall,StartWall,Npc,Creature,Player,Hopper,OtherHopper,Clutter,Unknown,BadNormal,BadFraction};
Contact contact=None;
template<class T>void ThisCall(unsigned address,hkpBoxShape* box,float* half,float radius){
 assert(address==0xC9DDB0 && radius==LandingFootprint::kProbeRadiusHk);
 assert(reinterpret_cast<uintptr_t>(box)%16==0 && reinterpret_cast<uintptr_t>(half)%16==0);
 constexpr float units=FlightShell::kGameUnitsPerHavokPos;
 assert(fabsf(half[0]*units-expectedWidth)<.001f && half[0]==half[1]);
 assert(fabsf(half[2]*units-(expectedHeight-4)*.5f)<.001f);
 ++boxCalls;box->sizeAndFlags=0xFFFF;
}
template<class T>void ThisCall(unsigned address,UInt8* collidable,hkpBoxShape* box,float* transform,char type){
 assert(address==0xCD2D80 && box->sizeAndFlags==0 && type==0);
 assert(reinterpret_cast<uintptr_t>(collidable)%16==0 && reinterpret_cast<uintptr_t>(transform)%16==0);
 for(unsigned i=0;i<12;++i)assert(transform[i]==((i==0||i==5||i==10)?1.f:0.f));
 constexpr float units=FlightShell::kGameUnitsPerHavokPos;
 assert(fabsf(transform[12]*units-expectedGround.x)<.001f);
 assert(fabsf(transform[13]*units-expectedGround.y)<.001f);
 assert(fabsf(transform[14]*units-(expectedGround.z+(expectedHeight+4)*.5f))<.001f);
 memset(collidable,0,0x50);++collidableCalls;
}
template<class T>void ThisCall(unsigned address,hkpWorld* world,UInt8* collidable,
 FlightQuery::HkLinearCastInput* input,FlightQuery::FixedCollector* cast,FlightQuery::FixedCollector* start){
 using namespace FlightQuery;
 assert(address==0xC92430 && world==expectedWorld && cast && start);
 assert(*(UInt32*)(collidable+0x1C)==0 && input->maxExtraPenetration==FLT_EPSILON && input->startPointTolerance==.01f);
 constexpr float units=FlightShell::kGameUnitsPerHavokPos;
 assert(fabsf(input->to[2]*units-(expectedGround.z+(expectedHeight+4)*.5f+1))<.001f);
 assert(cast->params->strictRecovery && !cast->params->allowActorImpact);
 assert(cast->params->excludeRefID[0]==0x14 && cast->params->excludeRefID[1]==0x2C000CAD);
 assert(cast->selfCollidable==collidable && start->selfCollidable==collidable);
 assert(!cast->startTrack && start->startTrack && cast->sourceGroup==0 && start->sourceGroup==0);
 ++castCalls;
 if(contact==None)return;
 alignas(16) UInt8 body[512]{};auto* other=body+16;
 *(SInt8*)(other+0x10)=-16;other[0x18]=1;body[0xE8]=hkpMotion::kMotionType_FixedRigid;
 *(UInt32*)(other+0x1C)=0x12340001;
 obstacle.refID=0x123;obstacle.actor=false;currentRef=&obstacle;
 HkCdPointView point{};point.cdBodyA=collidable;point.cdBodyB=other;point.normal[0]=-1;
 point.fraction=.25f;
 if(contact==Npc||contact==Creature||contact==OtherHopper)obstacle.actor=true;
 if(contact==Npc){other[0x18]=2;*(UInt32*)(other+0x1C)=0x12340000|LAYER_CHARCONTROLLER;}
 if(contact==Player)obstacle.refID=0x14;
 if(contact==Hopper)obstacle.refID=0x2C000CAD;
 if(contact==Clutter)body[0xE8]=1;
 if(contact==Unknown)point.cdBodyB=nullptr;
 if(contact==BadNormal)point.normal[0]=NAN;
 if(contact==BadFraction)point.fraction=2;
 if(contact==StartWall||contact==Npc||contact==Creature||contact==Clutter){point.fraction=-.1f;start->Classify(point);}
 else cast->Classify(point);
}
namespace Drivables::HopperArrivalQuery {
'''
code += block(query, '\tbool Clear(') + '\n}\n'
code += r'''
int main(){
 using Drivables::HopperArrivalQuery::Clear;
 constexpr unsigned hopper=0x2C000CAD;player.refID=0x14;
 auto clear=[&](){return Clear(expectedGround,expectedWidth,expectedHeight,hopper);};
 assert(clear());
 for(auto c:{Wall,StartWall,Npc,Creature,OtherHopper,Clutter,Unknown,BadNormal,BadFraction}){contact=c;assert(!clear());}
 for(auto c:{None,Player,Hopper}){contact=c;assert(clear());}
 assert(identityScans==0);
 expectedWorld=&secondWorld;wrapper.refObject=&secondWorld;assert(clear());
 expectedWidth=36;assert(Clear(expectedGround,10,expectedHeight,hopper));
 expectedWidth=80;expectedHeight=320;assert(clear());
 unsigned calls=castCalls;
 for(unsigned cap:{0u,1u,2u,4u,5u}){FlightQuery::caps=cap;assert(!clear());}
 FlightQuery::caps=7;
 threadID=8;assert(!clear());threadID=7;
 playerPtr=nullptr;assert(!clear());playerPtr=&player;
 player.parentCell=nullptr;assert(!clear());player.parentCell=&cell;
 cell.interior=true;assert(!clear());cell.interior=false;
 tes.currentInterior=&cell;assert(!clear());tes.currentInterior=nullptr;
 cell.attached=false;assert(!clear());cell.attached=true;
 cell.worldSpace=nullptr;assert(!clear());cell.worldSpace=&cell;
 wrapper.refObject=nullptr;assert(!clear());wrapper.refObject=&secondWorld;
 secondWorld.criticalOperationsLockCount=1;assert(!clear());secondWorld.criticalOperationsLockCount=0;
 assert(!Clear(expectedGround,80,320,0));
 for(float bad:{-1.f,0.f,NAN,INFINITY,1025.f})assert(!Clear(expectedGround,bad,320,hopper));
 for(float bad:{-1.f,0.f,4.f,NAN,INFINITY,2049.f})assert(!Clear(expectedGround,80,bad,hopper));
 for(auto bad:{NiVector3{NAN,0,0},NiVector3{0,INFINITY,0},NiVector3{0,0,NAN}})assert(!Clear(bad,80,320,hopper));
 assert(castCalls==calls && boxCalls==calls && collidableCalls==calls);
 puts("PASS native box bounds/units/alignment, zero-group filter, synchronous start+cast collectors and fresh destination world");
 puts("PASS walls, actors, vehicles, clutter and malformed/unknown contacts fail closed; only player and Hopper excluded");
 puts("PASS capability, main-thread, exterior loading, critical-operation, finite-input and no-global-scan guards");
}
'''
with tempfile.TemporaryDirectory(prefix='hopper-arrival-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(code)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', '-I', str(root), *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

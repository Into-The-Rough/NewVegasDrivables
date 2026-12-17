"""Exercise production loose-door initialization with preserved glass damage."""
from pathlib import Path
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory
source=(ROOT/'drivables/DoorDamageRuntime.cpp').read_text()
def function(name):
    f=next(f for f in inventory(source)['functions'] if f['short']==name)
    return '\n'.join(source.splitlines()[f['start']-1:f['end']])+'\n'
assert 'DetachedPane(profile.formLow, side, VehicleGlassState(vehicleID))' in source
assert 'DetachedPane(profile->formLow, side, VehicleGlassState(id))' in source
assert 'BonnetDebris::Spawn(veh, prop, pose, velocity, angular, shatteredGlass)' in source
fixture=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <cstdio>
#include "drivables/DoorDamage.h"
#include "drivables/VehicleGlass.h"
#include "drivables/BonnetProfiles.h"
#define __declspec(x) alignas(16)
using UInt32=unsigned;using UInt8=unsigned char;using namespace Drivables;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiFixedString {const char* value;static NiFixedString Intern(const char* s){return {s};}};
struct bhkRigidBody {};
struct NiAVObject {
 unsigned flags=14;std::map<std::string,NiAVObject*> children;
 struct Collision {void* body=nullptr;void SetMotionType(int,bhkRigidBody*,bool){}} collision;
 Collision* m_collisionObject=&collision;
 NiAVObject* GetObjectByName(NiFixedString* key){auto i=children.find(key->value);return i==children.end()?nullptr:i->second;}
 void SetHidden(bool hidden){flags=(flags&~1)|unsigned(hidden);}
};
struct TESForm {unsigned refID=0,typeID=1;};
struct TESObjectREFR:TESForm {};
constexpr unsigned kFormType_TESObjectREFR=1;
std::map<unsigned,TESForm*> refs;
TESForm* LookupForm(unsigned id){auto i=refs.find(id);return i==refs.end()?nullptr:i->second;}
void DeleteTemporaryReference(TESObjectREFR* ref){refs.erase(ref->refID);}
namespace hkpMotion {constexpr int kMotionType_Dynamic=1;}
struct hkpWorldObject {enum {kFilterFlag_NoCollision=1,kFilterFlag_Linked=2};};
struct hkpRigidBody {struct Motion {float bodyMassInv=1.f/45;} motion;unsigned filterFlags=0;void* pWorld=(void*)1;} rigid;
struct bhkWorldObject {bool ForceAdd(void*){rigid.pWorld=(void*)1;return true;}void UpdateCollisionFilter(){}} wrapper;
struct bhkWorldM {static bhkWorldM* GetSingleton(){static bhkWorldM world;return &world;}};
NiAVObject root,left,right;bool ready=true;unsigned showed=0;
UInt8* HkResolveBody(TESObjectREFR*,UInt8** out,NiAVObject** node){*out=ready?(UInt8*)&wrapper:nullptr;*node=&root;return ready?(UInt8*)&rigid:nullptr;}
namespace BonnetDebris {void ShowImmediately(NiAVObject*){++showed;}}
constexpr unsigned kFunc_ActivateEntity=1,kFunc_ApplyLinearImpulse=2;
template<class R,class... T>R ThisCall(unsigned,T...){}
float s_hkImpScale=1;
void Log(const char*,...){}
unsigned profile=VehicleGlass::kInterceptorProfile;UInt8 damage=0;
unsigned DoorProfileID(TESObjectREFR*){return profile;}
UInt8 VehicleGlassState(unsigned){return damage;}
'''
start=source.index('\tstruct DetachedDoorProp');end=source.index('\n\tUInt32 DoorProfileID',start)
code=fixture+source[start:end]+function('InitializeDetachedDoorProp')+function('TrackDetachedDoorProp')
code+=function('DetachedPane')
code+='const char* Select(TESObjectREFR* veh,unsigned side){return DetachedPane(DoorProfileID(veh),side,VehicleGlassState(veh->refID));}\n'
code+=r'''
int main(){
 TESObjectREFR car;car.refID=1;
 for(unsigned side:{0u,1u})for(unsigned mask=0;mask<64;++mask){
  damage=mask;auto selected=Select(&car,side);
  auto expected=side?"InterceptorGlassDoorFR":"InterceptorGlassDoorFL";
  assert(bool(selected)==bool(mask&VehicleGlass::BitForShape(expected)));
  if(selected)assert(!strcmp(selected,expected));
 }
 auto check=[](unsigned low,unsigned side,const char* source,const char* target){
  auto bit=VehicleGlass::BitForShape(source);
  assert(bit);
  for(unsigned mask=0;mask<64;++mask){
   auto selected=DetachedPane(low,side,mask);
   assert(bool(selected)==bool(mask&bit));
   if(selected)assert(!strcmp(selected,target));
  }
 };
 for(unsigned low:{0xAF3u,0xB10u,0xB17u,0xAFEu,0xCF7u,0xCFCu}){
  check(low,0,"KitGlass_Left","KitGlass_Left_DoorFL");
  check(low,1,"KitGlass_Right","KitGlass_Right_DoorFR");
 }
 check(0xB03,0,"HighwaymanGlassLeft","HighwaymanGlassLeft_DoorFL");
 check(0xB03,1,"HighwaymanGlassRight","HighwaymanGlassRight_DoorFR");
 check(0xAFB,0,"CorvegaBodyGlass_DoorFL","CorvegaBodyGlass_DoorFL_DoorFL");
 check(0xAFB,1,"CorvegaBodyGlass_DoorFR","CorvegaBodyGlass_DoorFR_DoorFR");
 check(0xC8C,0,"DeSotoGlass_DoorFL","DeSotoGlass_DoorFL_DoorFL");
 check(0xC8C,1,"DeSotoGlass_DoorFR","DeSotoGlass_DoorFR_DoorFR");
 check(0xC8C,2,"DeSotoGlass_RearLeft","DeSotoGlass_RearLeft_DoorRL");
 check(0xC8C,3,"DeSotoGlass_RearRight","DeSotoGlass_RearRight_DoorRR");
 assert(!DetachedPane(0xADF,0,255)&&!DetachedPane(0xAF3,2,255)&&!DetachedPane(0xC8C,4,255));
 root.children={{"InterceptorGlassDoorFL",&left},{"InterceptorGlassDoorFR",&right}};
 TESObjectREFR debris;debris.refID=2;refs[2]=&debris;
 damage=VehicleGlass::kSecondary;
 auto prop=TrackDetachedDoorProp(&debris,{});prop->shatteredGlass=Select(&car,0);
 ready=false;assert(!InitializeDetachedDoorProp(*prop,&debris));assert(left.flags==14&&right.flags==14);
 damage=0;refs.erase(car.refID);ready=true;
 assert(InitializeDetachedDoorProp(*prop,&debris));assert(left.flags==15&&right.flags==14&&showed==1);
 assert(!InitializeDetachedDoorProp(*prop,&debris));assert(showed==1);
 for(auto& p:s_detachedDoorProps)p={};left.flags=right.flags=14;
 prop=TrackDetachedDoorProp(&debris,{});assert(!prop->shatteredGlass);
 assert(InitializeDetachedDoorProp(*prop,&debris));assert(left.flags==14&&right.flags==14);
 for(auto& p:s_detachedDoorProps){p.refID=2;p.shatteredGlass="InterceptorGlassDoorFL";}
 prop=TrackDetachedDoorProp(&debris,{});assert(!prop->shatteredGlass&&!prop->lifecycle.physicsInitialized);
 root.children.clear();prop->shatteredGlass="InterceptorGlassDoorFL";
 assert(InitializeDetachedDoorProp(*prop,&debris));
 puts("door glass: side isolation, delayed 3D, source removal/repair, intact debris, missing pane and slot reuse passed");
}
'''
with tempfile.TemporaryDirectory(prefix='interceptor-door-glass-') as tmp:
    cpp=Path(tmp)/'test.cpp';cpp.write_text(code)
    for label,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
        binary=Path(tmp)/label
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)

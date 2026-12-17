"""Exercise the production parked-hull wake across native callback boundaries."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/OneBody.cpp').read_text()
start = source.index('static bool Promote(')
end = source.index('\n\t\tbool Bump(', start)
fixture = r'''
#include <cassert>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
using UInt32=unsigned;using UInt8=unsigned char;
constexpr unsigned kFormType_TESObjectREFR=1,kBumpedHullFilterSlots=4;
unsigned stage=0,sets=0,activations=0,presents=0,filters=0,logs=0;
std::function<void(unsigned)> callback;
void Event(unsigned at){stage=at;if(callback)callback(at);}
struct World {unsigned criticalOperationsLockCount=0;} world;
struct hkpMotion {enum {kMotionType_Dynamic=1};float bodyMassInv=.001f;};
struct hkpRigidBody {
 World* pWorld=&world;struct {void* shape=(void*)1;}cdBody;hkpMotion motion;
 void UpdateMotion(){++activations;Event(2);}
};
using hkpWorldObject=hkpRigidBody;
struct bhkRigidBody {} wrapper;
struct Collision {void SetMotionType(unsigned type,bhkRigidBody* w,bool update){assert(type==1&&w==&wrapper&&update);++sets;Event(1);}} collision;
struct NiAVObject {Collision* m_collisionObject=&collision;} node;
struct TESForm {unsigned typeID=kFormType_TESObjectREFR;};
struct TESObjectCELL {bool attached=true;bool IsAttached()const{return attached;}} cell;
struct TESObjectREFR:TESForm {
 TESObjectCELL* parentCell=&cell;bool deleted=false,disabled=false;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
};
std::unique_ptr<TESObjectREFR> ref;
std::unique_ptr<hkpRigidBody> rigid;
NiAVObject* resolvedRoot=&node;
bool registered=true,occupied=false,coasting=false,blocked=false,claiming=false;
float health=100;
struct Config {bool boat=false,fixedWing=false,parkedBump=true;} config,s_cfgGlobal;
struct BumpedSettle {float rest=0;};
static std::map<UInt32,BumpedSettle> s_bumped;
static unsigned s_bumpGeneration;
static bool s_promoting;
namespace APCRearRamp {bool BlocksMovement(unsigned){return blocked;}}
namespace CarCrush {bool IsClaiming(unsigned){return claiming;}}
namespace RestingVehicle {bool Eligible(const Config&){return true;}}
namespace MotorcycleParking {void Forget(unsigned){}void Present(TESObjectREFR* r){assert(r==ref.get());++presents;Event(3);}}
float Health(unsigned){return health;}
bool IsHull(unsigned){return registered;}
bool AnySessionDriving(unsigned){return occupied;}
bool IsUnoccupiedCoasting(unsigned){return coasting;}
TESForm* LookupForm(unsigned){return ref.get();}
unsigned DatumProfileForm(TESObjectREFR*){return 1;}
Config* ProfileForForm(unsigned){return &config;}
UInt8* HkResolveBody(TESObjectREFR* r,UInt8** w,NiAVObject** n){assert(r==ref.get());*w=(UInt8*)&wrapper;*n=resolvedRoot;return (UInt8*)rigid.get();}
UInt8* HkResolveBodyByID(unsigned,UInt8** w,NiAVObject** n,TESObjectREFR** r){*r=ref.get();return HkResolveBody(*r,w,n);}
void HkAttachBumpedHullFilter(UInt8* b,unsigned){assert(b==(UInt8*)rigid.get());++filters;Event(4);}
void Log(const char*,...){++logs;}
void Clean(){
 assert(!s_promoting);++s_bumpGeneration;s_bumped.clear();cell={};ref=std::make_unique<TESObjectREFR>();rigid=std::make_unique<hkpRigidBody>();
 resolvedRoot=&node;world={};config={};s_cfgGlobal={};registered=true;
 occupied=coasting=blocked=claiming=false;health=100;callback={};stage=sets=activations=presents=filters=logs=0;
}
'''
checks = r'''
int main(){
 Clean();assert(Promote(1,0,false));assert(sets==1&&activations==1&&presents==1&&filters==1&&logs==1&&s_bumped.count(1));
 s_bumped[1].rest=10;assert(Promote(1,0,false));assert(sets==1&&s_bumped[1].rest==0);
 for(unsigned gate=0;gate<14;++gate){
  Clean();
  switch(gate){
   case 0:blocked=true;break;case 1:health=0;break;case 2:registered=false;break;
   case 3:occupied=true;break;case 4:coasting=true;break;case 5:ref->parentCell=nullptr;break;
   case 6:config.boat=true;break;case 7:config.fixedWing=true;break;
   case 8:for(unsigned i=2;i<6;++i)s_bumped[i]={};break;
   case 9:world.criticalOperationsLockCount=1;break;case 10:ref->deleted=true;break;
   case 11:ref->disabled=true;break;case 12:s_cfgGlobal.parkedBump=false;break;
   case 13:cell.attached=false;break;
  }
  assert(!Promote(1,0,true)&&!sets&&!s_promoting);
 }
 Clean();s_cfgGlobal.parkedBump=false;assert(Promote(1,0,false));
 for(unsigned at=1;at<=4;++at){
  Clean();callback=[=](unsigned n){if(n==at){++s_bumpGeneration;s_bumped.clear();registered=false;}};
  assert(!Promote(1,0,false)&&stage==at&&!logs&&!s_promoting&&s_bumped.empty());
  Clean();callback=[=](unsigned n){if(n==at){rigid.reset();ref.reset();}};
  assert(!Promote(1,0,false)&&stage==at&&!logs&&!s_promoting);
  Clean();callback=[=](unsigned n){if(n==at)rigid->cdBody.shape=(void*)2;};
  assert(!Promote(1,0,false)&&stage==at&&!logs&&!s_promoting);
  Clean();callback=[=](unsigned n){if(n==at)resolvedRoot=nullptr;};
  assert(!Promote(1,0,false)&&stage==at&&!logs&&!s_promoting);
  Clean();callback=[=](unsigned n){if(n==at)assert(!Promote(1,0,false));};
  assert(Promote(1,0,false)&&sets==1&&logs==1&&!s_promoting);
 }
 Clean();callback=[](unsigned n){if(n==1)rigid->motion.bodyMassInv=0;};
 assert(!Promote(1,0,false)&&!activations&&!filters);
 std::puts("PASS: parked-hull wake, policy gates, capacity, whole-window recursion guard, reset/deletion/shape/root callbacks");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'wake.cpp'
    cpp.write_text(fixture + source[start:end] + checks)
    exe = Path(tmp) / 'wake'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

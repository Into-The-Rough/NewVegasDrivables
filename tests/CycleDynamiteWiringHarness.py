"""Execute the production native-launch adapter with its engine boundary recorded."""
from pathlib import Path
import subprocess
from CycleQueueHarness import extract, root

source=(root/'drivables/RaceDynamite.cpp').read_text()
fire=extract(source,'static bool Fire(').replace('((Spawn)0x9BCA60)', 'SpawnNative')
fixture=r'''
#include "dynamics/RaceDynamite.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#define __cdecl
using UInt32=unsigned;
using namespace RaceDynamite;
constexpr unsigned kWeapon=0xBA0F3,kFormType_TESObjectWEAP=40;
struct NiVector3 {float x,y,z;}; struct NiNode{};struct TESObjectCELL{};
struct TESForm {unsigned typeID=kFormType_TESObjectWEAP;};
struct BGSProjectile;struct TESObjectWEAP:TESForm{BGSProjectile* projectile=nullptr;};
struct TESObjectREFR:TESForm {unsigned refID=0;TESObjectCELL* parentCell=nullptr;};
struct BGSExplosion {float radius=750;};
struct BGSProjectile {float speed=1200,gravity=1;BGSExplosion* explosion=nullptr;};
struct Projectile:TESObjectREFR {float detonationTime=99;NiNode* root=nullptr;NiNode* GetRefNiNode(){return root;}};
'''+extract(source,'struct Flight {')+r''';
Rider s_riders[8];Hand s_hands[8];Flight s_flights[kFlights];
unsigned s_projectile=100,s_target[8]{},s_count=2,s_generation=0;
TESObjectWEAP weapon;TESObjectCELL cell;NiNode node;Projectile projectile;
TESObjectREFR actor,bike;BGSExplosion explosion;BGSProjectile base,ordinaryBase;
Point s_aim{0,1,0};bool s_aimCaptured=true;Point LookDirection(){return {1,0,0};}
Point origin{20,40,90};bool fail=false,reset=false,loaded=true;
unsigned spawned=0,velocities=0;float launchPitch=0,launchYaw=0;Point nativeVelocity;
template<class...A>void Log(const char*,A...){}
TESForm* LookupForm(unsigned id){return id==kWeapon?&weapon:nullptr;}
TESObjectREFR* Ref(unsigned id){return id==actor.refID?&actor:id==bike.refID?&bike:id==projectile.refID?&projectile:nullptr;}
BGSProjectile* ProjectileBase(){return &base;}
Point Origin(unsigned){return origin;}
bool ClearThrow(const Rider&,Point,Point,float,float){return true;}
template<class T>void CdeclCall(unsigned address,NiNode* root,NiVector3* velocity,bool absolute){
 assert(address==0x62B8D0 && root==&node && absolute);++velocities;nativeVelocity={velocity->x,velocity->y,velocity->z};
}
Projectile* SpawnNative(BGSProjectile* b,TESObjectREFR* a,UInt32 arg3,TESObjectWEAP* w,
 float x,float y,float z,float pitch,float yaw,UInt32 a10,UInt32 a11,UInt32 a12,UInt32 a13,float a14,float a15,TESObjectCELL* parent){
 assert(b==&base && b!=w->projectile && a==&actor && !arg3 && w==&weapon && parent==&cell);
 assert(x==origin.x && y==origin.y && z==origin.z && !a10 && !a11 && !a12 && !a13 && a14==1 && a15==1);
 launchPitch=pitch;launchYaw=yaw;++spawned;
 if(reset)++s_generation;
 if(fail)return nullptr;
 projectile.refID=1000+spawned;projectile.root=loaded?&node:nullptr;projectile.detonationTime=2.5f;return &projectile;
}
'''+fire+r'''
int main(){
 weapon.projectile=&ordinaryBase;actor.refID=20;bike.refID=10;bike.parentCell=&cell;base.explosion=&explosion;
 s_riders[0].actor=20;s_riders[0].car.id=10;s_riders[0].car.heading=0;
 for(float speed:{0.f,560.f,900.f})for(int dir:{-1,1})for(bool drop:{false,true})for(Point aim:{Point{0,1,0},Point{0,-1,0},Point{1,0,0},Point{-1,0,0},Point{.6f,0,.8f},Point{0,.8f,-.6f}}){
  s_aim=aim;
  for(auto& f:s_flights)f={};s_riders[0].velocity={0,speed,13};
  unsigned before=spawned,v=velocities;
  assert(Fire(0,{true,drop,.73f,dir},nullptr));
  assert(spawned==before+1 && velocities==v+1 && projectile.detonationTime==.73f);
  assert(fabs(nativeVelocity.x-(drop?0:aim.x*1200))<.001f && fabs(nativeVelocity.y-(speed+(drop?0:aim.y*1200)))<.001f);
  assert(fabs(nativeVelocity.z-(13+(drop?0:aim.z*1200)))<.001f);
  assert(s_flights[0].id==projectile.refID && !s_flights[0].launchPending);
 }
 for(auto& f:s_flights)f={};loaded=false;
 unsigned prior=velocities;assert(Fire(0,{true,true,0,1},nullptr));
 assert(velocities==prior && projectile.detonationTime==0 && s_flights[0].launchPending && s_flights[0].remaining==0);
 for(auto& f:s_flights)f={};loaded=true;fail=true;assert(!Fire(0,{true,false,1,1},nullptr));assert(!s_flights[0].id);
 fail=false;reset=true;assert(Fire(0,{true,false,1,1},nullptr));assert(!s_flights[0].id);reset=false;
 bike.parentCell=nullptr;prior=spawned;assert(!Fire(0,{true,false,1,1},nullptr));assert(spawned==prior);
 puts("production launch: private projectile despite different weapon projectile, one spawn, source/weapon/cell/origin, camera yaw/pitch independent of bike and animation, velocity inherited once, cooked/drop/zero fuse, deferred 3d and reset passed");
}
'''
out=root/'build/cycle_dynamite_fix_20260916';out.mkdir(parents=True,exist_ok=True)
cpp=out/'wiring.cpp';exe=out/'wiring';cpp.write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)

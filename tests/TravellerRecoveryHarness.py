"""Replay the reported temporary orders and seat-animation stall through production decisions."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
def block(text, marker):
 a=text.index(marker);b=text.index('{',a);i=b;depth=1
 while depth:
  i+=1;depth+=(text[i]=='{')-(text[i]=='}')
 return text[a:i+1]
brain=(root/'drivables/RiderBrain.cpp').read_text()
a=brain.index('TESPackage* package = driver->baseProcess->GetCurrentPackage();')
b=brain.index('\n\t\t\tif (!package)',a)
selection=brain[a:b]
mount=(root/'drivables/HorseMount.cpp').read_text()
a=mount.index('BaseProcess* process = rider->baseProcess;',mount.index('//the mounted gun layer owns'))
b=mount.index('\n\t\tif (weaponTransition) {',a)
weapon=mount[a:b]
road=block((root/'drivables/RideNavigation.cpp').read_text(),'static bool RoadReachable(')
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
using UInt32=unsigned;using SInt16=short;
struct TESPackage {enum {kPackageType_Follow=1,kPackageType_InGameDialogue=28,kPackageType_MovementBlocked=36};unsigned packageFlags=0,type=0;};
struct BaseProcess {
 TESPackage *stable=nullptr,*interrupt=nullptr;
 bool wants=false,out=false;SInt16 action=-1;
 TESPackage* GetCurrentPackage(){return interrupt?interrupt:stable;}
 TESPackage* GetStablePackage(){return stable;}
 TESPackage* GetInterruptPackage(){return interrupt;}
 bool GetWantsWeaponOut(){return wants;}bool IsWeaponOut(){return out;}SInt16 GetCurrentAction(){return action;}
};
struct MiddleHighProcess:BaseProcess {bool weaponQueued=false;};
namespace HorseGunPose {bool WeaponChangeQueued(const BaseProcess* p){return static_cast<const MiddleHighProcess*>(p)->weaponQueued;}}
struct Actor {BaseProcess* baseProcess=nullptr;};struct PlayerCharacter:Actor {};
struct Rider {bool player=false;} r;
namespace Drivables {bool armed=false;bool DriveByArmed(PlayerCharacter*){return armed;}namespace MountedMelee {bool active=false;bool Active(){return active;}}}
constexpr unsigned kScriptAssignedPackage=0x4000;
enum {kAnimAction_Equip_Weapon=0,kAnimAction_Unequip_Weapon=1};
'''
fixture+='TESPackage* Select(Actor* driver,bool traffic){'+selection+'\nreturn package;}\n'
fixture+='bool Yield(Actor* rider){'+weapon+'\nreturn weaponTransition;}\n'
fixture+=r'''
struct Vec {float x=0,y=0,z=0;};
using NiVector3=Vec;
struct TESObjectREFR {Vec position;UInt32 refID=0;};
namespace RideNavigationAccess {int RayContext(){return 1;}}
namespace SceneQueries {
 struct RayRequest {Vec from,to;unsigned filter;bool skipDriveBody=true;UInt32 ignoreA=0,ignoreB=0;bool ignoreActors=false;};
 struct RayOutputs {float* fraction;void* actor;void* owner;void* material;void* body;NiVector3* normal;bool* complete;void* support=nullptr;UInt32* ownerRefID=nullptr;};
 unsigned calls=0;bool available=true,wall=false;float wallX0=-100,wallX1=100;
 bool ProbeRay(int context,const RayRequest& request,const RayOutputs& output){
  assert(context==1 && request.filter==123);++calls;*output.complete=available;
  if(!available||!wall)return false;
  float t=(200-request.from.y)/(request.to.y-request.from.y);
  float x=request.from.x+(request.to.x-request.from.x)*t;
  if(t<0||t>1||x<wallX0||x>wallX1)return false;
  *output.fraction=t;return true;
 }
}
'''+road+r'''
int main(){
 TESPackage patrol,follow;patrol.type=13;follow.type=1;
 MiddleHighProcess process;process.stable=&patrol;process.interrupt=&follow;
 Actor actor;actor.baseProcess=&process;
 for(unsigned type:{1u,28u,36u}){
  follow.type=type;follow.packageFlags=0;
  assert(Select(&actor,true)==&patrol && Select(&actor,false)==&follow);
  follow.packageFlags=0x4000;assert(Select(&actor,true)==&follow);
 }
 follow.packageFlags=0;follow.type=15;assert(Select(&actor,true)==&follow);
 process.interrupt=nullptr;process.stable=&follow;follow.type=1;
 assert(Select(&actor,true)==&follow);
 process.wants=true;
 for(int frame=0;frame<3600;++frame){process.action=-1;assert(!Yield(&actor));}
 for(int action:{0,1}){process.action=action;assert(Yield(&actor));}
 process.out=true;assert(!Yield(&actor));
 process.out=false;process.action=-1;r.player=true;assert(Yield(&actor));
 Drivables::armed=true;assert(!Yield(&actor));process.weaponQueued=true;assert(Yield(&actor));
 process.weaponQueued=false;Drivables::MountedMelee::active=true;assert(Yield(&actor));
 TESObjectREFR bicycle;
 assert(RoadReachable(&bicycle,123,0,700,55) && SceneQueries::calls==3);
 SceneQueries::wall=true;assert(!RoadReachable(&bicycle,123,0,700,55));
 SceneQueries::wallX0=50;SceneQueries::wallX1=60;
 assert(!RoadReachable(&bicycle,123,0,700,55));
 SceneQueries::wall=false;SceneQueries::available=false;
 assert(!RoadReachable(&bicycle,123,0,700,55));
 puts("PASS temporary traffic orders, scripted overrides, NPC seat pose after persistent draw intent, player weapon transitions, road behind fence, flank post and missing ray data");
}
'''
with tempfile.TemporaryDirectory() as folder:
 cpp=Path(folder)/'test.cpp';cpp.write_text(fixture)
 for name,flags in [('release',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-no-pie'])]:
  exe=Path(folder)/name
  subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)

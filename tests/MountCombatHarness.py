"""Check mounted aim and additive targeting against the verified native contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MountCombat.cpp').read_text()
source = source[source.index('namespace Drivables::MountCombat'):]
start = source.index('\n\tvoid InitHooks()')
end = source.index('\n\tvoid Update()', start)
source = source[:start] + source[end:]
fixture = r'''
#include "drivables/MountPairRegistry.h"
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#define __cdecl
using UInt32 = unsigned;
struct NiVector3 { float x=0,y=0,z=0; };
struct NiNode { struct { NiVector3 translate; } m_transformWorld; };
struct TESForm { unsigned refID; bool actor=true; bool IsActor(){return actor;} };
struct TESObjectREFR : TESForm { NiVector3 position; };
struct BaseProcess {
 NiNode* head=nullptr;NiNode* torso=nullptr;
 NiNode* GetNode218(){return head;} NiNode* GetNode21C(){return torso;}
};
struct CombatActors { std::set<unsigned> targets; bool accept=true; };
struct Actor : TESObjectREFR {
 bool deleted=false,disabled=false,dead=false;
 BaseProcess* baseProcess=nullptr;NiNode root;
 Actor* target=nullptr;CombatActors* group=nullptr;
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;} bool GetDead(){return dead;}
 NiNode* GetRefNiNode(){return &root;}
 Actor* GetCombatTarget(){return target;} CombatActors* GetCombatGroup(){return group;}
};
struct Entry {Actor* data;Entry* next;};
struct ProcessManager {
 struct {Entry* entry=nullptr;Entry* Head(){return entry;}} highActors;
 static ProcessManager* Get();
} manager;
ProcessManager* ProcessManager::Get(){return &manager;}
std::map<unsigned,TESForm*> forms;
unsigned lookupCalls=0;
TESForm* LookupForm(unsigned id){++lookupCalls;auto f=forms.find(id);return f==forms.end()?nullptr:f->second;}
struct CallDetour {std::uintptr_t original=0;std::uintptr_t GetOverwrittenAddr()const{return original;}};
void Log(const char*,...){}
std::function<void()> onAdd;
unsigned adds=0;
template<class T> T ThisCall(unsigned address,CombatActors* group,Actor* target) {
 if(address==0x9865B0)return group->targets.count(target->refID)!=0;
 assert(address==0x986410);
 ++adds;
 if(!group->accept)return false;
 group->targets.insert(target->refID);
 if(onAdd)onAdd();
 return true;
}
namespace Drivables { constexpr unsigned kMaxAiSessions=16; }
std::map<const void*,unsigned> surrogates;
namespace Drivables { unsigned ActiveSurrogateHull(const TESObjectREFR* actor){auto s=surrogates.find(actor);return s==surrogates.end()?0:s->second;} }
namespace Drivables::MountProxyPair {
 Registry pairs, vehicles;
 unsigned HorseForRider(unsigned id){return pairs.HorseForRider(id);}
 unsigned VehicleForRider(unsigned id){unsigned horse=pairs.HorseForRider(id);return horse?horse:vehicles.HorseForRider(id);}
 unsigned Partner(unsigned id){return pairs.Partner(id);}
 bool Any(){return pairs.Any();}
}
namespace Drivables::SeatOccupancy {
 std::set<unsigned> bodies;
 std::map<unsigned,unsigned> seated;
 unsigned SeatedVehicle(unsigned id){auto s=seated.find(id);return s==seated.end()?0:s->second;}
 bool IsSeatedBody(unsigned id){return bodies.count(id)!=0;}
}
unsigned calls[3]{};
unsigned velocityCalls=0;
NiVector3* NativeVelocity(NiVector3* out,TESObjectREFR* target){++velocityCalls;*out={3,4,5};return out;}
std::function<void()> onAim;
template<unsigned I> NiVector3* NativeAim(NiVector3* out,TESObjectREFR* target,unsigned location) {
 ++calls[I];
 *out=target->position;
 out->z += location==2?96.0f:64.0f;
 if(onAim)onAim();
 return out;
}
'''
tests = r'''
int main(){
 using namespace Drivables::MountCombat;
 namespace P=Drivables::MountProxyPair;
 Actor rider,horse,enemy,other;
 rider.refID=1;horse.refID=2;enemy.refID=3;other.refID=4;
 BaseProcess process;NiNode head,torso;
 head.m_transformWorld.translate={10,20,150};torso.m_transformWorld.translate={11,21,125};
 process.head=&head;process.torso=&torso;
 for(Actor* actor:{&rider,&horse,&enemy,&other}){
  actor->baseProcess=&process;forms[actor->refID]=actor;actor->position={10,20,100};
 }
 {
  //0x9A8660 contract: cdecl out-vector and target, the native result stands for anything not carried by a ride
  s_lead.original=(std::uintptr_t)NativeVelocity;
  TESObjectREFR car,lorry,unrelated;car.refID=50;lorry.refID=60;unrelated.refID=70;
  Actor surrogate,driver,companion;surrogate.refID=80;driver.refID=81;companion.refID=82;
  surrogates[&surrogate]=50;P::vehicles.Bind(81,60);Drivables::SeatOccupancy::seated[82]=50;
  NiVector3 v;
  car.position={0,0,0};TrackRide(0,&car,0.1f,1);
  Lead(&v,&surrogate);assert(v.x==0 && v.y==0 && v.z==0);
  for(int i=1;i<=60;++i){car.position={i*100.0f,0,0};TrackRide(0,&car,0.1f,1);}
  Lead(&v,&surrogate);assert(std::fabs(v.x-1000)<1 && std::fabs(v.y)<1e-3f);
  Lead(&v,&companion);assert(std::fabs(v.x-1000)<1);
  Lead(&v,&unrelated);assert(v.x==3 && v.y==4 && v.z==5);
  //the ai bank slot tracks its own ride, a bound driver takes its vehicle's motion
  lorry.position={0,0,0};TrackRide(1,&lorry,0.1f,1);
  for(int i=1;i<=60;++i){lorry.position={0,-50.0f*i,0};TrackRide(1,&lorry,0.1f,0.5f);}
  Lead(&v,&driver);assert(std::fabs(v.y+250)<1 && std::fabs(v.x)<1e-3f);
  //a horse rider keeps the native velocity of its living mount
  P::pairs.Bind(81,2);Lead(&v,&driver);assert(v.x==3);P::pairs.Reset();
  //a teleport reads as standing still, not as a burst of speed
  TrackRide(1,&lorry,0.1f,1);lorry.position={90000,0,0};TrackRide(1,&lorry,0.1f,1);
  Lead(&v,&driver);assert(v.x==0 && v.y==0);
  //zero scale leaves the native lead
  TrackRide(0,&car,0.1f,0);Lead(&v,&surrogate);assert(v.x==3);TrackRide(0,&car,0.1f,1);
  //a ride no longer tracked is forgotten at the next update
  s_ready=false;Update();Update();Lead(&v,&surrogate);assert(v.x==3);
  surrogates.clear();P::vehicles.Reset();Drivables::SeatOccupancy::seated.clear();
 }
 P::pairs.Bind(1,2);
 s_aim[0].original=(std::uintptr_t)NativeAim<0>;
 s_aim[1].original=(std::uintptr_t)NativeAim<1>;
 s_aim[2].original=(std::uintptr_t)NativeAim<2>;
 NiVector3 point;
 assert(Aim<0>(&point,&rider,1)==&point && point.z==125 && point.x==11);
 Aim<1>(&point,&rider,2);assert(point.z==150 && point.x==10);
 Aim<2>(&point,&rider,3);assert(point.z==125);
 assert(calls[0]==1 && calls[1]==1 && calls[2]==1);
 //feet/ground aim, the horse itself and unrelated actors keep the native result.
 Aim<0>(&point,&rider,4);assert(point.z==164);
 Aim<0>(&point,&horse,1);assert(point.z==164);
 Aim<0>(&point,&other,1);assert(point.z==164);
 process.torso=nullptr;Aim<0>(&point,&rider,1);assert(point.z==164);process.torso=&torso;
 torso.m_transformWorld.translate.z=NAN;Aim<0>(&point,&rider,1);assert(point.z==164);
 torso.m_transformWorld.translate.z=125;
 onAim=[&]{P::pairs.Reset();};Aim<0>(&point,&rider,1);assert(point.z==164);onAim={};
 P::pairs.Bind(1,2);
 //Aim validates target directly on AI worker threads without calling LookupForm
 lookupCalls=0;
 Aim<0>(&point,&rider,1);assert(point.z==125 && lookupCalls==0);
 rider.deleted=true;Aim<0>(&point,&rider,1);assert(point.z==164 && lookupCalls==0);rider.deleted=false;
 rider.disabled=true;Aim<0>(&point,&rider,1);assert(point.z==164 && lookupCalls==0);rider.disabled=false;
 rider.actor=false;Aim<0>(&point,&rider,1);assert(point.z==164 && lookupCalls==0);rider.actor=true;
 //posed aim also follows a non-actor ride; it never adds that object as an actor target.
 P::pairs.Reset();P::vehicles.Bind(1,99);
 Aim<0>(&point,&rider,1);assert(point.z==125);
 Aim<1>(&point,&rider,2);assert(point.z==150);
 assert(!P::Partner(1));P::vehicles.Reset();P::pairs.Bind(1,2);
 //a body seated in a ride is aimed at its posed bones, a copy's parked actor keeps the native point
 namespace S=Drivables::SeatOccupancy;
 S::bodies={4};Aim<0>(&point,&other,1);assert(point.z==125);Aim<1>(&point,&other,2);assert(point.z==150);
 Aim<0>(&point,&other,4);assert(point.z==164);
 S::bodies.clear();Aim<0>(&point,&other,1);assert(point.z==164);
 S::bodies={4};other.dead=true;Aim<0>(&point,&other,1);assert(point.z==164);other.dead=false;S::bodies.clear();
 CombatActors group;group.targets.insert(1);enemy.group=&group;enemy.target=&rider;
 assert(AddPartner(3));assert(group.targets==std::set<unsigned>({1,2}));
 assert(enemy.target==&rider && adds==1);
 assert(!AddPartner(3) && adds==1);
 group.targets={2};enemy.target=&horse;assert(AddPartner(3));assert(group.targets.count(1));
 group.targets={1};enemy.target=&rider;group.accept=false;
 assert(!AddPartner(3) && group.targets==std::set<unsigned>({1}));group.accept=true;
 horse.disabled=true;assert(!AddPartner(3));horse.disabled=false;
 enemy.target=&other;assert(!AddPartner(3));enemy.target=&rider;
 group.targets.clear();assert(!AddPartner(3));group.targets.insert(1);
 //perk callbacks may delete the next actor and reset the ride during a scan.
 other.target=&rider;other.group=&group;
 Entry second{&other,nullptr},first{&enemy,&second};manager.highActors.entry=&first;
 onAdd=[&]{forms.erase(4);P::pairs.Reset();manager.highActors.entry=nullptr;};
 s_ready=true;unsigned before=adds;
 for(unsigned i=0;i<kScanFrames;++i)Update();
 assert(adds==before+1 && group.targets.count(1) && group.targets.count(2));
 std::puts("mount combat: native aim ABI, posed head/torso, per-site chaining, fallback, both targets, native refusal, reset during scan and ride lead passed");
}
'''
with TemporaryDirectory(prefix='mount-combat-') as directory:
    path = Path(directory)
    (path / 'harness.cpp').write_text(fixture + source + tests)
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-I', str(root),
                    str(path / 'harness.cpp'), '-o', str(path / 'harness')], check=True)
    subprocess.run([str(path / 'harness')], check=True)

"""Exercise the production contact/ray adapters against native collector semantics."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
capacity = int(re.search(r'kPairs\s*=\s*(\d+)', (root / 'drivables/MountPairRegistry.h').read_text()).group(1))
assert 3 <= capacity < 100
physics = (root / 'drivables/MountProxyPair.cpp').read_text()
physics = physics[physics.index('namespace Drivables::MountProxyPair'):]
physics = physics[:physics.index('\n\ttemplate<unsigned I>\n\tstatic void Install(')]
full_physics = (root / 'drivables/MountProxyPair.cpp').read_text()
queries = full_physics[full_physics.index('\n\tunsigned VehicleForRider('):full_physics.index('\n\tunsigned HorseForRider(')]
physics = physics.replace('namespace Drivables::MountProxyPair\n{', 'namespace Drivables::MountProxyPair\n{\nbool OwnCollision(unsigned, unsigned); unsigned VehicleForRider(unsigned);')
physics += queries + '\n}\n'
sight = (root / 'drivables/MountLineOfSight.cpp').read_text()
sight = sight[sight.index('namespace Drivables::MountLineOfSight'):]
sight = sight[:sight.index('\n\tstatic NiAVObject* __fastcall SightPick(')] + '\n}\n'

fixture = r'''
#include "drivables/MountPairRegistry.h"
#include <cassert>
#include <cstdio>
#include <functional>
#include <thread>
#include <vector>
#define __thiscall
#define __fastcall
#define __cdecl
using UInt32 = unsigned;
using UInt64 = std::uint64_t;
struct Actor;
struct TESForm;
struct TESObjectREFR { unsigned refID; };
struct NiAVObject { TESObjectREFR* ref; };
struct NiVector3 { float x, y, z; };
struct hkpWorldObject { unsigned collisionType=2, layerType=30; };
struct hkCdBody {
 hkpWorldObject* world;
 TESObjectREFR* ref;
 const hkCdBody* parent=nullptr;
 const hkCdBody* GetRoot() const { return parent ? parent->GetRoot() : this; }
 const hkpWorldObject* GetWorldObj() const { return world; }
 TESObjectREFR* GetParentRef() const { return GetRoot()->ref; }
};
struct hkpCollidableHeader : hkCdBody {
 unsigned collisionType, filterInfo;
 hkpCollidableHeader(hkpWorldObject* w,TESObjectREFR* r)
  : hkCdBody{w,r},collisionType(w->collisionType),filterInfo(w->layerType) {}
};
namespace Drivables::HorseWalkingCollision { unsigned approach; unsigned ApproachHorse() { return approach; } bool IgnoreMountedPair(const hkCdBody*,const hkCdBody*) { return false; } }
namespace Drivables::RaceActorCollision { bool IgnorePair(const hkCdBody*,const hkCdBody*) { return false; } }
struct hkpCdPoint { const hkCdBody* bodyA; const hkCdBody* bodyB; };
struct hkCdPoint { const hkCdBody* cdBody1; const hkCdBody* cdBody2; };
struct bhkPickData { void* rayCollector=nullptr; void* allRayCollector=nullptr; bool budgetExceeded=false; };
struct CallDetour { std::uintptr_t original; std::uintptr_t GetOverwrittenAddr() const { return original; } };
template<class T> T CdeclCall(unsigned address, NiAVObject* node) {
 assert(address==0x56F930); return node->ref;
}
'''

tests = r'''
using Drivables::MountProxyPair::Registry;
constexpr unsigned kCapacity=CAPACITY;
void RegistryCases() {
 Registry pairs;
 assert(!pairs.Any() && !pairs.Bind(0,1) && !pairs.Bind(1,1));
 for (unsigned i=1;i<=kCapacity;++i) {
  assert(pairs.Bind(i,100+i));
  assert(pairs.Partner(i)==100+i && pairs.Partner(100+i)==i);
  assert(pairs.HorseForRider(i)==100+i && !pairs.HorseForRider(100+i));
 }
 assert(!pairs.Bind(kCapacity+1,101+kCapacity));
 for (unsigned i=0;i<10000;++i) assert(pairs.Bind(1,101));
 assert(!pairs.Bind(kCapacity+1,101+kCapacity));
 //controller replacement keeps the same ref IDs and consumes no new slot.
 assert(pairs.Bind(1,201));
 assert(!pairs.Partner(101) && pairs.Partner(201)==1);
 pairs.Unbind(201);
 assert(!pairs.Partner(1) && pairs.Bind(kCapacity+1,101+kCapacity));
 //stealing either half removes the entire previous pair, even at capacity.
 assert(pairs.Bind(2,103));
 assert(!pairs.Partner(102) && !pairs.Partner(3));
 assert(pairs.Partner(2)==103 && pairs.Partner(103)==2);
 pairs.Reset();
 assert(!pairs.Any());
 std::atomic<bool> done{false};
 std::thread reader([&] {
  while (!done.load()) {
   auto partner=pairs.Partner(0x14);
   assert(!partner || partner==0xFF001001 || partner==0xFF001002);
   assert(!pairs.Partner(0xDEADBEEF));
  }
 });
 for (unsigned i=0;i<100000;++i) {
  assert(pairs.Bind(0x14,0xFF001001+(i&1)));
  if (!(i&7)) pairs.Unbind(0x14);
  if (!(i&31)) pairs.Reset();
 }
 done.store(true);
 reader.join();
 pairs.Reset();
 assert(!pairs.Any());
}

struct PointCollector { unsigned calls=0; };
void Point0(void* c,const hkpCdPoint*) { ++static_cast<PointCollector*>(c)->calls; }
void Point1(void* c,const hkpCdPoint*) { static_cast<PointCollector*>(c)->calls+=10; }
void Root0(void* c,const hkCdPoint*) { ++static_cast<PointCollector*>(c)->calls; }
void Root1(void* c,const hkCdPoint*) { static_cast<PointCollector*>(c)->calls+=10; }
void ContactCases() {
 using namespace Drivables::MountProxyPair;
 TESObjectREFR rider{0x14}, horse{0xFF001001}, other{99};
 hkpWorldObject phantom, rigid{1,1};
 hkpCollidableHeader a{&phantom,&rider}, b{&phantom,&horse}, c{&phantom,&other};
 hkCdBody child{nullptr,nullptr,&b};
 Drivables::HorseWalkingCollision::approach=horse.refID;
 assert(Ignore(&a,&child) && Ignore(&child,&a) && !Ignore(&a,&c) && !Ignore(&b,&c));
 assert(!VehicleForRider(rider.refID) && !s_active);
 Drivables::HorseWalkingCollision::approach=0;
 assert(!Ignore(&a,&child));
 s_pairs.Reset(); assert(s_pairs.Bind(rider.refID,horse.refID)); s_active.store(true);
 s_addPoint[0]=Point0;s_addPoint[1]=Point1;s_addRootPoint[0]=Root0;s_addRootPoint[1]=Root1;
 PointCollector collector;
 hkpCdPoint point{&a,&child};
 CollectPoint<0>(&collector,nullptr,&point);
 assert(!collector.calls);
 point={&b,&a};CollectPoint<1>(&collector,nullptr,&point);assert(!collector.calls);
 hkCdPoint root{&a,&b};
 CollectRootPoint<0>(&collector,nullptr,&root);CollectRootPoint<1>(&collector,nullptr,&root);
 assert(!collector.calls && s_contacts.load()==4);
 point={&a,&c};CollectPoint<0>(&collector,nullptr,&point);assert(collector.calls==1);
 point={&b,&c};CollectPoint<1>(&collector,nullptr,&point);assert(collector.calls==11);
 //a rigid body is never suppressed just because it resolves to the horse.
 b.collisionType=1;point={&a,&b};CollectPoint<0>(&collector,nullptr,&point);assert(collector.calls==12);
 b.collisionType=2;s_pairs.Unbind(rider.refID);
 root={&a,&b};CollectRootPoint<1>(&collector,nullptr,&root);assert(collector.calls==22);
 //exposed riders ignore only their own hull; horses retain the phantom-only rule.
 s_vehicles.Bind(rider.refID,horse.refID);
 b.collisionType=1;point={&a,&b};CollectPoint<0>(&collector,nullptr,&point);
 assert(collector.calls==22);
 point={&b,&a};CollectPoint<1>(&collector,nullptr,&point);assert(collector.calls==22);
 s_hulls.Bind(rider.refID,other.refID);c.collisionType=1;
 root={&a,&c};CollectRootPoint<1>(&collector,nullptr,&root);assert(collector.calls==22);
 //an unrelated character or two rigid bodies must still collide with the hull.
 a.filterInfo=1;CollectRootPoint<0>(&collector,nullptr,&root);assert(collector.calls==23);
 a.filterInfo=30;a.collisionType=1;CollectRootPoint<0>(&collector,nullptr,&root);assert(collector.calls==24);
 a.collisionType=2;s_vehicles.Reset();
 CollectRootPoint<0>(&collector,nullptr,&root);assert(collector.calls==25);
 s_hulls.Reset();s_active.store(false);
}

struct Hit { float fraction; NiAVObject* node; };
struct RayCollector { float fraction=1; NiAVObject* node=nullptr; unsigned calls=0; };
void Ray0(void* c,const hkCdBody*,const void* h) {
 auto& collector=*static_cast<RayCollector*>(c);auto& hit=*static_cast<const Hit*>(h);
 ++collector.calls;
 if (hit.fraction<collector.fraction) { collector.fraction=hit.fraction;collector.node=hit.node; }
}
void Ray1(void* c,const hkCdBody* b,const void* h) { Ray0(c,b,h); }
struct Sample { const hkCdBody* body; Hit hit; };
struct Scene { std::vector<Sample> hits; std::function<void()> nested; };
NiAVObject* NativePick(void* p,bhkPickData* data) {
 using namespace Drivables::MountLineOfSight;
 auto& scene=*static_cast<Scene*>(p);
 if (scene.nested) scene.nested();
 auto* collector=static_cast<RayCollector*>(data->allRayCollector?data->allRayCollector:data->rayCollector);
 for (auto& sample:scene.hits) {
  if (data->allRayCollector) CollectRay<1>(collector,nullptr,sample.body,&sample.hit);
  else CollectRay<0>(collector,nullptr,sample.body,&sample.hit);
 }
 return collector->node;
}
void RayCases() {
 using namespace Drivables::MountLineOfSight;
 namespace P=Drivables::MountProxyPair;
 TESObjectREFR rider{0x14}, horse{0xFF001001}, wall{123}, stranger{44};
 NiAVObject riderNode{&rider},horseNode{&horse},wallNode{&wall};
 hkpWorldObject phantom,rigid{1,1};
 hkCdBody a{&phantom,&rider},b{&phantom,&horse},w{&rigid,&wall};
 P::s_pairs.Reset();assert(P::s_pairs.Bind(rider.refID,horse.refID));
 s_addRay[0]=Ray0;s_addRay[1]=Ray1;
 CallDetour original{reinterpret_cast<std::uintptr_t>(NativePick)};
 Scene clear{{{&a,{.9f,&riderNode}},{&b,{.2f,&horseNode}}},{}};
 Scene blocked=clear;blocked.hits.push_back({&w,{.8f,&wallNode}});
 for (unsigned mode=0;mode<2;++mode) {
  RayCollector collector;
  bhkPickData data;
  if (mode) data.allRayCollector=&collector;else data.rayCollector=&collector;
  assert(Pick(&clear,&data,rider.refID,kSight,original)==&riderNode);
  assert(collector.calls==1 && !s_scope);
  collector={};
  //a wall behind the horse still blocks; collection order must not matter.
  assert(Pick(&blocked,&data,rider.refID,kSight,original)==&wallNode);
  assert(collector.calls==2 && !s_scope);
  collector={};
  assert(Pick(&clear,&data,horse.refID,kSight,original)==&horseNode);
  assert(collector.calls==2);
  collector={};
  assert(Pick(&clear,&data,stranger.refID,kShot,original)==&horseNode);
  //nested unrelated collectors retain their own target and restore the outer scope.
  clear.nested=[&] {
   auto* outer=s_scope;
   RayCollector inner;bhkPickData innerData{&inner};
   assert(Pick(&blocked,&innerData,stranger.refID,kSight,original)==&horseNode);
   assert(s_scope==outer);
   RayCollector foreign;
   CollectRay<0>(&foreign,nullptr,&b,&clear.hits[1].hit);
   assert(foreign.node==&horseNode);
  };
  collector={};
  assert(Pick(&clear,&data,rider.refID,kShot,original)==&riderNode);
  assert(!s_scope);clear.nested={};
  //a worker cannot inherit another thread's scoped ray filter.
  RayScope scope(&data,rider.refID,kSight);
  std::thread worker([&] {
   assert(!s_scope);
   RayCollector foreign;CollectRay<0>(&foreign,nullptr,&b,&clear.hits[1].hit);
   assert(foreign.node==&horseNode);
  });
  worker.join();
 }
 RayCollector collector;bhkPickData data{&collector};
 {
  RayScope scope(&data,rider.refID,kSight);
  P::s_pairs.Reset();
  CollectRay<0>(&collector,nullptr,&b,&clear.hits[1].hit);
  assert(collector.node==&horseNode);
 }
 assert(!s_scope);
 //non-actor vehicle and separate physical hull both remain hittable by real bullets.
 P::s_vehicles.Bind(rider.refID,horse.refID);
 P::s_hulls.Bind(rider.refID,wall.refID);
 collector={};
 assert(Pick(&blocked,&data,rider.refID,kShot,original)==&riderNode);
 collector={};
 NativePick(&blocked,&data);assert(collector.node==&horseNode);
 P::s_vehicles.Reset();
 collector={};
 assert(Pick(&blocked,&data,rider.refID,kSight,original)==&horseNode);
 P::s_hulls.Reset();
 //rays aimed at a watched car's target pass its hull, walls still block.
 WatchCarTarget(stranger.refID,horse.refID);
 collector={};
 assert(Pick(&blocked,&data,stranger.refID,kCombatSight,original)==&wallNode);
 assert(collector.calls==2 && s_carCounts[kCombatSight].hull.exchange(0)==1);
 assert(s_carCounts[kCombatSight].rays.exchange(0)==1 && s_carCounts[kCombatSight].other.exchange(0)==1);
 Scene wallOnly{{{&w,{.8f,&wallNode}}},{}};
 collector={};
 assert(Pick(&wallOnly,&data,stranger.refID,kCombatSight,original)==&wallNode);
 assert(s_carCounts[kCombatSight].other.exchange(0)==1);
 Scene empty;
 collector={};
 assert(!Pick(&empty,&data,stranger.refID,kCombatSight,original));
 assert(s_carCounts[kCombatSight].clear.exchange(0)==1);
 data.budgetExceeded=true;
 assert(!Pick(&empty,&data,stranger.refID,kCombatSight,original));
 assert(s_carCounts[kCombatSight].budget.exchange(0)==1);
 data.budgetExceeded=false;
 unsigned rays=s_carCounts[kCombatSight].rays.load();
 collector={};
 Pick(&blocked,&data,rider.refID,kCombatSight,original);
 assert(s_carCounts[kCombatSight].rays.load()==rays);
 WatchCarTarget(0,0);
 collector={};
 assert(Pick(&blocked,&data,stranger.refID,kCombatSight,original)==&horseNode);
 assert(s_carCounts[kCombatSight].rays.load()==rays && !WatchedHull(stranger.refID));
 //native trace false means unobstructed; a true hit with no ref is still blocked.
 RecordCar(kShotResult,stranger.refID,horse.refID,false,0,false);
 RecordCar(kShotResult,stranger.refID,horse.refID,true,0,false);
 assert(s_carCounts[kShotResult].clear==1 && s_carCounts[kShotResult].other==1);
}
int main() {
 RegistryCases();ContactCases();RayCases();
 std::puts("mount collectors: capacity, rebinding, teardown, atomic reads, both contact directions, per-collector chaining, walls, reentry and thread isolation passed");
}
'''

with TemporaryDirectory() as directory:
    path = Path(directory)
    source = path / 'mount.cpp'
    source.write_text(fixture + physics + sight + tests.replace('CAPACITY', str(capacity)))
    binary = path / 'mount'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-pthread', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

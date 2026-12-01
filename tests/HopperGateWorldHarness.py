#!/usr/bin/env python3
"""Exercise the production adapter against native reference/door/physics contracts."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

STUBS = r'''
#include <cassert>
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <type_traits>
#include <unordered_map>
#include <vector>
using UInt32 = std::uintptr_t;
using SInt16 = std::int16_t;
struct NiVector3 { float x=0,y=0,z=0; const NiVector3& PS() const { return *this; } };
struct TESObjectREFR;
struct TESObjectCELL;
struct TESWorldSpace;
struct ExtraTeleport { struct Data { TESObjectREFR* linkedDoor=nullptr; NiVector3 position,rotation; }; };
constexpr int kFormType_TESObjectDOOR=28, LAYER_CAMERAPICK=37;
struct TESForm {
 UInt32 refID=0; int typeID=0; bool reference=false,bound=false;
 bool GetIsReference() const { return reference; }
 bool IsBoundObject() const { return bound; }
};
struct TESBoundObject:TESForm { SInt16 bounds[6]={-28,-28,0,28,28,60}; };
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr; TESObjectCELL* parentCell=nullptr; TESObjectCELL* persistentCell=nullptr;
 NiVector3 position,rotation; ExtraTeleport::Data* teleport=nullptr;
 bool deleted=false,disabled=false,persistent=true,loaded=true; float scale=1;
 TESObjectREFR() { reference=true; }
 bool IsDeleted() const { return deleted; } bool GetDisabled() const { return disabled; }
 bool IsPersistent() const { return persistent; } float GetScale() const { return scale; }
 void* GetRefNiNode() const { return loaded ? (void*)this : nullptr; }
 bool Activate(TESObjectREFR*,UInt32,UInt32,UInt32);
};
struct RefList {
 std::vector<TESObjectREFR*> refs;
 struct Iterator { RefList* owner; std::size_t i=0; explicit operator bool() const { return i<owner->refs.size(); }
  void operator++() { ++i; } TESObjectREFR* Get() const { return owner->refs[i]; } };
 Iterator Begin() { return {this}; }
};
struct TESObjectCELL:TESForm {
 bool interior=false,attached=true; int locks=0; TESWorldSpace* worldSpace=nullptr; RefList objectList;
 bool IsInterior() const { return interior; } bool IsAttached() const { return attached; }
};
struct TESWorldSpace:TESForm {
 bool noTravel=false,missingFootprintCell=false; TESObjectCELL* cell=nullptr;
 TESObjectCELL* GetCellAtPos(const NiVector3&) { return missingFootprintCell ? nullptr : cell; }
};
struct BaseProcess { int processLevel=0; };
struct HighProcess:BaseProcess { UInt32 fadeType=0,unk3F0=0; };
struct PositionRequest {
 TESWorldSpace* worldSpace=nullptr; TESObjectCELL* cell=nullptr; NiVector3 position,rotation;
 UInt32 cbArg=0; TESObjectREFR* fastTravelRef=nullptr;
};
struct PlayerCharacter:TESObjectREFR {
 static PlayerCharacter* singleton; bool dead=false,is3rdPerson=true,byte64C=true;
 BaseProcess* baseProcess=nullptr; PositionRequest* posRequest=nullptr;
 bool GetDead() const { return dead; } static PlayerCharacter* GetSingleton() { return singleton; }
};
PlayerCharacter* PlayerCharacter::singleton=nullptr;
struct GridCellArray { UInt32 gridSize=0; TESObjectCELL** gridCells=nullptr; };
struct TES { static TES* singleton; GridCellArray* gridCellArray=nullptr; static TES* GetSingleton() { return singleton; } };
TES* TES::singleton=nullptr;
static std::unordered_map<UInt32,TESForm*> forms;
static std::function<void()> callback;
static int activated=0,moved=0,placed=0,oriented=0;
static UInt32 movedID=0;
static bool shapeAvailable=true,driveReady=true,dry=true,groundAvailable=true,blocked=false,pathBlocked=false;
static float clearFromY=-FLT_MAX,clearToY=FLT_MAX,clearHeight=FLT_MAX,lastHalf=0,lastHeight=0,groundZ=0;
static int clearQueries=0;
template<class R,class T> R ThisCall(UInt32 address,T* obj) {
 if constexpr(std::is_same_v<T,TESObjectREFR> && std::is_same_v<R,ExtraTeleport::Data*>) {
  assert(address==0x568E50); return obj->teleport;
 } else if constexpr(std::is_same_v<T,TESObjectREFR> && std::is_same_v<R,TESWorldSpace*>) {
  assert(address==0x575D70); auto* cell=obj->parentCell?obj->parentCell:obj->persistentCell;
  return cell&&!cell->interior?cell->worldSpace:nullptr;
 } else if constexpr(std::is_same_v<T,ExtraTeleport::Data>) {
  auto* ref=obj->linkedDoor; auto* cell=ref?(ref->parentCell?ref->parentCell:ref->persistentCell):nullptr;
  if constexpr(std::is_same_v<R,TESObjectCELL*>) { assert(address==0x43A2B0); return ref?ref->parentCell:nullptr; }
  else { assert(address==0x43A320); return cell&&!cell->interior?cell->worldSpace:nullptr; }
 } else if constexpr(std::is_same_v<T,TESWorldSpace>) { assert(address==0x586210); return obj->noTravel; }
 else if constexpr(std::is_same_v<T,TESObjectCELL>) {
  assert(address==0x541AC0||address==0x541AE0); obj->locks+=address==0x541AC0?1:-1;
 } else static_assert(!sizeof(T),"unexpected engine primitive");
}
bool TESObjectREFR::Activate(TESObjectREFR* who,UInt32 arg2,UInt32 arg3,UInt32 arg4) {
 assert(who==PlayerCharacter::singleton&&arg2==0&&arg3==0&&arg4==1);
 assert(!parentCell||parentCell->locks==0); ++activated; if(callback)callback(); return false;
}
namespace Drivables {
 struct Config { bool hopper=true,livingMount=false; float seatFwdOffset=0,seatZOffset=165; };
 static Config profile; static UInt32 hullID=3;
 TESForm* LookupForm(UInt32 id) { auto it=forms.find(id);return it==forms.end()?nullptr:it->second; }
 Config* ProfileForForm(UInt32 id) { return id==50?&profile:nullptr; }
 void Log(const char*,...) {}
 UInt32 VehicleFilterInfo(TESObjectREFR*,int layer) { return layer; }
 void MoveToRef(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z) {
  assert(!target->parentCell||!target->parentCell->locks);
  ++moved;movedID=ref->refID;ref->position={target->position.x+x,target->position.y+y,target->position.z+z};
  ref->parentCell=target->parentCell?target->parentCell:target->persistentCell;
  ref->rotation=target->rotation;
  if(callback)callback();
 }
 void SetAngleZ(TESObjectREFR* ref,float x,float y,float z) {
  ++oriented;ref->rotation={x,y,z};if(callback)callback();
 }
 namespace OneBody {
  bool IsHull(UInt32 id) { return id==hullID; } float Health(UInt32) { return 100; }
  UInt32 ProfileFormForHull(UInt32 id) { return IsHull(id)?50:0; }
  bool ReadyForDrive(UInt32) { return driveReady; }
  bool Relocate(TESObjectREFR* ref,const NiVector3& p,float h) {
   ++placed;ref->position=p;ref->rotation={0,0,h-1.57079633f};if(callback)callback();return true;
  }
 }
 struct GroundProbePolicy { bool parkedSupport=false,ignoreWater=false; float axleZ=0; };
 namespace SceneQueries {
  struct Context {};
  struct GroundRequest { NiVector3 position; UInt32 filter; TESObjectREFR* ignoreA; TESObjectREFR* ignoreB; const GroundProbePolicy* policy; };
  struct GroundOutputs { float* height; void* material=nullptr; void* base=nullptr; void* id=nullptr; void* body=nullptr; NiVector3* normal=nullptr; };
  struct RayRequest { NiVector3 from,to; UInt32 filter; bool skip; };
  struct RayOutputs { float* fraction; void* actor; void* owner; void* mat; void* body; void* normal; bool* complete; };
  bool ProbeGroundSelected(Context,const GroundRequest& q,const GroundOutputs& o) {
   assert(q.ignoreA==PlayerCharacter::singleton&&q.ignoreB->refID==3);
   assert(q.policy->parkedSupport&&q.policy->ignoreWater);
   *o.height=groundZ;*o.normal={0,0,1};return groundAvailable;
  }
  bool ProbeWaterHeight(const NiVector3&,TESObjectCELL* cell,float& height) {
   assert(cell&&cell->attached);height=dry?-FLT_MAX:5;return !dry;
  }
  bool ProbeRay(Context,const RayRequest&,const RayOutputs& o) { *o.complete=true;return pathBlocked; }
 }
 namespace RideNavigationAccess { SceneQueries::Context RayContext(){return{};} SceneQueries::Context GroundContext(){return{};} }
 namespace HopperArrivalQuery { bool Clear(const NiVector3& g,float half,float height,UInt32 id) {
  assert(id==3);++clearQueries;lastHalf=half;lastHeight=height;
  return !blocked&&g.y>=clearFromY&&g.y<=clearToY&&height<=clearHeight;
 } }
}
namespace FlightShell { struct Vec3 { float x=0,y=0,z=0; }; }
namespace FlightQuery { bool ReadShapeAabb(TESObjectREFR* r,FlightShell::Vec3& lo,FlightShell::Vec3& hi,bool world) {
 assert(world);lo={r->position.x-28,r->position.y-28,r->position.z-2};
 hi={r->position.x+28,r->position.y+28,r->position.z+58};return shapeAvailable;
} }
'''

CASES = r'''
namespace World=Drivables::HopperGateWorld;
struct Fixture {
 TESWorldSpace source,dest; TESObjectCELL sourceCell,destCell; TESBoundObject hopperBase,doorBase;
 PlayerCharacter player; HighProcess process; PositionRequest request;
 std::unique_ptr<TESObjectREFR> hull=std::make_unique<TESObjectREFR>();
 std::unique_ptr<TESObjectREFR> door=std::make_unique<TESObjectREFR>();
 TESObjectREFR linked; ExtraTeleport::Data there,back; GridCellArray grid; TES tes;
 Fixture() {
  callback={};forms.clear();activated=moved=placed=oriented=0;
  shapeAvailable=driveReady=dry=groundAvailable=true;blocked=pathBlocked=false;clearFromY=-FLT_MAX;groundZ=0;
  clearToY=clearHeight=FLT_MAX;clearQueries=0;
  Drivables::profile={};source.refID=10;dest.refID=20;source.cell=&sourceCell;dest.cell=&destCell;
  sourceCell.worldSpace=&source;destCell.worldSpace=&dest;hopperBase.bound=true;doorBase.typeID=kFormType_TESObjectDOOR;
  player.refID=1;player.baseProcess=&process;player.parentCell=&sourceCell;player.position={0,0,2};
  hull->refID=3;hull->baseForm=&hopperBase;hull->parentCell=&sourceCell;hull->position={0,0,2};hull->rotation.z=-1.57079633f;
  door->refID=4;door->baseForm=&doorBase;door->parentCell=&sourceCell;door->persistentCell=&sourceCell;door->position={0,200,0};
  linked.refID=5;linked.baseForm=&doorBase;linked.parentCell=&destCell;linked.persistentCell=&destCell;
  there.linkedDoor=&linked;there.position={1000,1000,0};back.linkedDoor=door.get();
  door->teleport=&there;linked.teleport=&back;sourceCell.objectList.refs={hull.get(),door.get()};
  PlayerCharacter::singleton=&player;TES::singleton=&tes;tes.gridCellArray=&grid;
  forms={{1,&player},{3,hull.get()},{4,door.get()},{5,&linked}};
 }
 World::Gate gate() { World::Gate g;assert(World::Find(hull->refID,door->refID,g));return g; }
 void arrive() { player.parentCell=linked.parentCell?linked.parentCell:linked.persistentCell;player.position=there.position; }
 void queue() { auto* cell=linked.parentCell?linked.parentCell:linked.persistentCell;
  request.worldSpace=cell->worldSpace;request.position=there.position;request.cbArg=(UInt32)door.get();player.posRequest=&request; }
 void strip() {
  //vanilla falloutnv.esm: both persistent doors belong to thestripworldnew, cell0013b310
  source.refID=0x0013B308;linked.parentCell=linked.persistentCell=&sourceCell;
  forms.erase(4);forms.erase(5);door->refID=0x0016A150;linked.refID=0x0016A14F;
  forms[door->refID]=door.get();forms[linked.refID]=&linked;
  door->position={-71.91898f,-1615.0234f,1002.2822f};linked.position={-26.5027f,-836.405f,1019.0145f};
  there.position={-316,-800,1024};back.position={-272,-1776,1024};groundZ=1024;
  //the settled runtime attempt against 0016a150, before ordinary dismount
  hull->position={-309.1f,-1736.7f,1025.2f};hull->rotation.z=-89.5f*3.14159265f/180.0f;player.position=hull->position;
 }
};
int main() {
 { Fixture f;auto g=f.gate();assert(g.vehicleID==3&&g.doorID==4&&g.sourceWorldID==10&&g.destinationWorldID==20);
  assert(g.halfWidth>=36&&g.height>=165+128+2+4&&g.lift==2);assert(World::Eligible(g));
  f.there.position.x+=20;assert(!World::Eligible(g)); }
 { Fixture f;World::Gate g;assert(World::Find(3,0,g));assert(f.sourceCell.locks==0); }
 { Fixture f;World::Gate g;Drivables::profile.hopper=false;assert(!World::Find(3,4,g));
  Drivables::profile.hopper=true;Drivables::profile.livingMount=true;assert(!World::Find(3,4,g));
  Drivables::profile.livingMount=false;f.hull->persistent=false;assert(!World::Find(3,4,g)); }
 { Fixture f;World::Gate g;f.destCell.interior=true;assert(!World::Find(3,4,g));
  f.destCell.interior=false;f.dest.noTravel=true;assert(!World::Find(3,4,g)); }
 { Fixture f;f.strip();auto g=f.gate();assert(g.doorID==0x0016A150&&g.linkedDoorID==0x0016A14F);
  assert(g.sourceWorldID==0x0013B308&&g.destinationWorldID==0x0013B308);
  assert(World::Observe(g)==World::Observation::Source);
  assert(World::Activate(g)&&activated==1);assert(World::Observe(g)==World::Observation::Source);
  f.player.position.x+=80;f.player.position.z+=20;assert(World::Observe(g)==World::Observation::Source);
  f.queue();assert(World::Observe(g)==World::Observation::DoorRequest);
  f.player.posRequest=nullptr;assert(World::Observe(g)==World::Observation::Source);
  f.arrive();assert(World::Observe(g)==World::Observation::Destination);
  World::Arrival a;assert(World::FindArrival(g,false,a)&&a.fit==World::ArrivalFit::Clear&&a.clearance==g.height);
  NiVector3 point=a.position;float heading=a.heading;
  assert(World::Move(g,point,heading,false));assert(movedID==3&&World::Ready(g,point,false));
  assert(World::Place(g,point,heading,false,a.clearance));
  assert(World::Move(g,g.origin,g.originHeading,true));f.player.position=g.origin;
  assert(World::Observe(g)==World::Observation::Source&&World::Ready(g,g.origin,true)); }
 { Fixture f;f.linked.parentCell=f.linked.persistentCell=&f.sourceCell;
  f.door->position={0,100,0};f.there.position={0,300,0};f.linked.position={0,400,0};
  auto g=f.gate();assert(g.sourceWorldID==g.destinationWorldID);
  assert(World::Observe(g)==World::Observation::Source);
  f.player.position={80,0,20};assert(World::Observe(g)==World::Observation::Source);
  f.arrive();assert(World::Observe(g)==World::Observation::Destination);
  f.player.position={0,210,0};assert(World::Observe(g)==World::Observation::Destination);
  f.player.position={0,90,0};assert(World::Observe(g)==World::Observation::Source); }
 { Fixture f;auto g=f.gate();assert(World::Observe(g)==World::Observation::Source);f.queue();
  assert(World::Observe(g)==World::Observation::DoorRequest);f.request.cbArg=(UInt32)&f.linked;
  assert(World::Observe(g)==World::Observation::ForeignRequest);f.queue();f.request.fastTravelRef=&f.linked;
  assert(World::Observe(g)==World::Observation::ForeignRequest);f.request.fastTravelRef=nullptr;f.request.position.x+=50;
  assert(World::Observe(g)==World::Observation::ForeignRequest);f.player.posRequest=nullptr;
  assert(World::Observe(g)==World::Observation::Source);f.process.fadeType=4;f.process.unk3F0=(UInt32)f.door.get();
  assert(World::Observe(g)==World::Observation::DoorFade);f.process.unk3F0=(UInt32)&f.linked;
  assert(World::Observe(g)==World::Observation::ForeignRequest); }
 { Fixture f;auto g=f.gate();f.arrive();assert(World::Observe(g)==World::Observation::Destination);
  f.destCell.attached=false;assert(World::Observe(g)==World::Observation::Loading);f.destCell.attached=true;
  f.player.position.x+=2000;assert(World::Observe(g)==World::Observation::Elsewhere);
  f.player.dead=true;assert(World::Observe(g)==World::Observation::Dead); }
 { Fixture f;auto g=f.gate();f.player.byte64C=false;assert(!World::Activate(g)&&activated==0);
  f.player.byte64C=true;callback=[&](){forms.erase(4);f.door.reset();forms.erase(3);f.hull.reset();};
  assert(World::Activate(g));assert(activated==1); }
 { Fixture f;auto g=f.gate();f.arrive();World::Arrival a;clearFromY=1270;
  assert(World::FindArrival(g,false,a));NiVector3 p=a.position;float h=a.heading;assert(p.y>=1270&&p.z==6);
  assert(lastHalf>=36&&lastHeight>=200);assert(World::Move(g,p,h,false));assert(moved==1&&movedID==3);
  assert(World::Ready(g,p,false));blocked=true;assert(!World::Place(g,p,h,false,a.clearance)&&placed==0);
  blocked=false;assert(World::Place(g,p,h,false,a.clearance)&&placed==1);
  f.hull->position.x+=100;assert(!World::Ready(g,p,false)); }
 { Fixture f;auto g=f.gate();f.arrive();World::Arrival a;
  blocked=true;assert(!World::FindArrival(g,false,a)&&a.fit==World::ArrivalFit::None);blocked=false;
  dry=false;assert(!World::FindArrival(g,false,a));assert(!World::FindArrival(g,true,a));
  dry=true;groundAvailable=false;assert(!World::FindArrival(g,true,a));groundAvailable=true;
  f.dest.missingFootprintCell=true;assert(!World::FindArrival(g,true,a));f.dest.missingFootprintCell=false;
  pathBlocked=true;assert(!World::FindArrival(g,false,a)); }
 { Fixture f;auto g=f.gate();f.arrive();World::Arrival a;clearToY=900;
  //everything ahead of the arriving player is blocked, the search turns behind the door marker
  assert(World::FindArrival(g,false,a)&&a.fit==World::ArrivalFit::Clear&&a.position.y<=900);
  assert(a.clearance==g.height&&a.heading==f.player.rotation.z); }
 { Fixture f;auto g=f.gate();f.arrive();World::Arrival a;clearHeight=g.height-1;
  //an arch over every candidate leaves only the rider's envelope touching
  assert(World::FindArrival(g,false,a)&&a.fit==World::ArrivalFit::Hull);
  assert(a.clearance==g.height-128&&a.clearance>4);
  assert(World::Move(g,a.position,a.heading,false)&&World::Place(g,a.position,a.heading,false,a.clearance));
  assert(!World::Place(g,a.position,a.heading,false,g.height)); }
 { Fixture f;auto g=f.gate();f.arrive();World::Arrival a;blocked=true;
  //the volume touches everywhere, only the last resort places on ground support
  assert(!World::FindArrival(g,false,a));assert(World::FindArrival(g,true,a)&&a.fit==World::ArrivalFit::Support);
  assert(a.clearance==0);assert(World::Move(g,a.position,a.heading,false));
  clearQueries=0;assert(World::Place(g,a.position,a.heading,false,a.clearance)&&clearQueries==0); }
 { Fixture f;auto g=f.gate();f.arrive();World::Arrival a;blocked=true;pathBlocked=true;
  //support behind a wall is still better than leaving the Hopper in the other world
  assert(World::FindArrival(g,true,a)&&a.fit==World::ArrivalFit::Support&&a.clearance==0); }
 { Fixture f;auto g=f.gate();f.arrive();f.hull->parentCell=&f.destCell;f.hull->position={1000,1200,6};
  f.door->parentCell=nullptr;f.sourceCell.attached=false;
  assert(World::Move(g,g.origin,g.originHeading,true));assert(movedID==3&&f.hull->parentCell==&f.sourceCell);
  assert(f.hull->position.x==g.origin.x&&f.hull->position.y==g.origin.y);f.hull->loaded=false;
  assert(World::Orient(g,g.originHeading));assert(fabs(f.hull->rotation.z+1.57079633f)<.001f);
  assert(!World::Ready(g,g.origin,true)); }
 { Fixture f;auto g=f.gate();assert(World::Place(g,g.origin,g.originHeading,true,g.height)); }
 { Fixture f;f.hull->position.z=10;auto g=f.gate();assert(World::Place(g,g.origin,g.originHeading,true,g.height)); }
 { Fixture f;auto g=f.gate();f.arrive();callback=[&](){forms.erase(3);f.hull.reset();};
  assert(World::Move(g,{1000,1200,6},0,false));assert(movedID==3); }
 std::puts("Hopper gate world contracts passed");
}
'''


def without_includes(path):
    return "\n".join(line for line in path.read_text().splitlines()
                     if not line.startswith("#include") and line != "#pragma once")


with tempfile.TemporaryDirectory(prefix="hopper-gate-world-") as temp:
    source = Path(temp) / "test.cpp"
    source.write_text(STUBS + without_includes(ROOT / "drivables/HorseGateTransitPolicy.h")
                      + without_includes(ROOT / "drivables/HopperGateWorld.h")
                      + without_includes(ROOT / "drivables/HopperGateWorld.cpp") + CASES)
    for name, flags in (("optimized", ["-O2"]), ("sanitized", ["-O1", "-g",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
        binary = Path(temp) / name
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags,
                        str(source), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

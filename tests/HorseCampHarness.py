"""Exercise the production camp observation and callback-free idle policies."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
havok = (ROOT / "internal/havok.h").read_text()
layer_start = havok.index("enum CollisionLayerTypes")
collision_layers = havok[layer_start:havok.index("};", layer_start) + 2]
source = "\n".join(line for line in (ROOT / "drivables/HorseCamp.cpp").read_text().splitlines()
                   if not line.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cfloat>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <vector>
#include <type_traits>
#include "drivables/HorseCamp.h"
#include "drivables/HorseCampPolicy.h"
#include "drivables/HorseHoofSurface.h"
#include "drivables/MaterialApi.h"
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
std::function<void(const char*)> callback;
std::vector<std::string> boundaries;
void Boundary(const char* label){boundaries.emplace_back(label);auto call=callback;if(call)call(label);}
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}const NiVector3& PS()const{return *this;}};
struct NiNode {} root,otherRoot;
struct TESObjectCELL;
struct CellMap {} cellMap,otherMap;
struct TESWorldSpace {CellMap* cellMap=&::cellMap;TESObjectCELL* GetCellAtPos(const NiVector3&);} space,otherSpace;
struct TESObjectLAND {float originX=0,originY=0;} land,otherLand;
struct TESObjectCELL {
 enum {kState_Attached=6};unsigned refID=7,loadingStage=6,cellFlags=0;
 TESWorldSpace* worldSpace=&space;TESObjectLAND* land=::std::addressof(::land);
 bool IsInterior()const{return (cellFlags&1)!=0;}
} cell,otherCell;
TESObjectCELL* mappedCell=&cell;
TESObjectCELL* TESWorldSpace::GetCellAtPos(const NiVector3&){auto* out=mappedCell;Boundary("cellmap");return out;}
constexpr unsigned kFormType_TESLandTexture=0x12;
struct TESForm {
 unsigned refID=42,typeID=0x24;bool reference=true,actor=true;
 bool GetIsReference(){bool result=reference;Boundary("reference");return result;}
 bool IsActor(){bool result=actor;Boundary("actor");return result;}
} base;
struct TESObjectREFR:TESForm {};
struct Actor:TESObjectREFR {
 bool disabled=false,deleted=false,dead=false;TESForm* baseForm=&base;
 TESObjectCELL* parentCell=&cell;NiNode* rootNode=&root;NiVector3 position={100,100,0};
 bool GetDisabled(){bool result=disabled;Boundary("disabled");return result;}
 bool IsDeleted()const{return deleted;}bool GetDead()const{return dead;}
 NiNode* GetRefNiNode()const{return rootNode;}
 float GetScale();
} horse,otherHorse;
struct TESLandTexture:TESForm {
 unsigned materialType=2;struct GrassList {bool empty=false;bool Empty()const{return empty;}}grasses;
} texture,otherTexture;
TESForm* target=&horse;TESForm* activeTexture=&texture;
TESForm* LookupForm(unsigned id){Boundary("lookup");return id==1?target:id==2?&otherHorse:id==texture.refID?activeTexture:nullptr;}
struct Havok {} havok,otherHavok;
struct bhkWorldM {Havok* refObject=&havok;static bhkWorldM* GetSingleton();} physics,otherPhysics;
bhkWorldM* activePhysics=&physics;bhkWorldM* bhkWorldM::GetSingleton(){return activePhysics;}
struct TES {TESWorldSpace* currentWrldspc=&space;TESObjectCELL* currentInterior=nullptr;static TES* GetSingleton();} tes,otherTES;
TES* activeTES=&tes;TES* TES::GetSingleton(){return activeTES;}
unsigned active=1;bool owned=true;HorseExperiencePolicy::State traits={3,3,3};
unsigned filters=0,grounds=0,waters=0,textures=0,filterGroup=0x12340000;float scale=1,groundHeight=0,waterHeight=-FLT_MAX;
bool groundHit=true,traceValid=true,waterHit=false;unsigned layer=13,owner=0;float normalZ=1;
float Actor::GetScale(){float result=scale;Boundary("scale");return result;}
template<class R,class T,class... A> R ThisCall(unsigned address,T* self,A... args){
 if constexpr(std::is_same_v<R,float>){
  static_assert(sizeof...(A)==0);assert(address==0x567400);assert(self==target);
  float result=scale;Boundary("scale");return result;
 }else{
  static_assert(std::is_same_v<R,TESLandTexture*>);static_assert(sizeof...(A)==1);
  assert(address==0x53A5E0);++textures;
  const NiVector3* values[]={args...};const auto& at=*values[0];auto* l=static_cast<TESObjectLAND*>(self);
  R result=at.x>=l->originX&&at.x<=l->originX+4096&&at.y>=l->originY&&at.y<=l->originY+4096
    ?static_cast<TESLandTexture*>(activeTexture):nullptr;
  Boundary("texture");return result;
 }
}
constexpr unsigned LAYER_CAMERAPICK=37,LAYER_TERRAIN=13;
namespace Drivables {
 struct Config {bool horseSocialInteractions=true;}s_cfgGlobal;
 namespace HorseAppearance {bool IsBase(unsigned id){return id==42;}}
 namespace HorseOwnership {
  unsigned ActiveHorseRefID(){return active;}
  bool IsStabled(unsigned id){return owned&&(id==1||id==2);}
  HorseExperiencePolicy::State Experience(unsigned){return traits;}
 }
 unsigned VehicleFilterInfo(TESObjectREFR* actor,UInt8 requested){
  assert(actor==target||actor==&otherHorse);assert(requested==LAYER_CAMERAPICK);
  ++filters;Boundary("filter");return filterGroup|requested;
 }
 unsigned logs=0;
 template<class... A>void Log(const char*,A...){++logs;}
}
#include "drivables/SceneQueries.h"
namespace Drivables::SceneQueries {
 bool ProbeGroundSelected(const Context& context,const GroundRequest& request,const GroundOutputs& out){
  ++grounds;assert(!context.driveBody&&!context.isVehicleBase&&request.ignoreA==target);
  assert(request.policy&&request.policy->above==24*scale&&request.policy->below==48*scale);
  assert(!out.material&&!out.landTextureID&&!out.materialKnown&&!out.body&&!out.normal&&!out.baseForm);
  *out.height=groundHeight;out.trace->valid=traceValid;out.trace->normal.z=normalZ;
  out.trace->layer=layer;out.trace->ownerRefID=owner;
  bool result=groundHit;Boundary("ground");return result;
 }
 bool ProbeWaterHeight(const NiVector3&,TESObjectCELL* c,float& result){
  ++waters;assert(c==horse.parentCell);result=waterHeight;bool hit=waterHit;Boundary("water");return hit;
 }
}
'''
fixture = fixture.replace("constexpr unsigned LAYER_CAMERAPICK=37,LAYER_TERRAIN=13;", collision_layers)
checks = r'''
using namespace Drivables::HorseCamp;
unsigned checks=0;
void Check(bool pass){++checks;assert(pass);}
void Init(){
 Drivables::logs=0;
 callback={};boundaries.clear();horse={};otherHorse={};target=&horse;horse.refID=1;otherHorse.refID=2;
 base={};cell={};otherCell={};land={};otherLand={};space={};otherSpace={};mappedCell=&cell;texture={};otherTexture={};texture.refID=99;
 texture.typeID=kFormType_TESLandTexture;otherTexture=texture;activeTexture=&texture;
 physics={};otherPhysics={};activePhysics=&physics;tes={};otherTES={};activeTES=&tes;
 active=1;owned=true;traits={3,3,3};Drivables::s_cfgGlobal={};
 filters=grounds=waters=textures=0;filterGroup=0x12340000;scale=1;groundHeight=0;waterHeight=-FLT_MAX;
 groundHit=traceValid=true;waterHit=false;layer=LAYER_TERRAIN;owner=0;normalZ=1;Reset();
}
void Tick(unsigned frames=40){for(unsigned i=0;i<frames;++i)Update(.1f,true);}
void NativePolicyChecks(){
 Init();Tick();Check(Read(1).forage&&Read(1).observed&&Read(1).landTextureID==99);
 Check(grounds<=3&&waters==grounds&&textures==grounds);
 Check(!Read(2).forage&&Read(2).personality==HorsePersonality::Kind::Steady);
 auto calls=boundaries.size();
 for(unsigned cycle=0;cycle<10000;++cycle){auto choice=Drivables::HorseCamp::Select(1,cycle,HorseIdlePolicy::kNoClip);Check(choice<=HorseIdlePolicy::kEat);Check(Delay(1,cycle,false)>=18);}
 Check(calls==boundaries.size());
 std::vector<std::function<void()>> unsuitable={
 []{texture.grasses.empty=true;},[]{texture.materialType=0;},[]{texture.materialType=5;},
 []{layer=1;},[]{owner=3;},[]{groundHit=false;},[]{traceValid=false;},[]{normalZ=.3f;},
 []{normalZ=NAN;},[]{groundHeight=100;},[]{groundHeight=NAN;},[]{waterHit=true;waterHeight=0;},
 []{activeTexture=nullptr;},[]{texture.typeID=1;},[]{land.originX=4096;},[]{land.originY=4096;},
 []{scale=NAN;},[]{scale=0;},[]{scale=11;},[]{horse.parentCell=nullptr;},[]{cell.loadingStage=3;},
 []{cell.cellFlags=1;},[]{cell.worldSpace=nullptr;},[]{cell.land=nullptr;},[]{horse.rootNode=nullptr;},
 []{horse.dead=true;},[]{horse.deleted=true;},[]{horse.disabled=true;},[]{horse.reference=false;},
 []{horse.actor=false;},[]{horse.baseForm=nullptr;},[]{base.refID=1;},[]{activeTES=nullptr;},
 []{tes.currentWrldspc=&otherSpace;},[]{tes.currentInterior=&cell;},[]{activePhysics=nullptr;},
 []{physics.refObject=nullptr;},[]{horse.position.z=NAN;},[]{mappedCell=nullptr;},[]{mappedCell=&otherCell;},[]{space.cellMap=nullptr;}
 };
 for(auto change:unsuitable){Init();change();Tick();Check(!Read(1).forage);
  for(unsigned i=0;i<200;++i)Check(Drivables::HorseCamp::Select(1,i,HorseIdlePolicy::kNoClip)<HorseIdlePolicy::kEat);}
 Init();texture.materialType=18;Tick();Check(Read(1).forage);
 Init();texture.refID=0x00143ABF;Tick();Check(!Read(1).forage);
 Init();horse.position.z=7525.211f;groundHit=false;Tick();
 Check(Read(1).reason==Reason::GroundMiss&&Read(1).groundGap==0&&Read(1).normalZ==0);
}
void CacheChecks(){
 std::vector<std::function<void()>> relocate={
 []{horse.position.x+=2;},[]{horse.position.y+=2;},[]{horse.position.z+=2;},
 []{horse.rootNode=&otherRoot;},[]{horse.parentCell=&otherCell;},[]{cell.worldSpace=&otherSpace;},
 []{cell.land=&otherLand;},[]{cell.cellFlags=1;},[]{cell.cellFlags=2;},[]{cell.loadingStage=3;},
 []{tes.currentWrldspc=&otherSpace;},[]{tes.currentInterior=&cell;},[]{activeTES=&otherTES;},
 []{activePhysics=&otherPhysics;},[]{physics.refObject=&otherHavok;},[]{target=&otherHorse;},
 []{horse.dead=true;},[]{horse.deleted=true;},[]{horse.baseForm=nullptr;},[]{base.refID=1;},
 []{horse.typeID=1;},[]{active=2;},[]{owned=false;},[]{Drivables::s_cfgGlobal.horseSocialInteractions=false;},[]{space.cellMap=&otherMap;}
 };
 for(auto change:relocate){Init();Tick();Check(Read(1).forage);unsigned count=grounds;change();Update(.01f,true);
  Check(!Read(1).forage);Check(grounds==count);}
 Init();Tick();Update(.01f,false);Check(!Read(1).current);Tick(10);Check(!Read(1).forage);
 Tick(10);Check(Read(1).forage);Update(1,true);Check(!Read(1).forage);
 Init();Tick();Update(NAN,true);Check(!Read(1).forage);
 Init();Tick();Reset();Check(!Read(1).forage);
}
void DiagnosticChecks(){
 Init();Tick();Check(Read(1).current&&Read(1).forage);auto count=boundaries.size();
 Update(0,false);auto paused=Read(1);
 Check(paused.active&&paused.observed&&paused.forage&&!paused.current&&paused.landTextureID==99);
 Check(boundaries.size()==count);
 for(unsigned cycle=0;cycle<1000;++cycle)Check(Drivables::HorseCamp::Select(1,cycle,HorseIdlePolicy::kNoClip)<HorseIdlePolicy::kEat);
 Check(boundaries.size()==count);Update(0,false);Check(Read(1).forage&&!Read(1).current);
 Update(.1f,true);Check(!Read(1).forage&&!Read(1).current);Tick(30);Check(Read(1).forage&&Read(1).current);
 Update(0,false);Reset();Check(!Read(1).observed&&!Read(1).forage&&!Read(1).current&&Read(1).landTextureID==0);
 Init();Tick();Update(0,false);active=2;Update(0,false);Check(!Read(1).forage&&!Read(2).forage);
 Init();Tick();Update(0,false);Drivables::s_cfgGlobal.horseSocialInteractions=false;Update(0,false);Check(!Read(1).forage);
}
void MutationChecks(){
 std::vector<std::string> steps={"lookup","reference","actor","disabled","scale","filter","ground","cellmap","water","texture"};
 std::vector<std::function<void()>> mutations={
 []{Reset();},[]{Update(.1f,true);},[]{active=2;},[]{owned=false;},
 []{Drivables::s_cfgGlobal.horseSocialInteractions=false;},[]{target=&otherHorse;},
 []{horse.rootNode=&otherRoot;},[]{cell.land=&otherLand;},[]{cell.worldSpace=&otherSpace;},
 []{cell.cellFlags=1;},[]{horse.position.x+=20;},[]{tes.currentWrldspc=&otherSpace;},
 []{physics.refObject=&otherHavok;},[]{horse.dead=true;}
 };
 for(const auto& step:steps)for(auto mutate:mutations){
  Init();Tick(10);bool fired=false;callback=[&](const char* name){if(!fired&&step==name){fired=true;mutate();}};
  Tick(10);callback={};Check(fired);Check(!Read(1).forage);
 }
 for(const char* step:{"texture","reference"}){
  Init();Tick(10);bool textureDone=false,fired=false;
  callback=[&](const char* name){if(std::string(name)=="texture")textureDone=true;
   if(textureDone&&!fired&&std::string(name)==step){fired=true;texture.grasses.empty=true;}};
  Tick(10);callback={};Check(fired);Check(!Read(1).forage);
 }
 Init();Tick(10);callback=[](const char* name){if(std::string(name)=="texture")activeTexture=&otherTexture;};
 Tick(10);callback={};Check(!Read(1).forage);
 Init();Tick(10);callback=[](const char* name){if(std::string(name)=="water")mappedCell=&otherCell;};
 Tick(10);callback={};Check(!Read(1).forage);
}
void PureChecks(){
 for(unsigned speed=1;speed<=5;++speed)for(unsigned endurance=1;endurance<=5;++endurance)for(unsigned nerve=1;nerve<=5;++nerve){
  HorseExperiencePolicy::State t; t.speed=speed;t.endurance=endurance;t.nerve=nerve;
  auto kind=HorsePersonality::FromTraits(t);auto saved=t;saved.bond=10000;saved.careCooldownMS=123;
  Check(HorsePersonality::FromTraits(saved)==kind);Check(HorsePersonality::AttentionSettle(kind)>=.35f);
  for(bool forage:{false,true})for(unsigned previous=0;previous<9;++previous)for(unsigned cycle=0;cycle<60;++cycle){
   auto clip=HorseCampPolicy::Select(t,cycle,previous,forage);Check(clip<(forage?5:4)&&clip!=previous);
   Check(HorseCampPolicy::Delay(t,cycle,false)>=12);Check(HorseCampPolicy::Delay(t,cycle,true)>=8);
  }
 }
 Init();Check(std::string(HorsePersonality::Name(HorseExperiencePolicy::State{5,2,2}))=="Curious");
 Check(std::string(HorsePersonality::Name(HorseExperiencePolicy::State{2,2,5}))=="Reserved");
 Check(std::string(HorsePersonality::Name(HorseExperiencePolicy::State{2,5,2}))=="Steady");
 for(bool enable:{false,true}){owned=false;Drivables::s_cfgGlobal.horseSocialInteractions=enable;
  for(unsigned i=0;i<1000;++i){Check(Delay(1,i,false)==HorseIdlePolicy::Delay(1,i,false));Check(Select(1,i,2)==HorseIdlePolicy::Select(1,i,2));}}
}

void SettlingChecks(){
 for(float hz:{30.0f,60.0f,144.0f}){
  Init();
  for(unsigned frame=0;frame<unsigned(hz*4);++frame){
   horse.position.z=(frame&1)?.002f:0;
   Update(1.0f/hz,true);
  }
  Check(Read(1).observed&&Read(1).forage);
  Check(grounds>=1&&grounds<=3);
  horse.position.x+=2;Update(1.0f/hz,true);Check(!Read(1).forage);
 }
 Init();
 for(unsigned frame=0;frame<240;++frame){horse.position.x+=.04f;Update(1.0f/60,true);}
 Check(!Read(1).forage&&grounds==0);
 //within-call mutation must still invalidate even below the inter-frame tolerance
 Init();Tick(10);bool fired=false;
 callback=[&](const char* step){if(!fired&&std::string(step)=="ground"){fired=true;horse.position.z+=.002f;}};
 Tick(10);callback={};Check(fired&&!Read(1).forage);
}
void ReasonChecks(){
 struct Case {std::function<void()> change;Reason reason;};
 std::vector<Case> cases={
  {[]{},Reason::Available},
  {[]{horse.disabled=true;},Reason::HorseUnavailable},
  {[]{cell.land=nullptr;},Reason::CellUnavailable},
  {[]{tes.currentWrldspc=&otherSpace;},Reason::WorldUnavailable},
  {[]{scale=0;},Reason::InvalidScale},
  {[]{filterGroup=0;},Reason::NoCollisionGroup},
  {[]{groundHit=false;},Reason::GroundMiss},
  {[]{layer=1;owner=17;normalZ=.8f;groundHeight=-3;},Reason::UnsupportedSurface},
  {[]{mappedCell=&otherCell;},Reason::CellMismatch},
  {[]{waterHit=true;waterHeight=0;},Reason::Water},
  {[]{activeTexture=nullptr;},Reason::NoTexture},
  {[]{texture.grasses.empty=true;},Reason::NoGrass},
  {[]{texture.materialType=0;},Reason::WrongMaterial},
  {[]{texture.refID=0x00143ABF;},Reason::Snow}
 };
 for(auto row:cases){
  Init();row.change();Tick();auto before=Read(1);Check(before.reason==row.reason);
  auto count=boundaries.size();Update(0,false);auto after=Read(1);
  Check(after.reason==row.reason&&!after.current);
  Check(std::string(ReasonText(after.reason))!="not sampled");
  Check(after.hitLayer==before.hitLayer&&after.hitOwnerID==before.hitOwnerID);
  Check(boundaries.size()==count);
  if(row.reason==Reason::UnsupportedSurface)Check(after.hitLayer==1&&after.hitOwnerID==17&&after.groundGap==3&&after.normalZ==.8f);
 }
 Init();Tick(10);Update(0,false);Check(Read(1).reason==Reason::Settling);
 Reset();Check(Read(1).reason==Reason::NotSampled);
}

void LoggingChecks(){
 Init();Tick();Check(Drivables::logs==2);
 auto previous=Drivables::logs;Tick(400);Check(Drivables::logs==previous);
 texture.grasses.empty=true;Tick();Check(Read(1).reason==Reason::NoGrass && Drivables::logs==previous+1);
 texture.grasses.empty=false;texture.materialType=0;Tick();
 Check(Read(1).reason==Reason::WrongMaterial && Drivables::logs==previous+2);
 previous=Drivables::logs;Tick(400);Check(Drivables::logs==previous);
 Init();horse.rootNode=nullptr;Tick(400);Check(Drivables::logs==1);
}
int main(){LoggingChecks();SettlingChecks();ReasonChecks();NativePolicyChecks();CacheChecks();DiagnosticChecks();MutationChecks();PureChecks();printf("horse camp: %u checks passed\n",checks);}
'''
with TemporaryDirectory(prefix="horse-camp-") as work:
    path = Path(work)
    (path / "fixture.cpp").write_text(fixture + source + checks)
    for flags in (("-O2",), ("-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer")):
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(path / "fixture.cpp"),
                        "-o", str(path / "camp")], check=True)
        subprocess.run([str(path / "camp")], check=True)

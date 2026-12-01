"""Exercise the production rain adapter against explicit native scene contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = "\n".join(line for line in (ROOT / "drivables/HorseCoatWeather.cpp").read_text().splitlines()
                   if not line.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <vector>
#include <type_traits>
#include "drivables/HorseCoatWeather.h"
using UInt32=unsigned long;using UInt8=unsigned char;using SInt32=int;
std::function<void(const char*)> callback;
std::vector<std::string> boundaries;
void Boundary(const char* name){boundaries.emplace_back(name);auto call=callback;if(call)call(name);}
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiNode {} root,otherRoot;
struct TESWorldSpace {} space,otherSpace;
struct TESObjectCELL {
 enum {kState_Attached=6,kCellFlag_IsInterior=1};unsigned refID=7,loadingStage=6,cellFlags=0;
 TESWorldSpace* worldSpace=&space;bool IsInterior()const{return (cellFlags&1)!=0;}
} cell,otherCell,centre;
struct TESForm {
 unsigned refID=42;bool reference=true,actor=true;
 bool GetIsReference(){bool out=reference;Boundary("reference");return out;}
 bool IsActor(){bool out=actor;Boundary("actor");return out;}
} base;
struct TESObjectREFR:TESForm {};
struct Actor:TESObjectREFR {
 bool disabled=false,deleted=false,dead=false;TESForm* baseForm=&base;
 TESObjectCELL* parentCell=&cell;NiNode* rootNode=&root;NiVector3 position;
 bool GetDisabled(){bool out=disabled;Boundary("disabled");return out;}
 bool IsDeleted()const{return deleted;}bool GetDead()const{return dead;}
 NiNode* GetRefNiNode()const{return rootNode;}
} horse,secondHorse;
TESForm* target=&horse;
TESForm* LookupForm(unsigned id){Boundary("lookup");return id==1?target:id==2?&secondHorse:nullptr;}
struct TESWeather {unsigned flags=0;float start=.2f,end=.8f;} currentWeather,priorWeather;
struct Sky {
 TESWeather* currWeather=&currentWeather;TESWeather* transWeather=nullptr;float weatherPercent=1;
 bool playerUnderwater=false;static Sky* Get();
} sky,otherSky;
Sky* activeSky=&sky;Sky* Sky::Get(){return activeSky;}
struct hkReferencedObject {} havok,otherHavok;
struct bhkWorldM {hkReferencedObject* refObject=&havok;static bhkWorldM* GetSingleton();} physics,otherPhysics;
bhkWorldM* activePhysics=&physics;bhkWorldM* bhkWorldM::GetSingleton(){return activePhysics;}
struct GridCellArray {unsigned gridSize=5;TESObjectCELL** gridCells=nullptr;} grid,otherGrid;
struct TES {
 TESObjectCELL* currentInterior=nullptr;TESWorldSpace* currentWrldspc=&space;
 GridCellArray* gridCellArray=&grid;static TES* GetSingleton();
} tes,otherTES;
TES* activeTES=&tes;TES* TES::GetSingleton(){return activeTES;}
struct Setting {struct {unsigned uint=5;}data;} setting;
const std::uintptr_t kINIS_uGridsToLoad_General=reinterpret_cast<std::uintptr_t>(&setting);
unsigned rainCalls=0,gridCalls=0,rayCalls=0,filterCalls=0;
bool invalidGridResult=false;float resultFraction=.4f;bool resultHit=false,resultComplete=true;
unsigned resultActor=0,filterInfo=0x12340026;
NiVector3 rayFrom,rayTo;
template<class R,class T,class... A> R ThisCall(unsigned address,T* self,A... args){
 if constexpr(std::is_same_v<R,bool>){
  static_assert(sizeof...(A)==0);assert(address==0x59E950);assert(self==activeSky);++rainCalls;
  auto* s=static_cast<Sky*>(self);
  bool rain=(s->currWeather&&(s->currWeather->flags&4)&&s->weatherPercent>s->currWeather->start)
    ||(s->transWeather&&(s->transWeather->flags&4)&&s->weatherPercent<s->transWeather->end);
  Boundary("rain");return rain;
 }else{
  static_assert(std::is_same_v<R,TESObjectCELL**>);static_assert(sizeof...(A)==2);
  assert(address==0x4BA490);++gridCalls;unsigned values[]={args...};
  auto* g=static_cast<GridCellArray*>(self);
  assert(values[0]==setting.data.uint/2&&values[1]==setting.data.uint/2);
  R result=invalidGridResult?nullptr:&g->gridCells[values[0]*g->gridSize+values[1]];
  Boundary("grid");return result;
 }
}
constexpr unsigned LAYER_PATHPICK=38;
namespace Drivables {
 namespace HorseAppearance {bool IsBase(unsigned id){return id==42;}}
 unsigned VehicleFilterInfo(TESObjectREFR* actor,UInt8 layer){
  assert(actor==target||actor==&secondHorse);assert(layer==LAYER_PATHPICK);
  ++filterCalls;unsigned result=filterInfo;Boundary("filter");return result;
 }
}
#include "drivables/SceneQueries.h"
namespace Drivables::SceneQueries {
 bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& output){
  ++rayCalls;assert(!context.driveBody&&!context.isVehicleBase&&!request.skipDriveBody);
  assert(request.filterInfo==filterInfo&&(request.filterInfo&0x7F)==LAYER_PATHPICK);
  rayFrom=request.from;rayTo=request.to;
  assert(!output.owner&&!output.material&&!output.body&&!output.normal);
  *output.fraction=resultFraction;*output.actorRefID=resultActor;*output.complete=resultComplete;
  bool result=resultHit;Boundary("ray");return result;
 }
}
'''
checks = r'''
using namespace Drivables::HorseCoatWeather;
TESObjectCELL* cells[961]={};
void Init(){
 callback={};boundaries.clear();horse={};secondHorse={};target=&horse;horse.refID=1;secondHorse.refID=2;
 base={};cell={};otherCell={};centre={};centre.refID=8;otherCell.refID=9;
 grid={};otherGrid={};grid.gridCells=cells;
 for(auto& c:cells)c=&centre;
 tes={};otherTES={};activeTES=&tes;sky={};otherSky={};activeSky=&sky;
 currentWeather={};priorWeather={};physics={};otherPhysics={};activePhysics=&physics;
 setting={};rainCalls=gridCalls=rayCalls=filterCalls=0;invalidGridResult=false;
 resultFraction=.4f;resultHit=false;resultComplete=true;resultActor=0;filterInfo=0x12340026;
}
void RainChecks(){
 Init();assert(!Raining()&&rainCalls==1);
 currentWeather.flags=4;sky.weatherPercent=.1f;assert(!Raining());
 sky.weatherPercent=.3f;assert(Raining());sky.weatherPercent=1;assert(Raining());
 currentWeather.flags=5;assert(Raining());
 currentWeather.flags=0;priorWeather.flags=4;sky.transWeather=&priorWeather;sky.weatherPercent=.5f;assert(Raining());
 sky.weatherPercent=.9f;assert(!Raining());priorWeather.flags=8;assert(!Raining());
 sky.transWeather=nullptr;currentWeather.flags=4;sky.playerUnderwater=true;assert(Raining());
 activeSky=nullptr;unsigned before=rainCalls;assert(!Raining()&&rainCalls==before);
 for(const char* change:{"sky","tes","world","reenter"}){
  Init();currentWeather.flags=4;
  callback=[&](const char* n){if(std::string(n)!="rain")return;
   if(std::string(change)=="sky")activeSky=&otherSky;
   else if(std::string(change)=="tes")activeTES=&otherTES;
   else if(std::string(change)=="world")tes.currentWrldspc=&otherSpace;
   else {assert(!Raining());assert(Probe(1,1)==Exposure::Unknown);}
  };assert(!Raining());
 }
}
void ContextChecks(){
 Init();currentWeather.flags=4;assert(Raining());unsigned revision=ContextRevision();
 sky.weatherPercent=.5f;assert(Raining()&&ContextRevision()==revision);
 sky.playerUnderwater=true;assert(Raining()&&ContextRevision()==revision);
 for(unsigned change=0;change<18;change++){
  Init();currentWeather.flags=priorWeather.flags=4;assert(Raining());revision=ContextRevision();
  switch(change){
   case 0:activeTES=&otherTES;break;case 1:tes.currentWrldspc=&otherSpace;break;
   case 2:tes.currentInterior=&otherCell;break;case 3:activeSky=&otherSky;break;
   case 4:sky.currWeather=&priorWeather;break;case 5:sky.transWeather=&priorWeather;break;
   case 6:activePhysics=&otherPhysics;break;case 7:physics.refObject=&otherHavok;break;
   case 8:tes.gridCellArray=&otherGrid;break;case 9:grid.gridCells=nullptr;break;
   case 10:grid.gridSize=7;break;case 11:setting.data.uint=7;break;case 12:activeSky=nullptr;break;
   case 13:cells[12]=&otherCell;break;case 14:centre.loadingStage=4;break;
   case 15:centre.cellFlags=1;break;case 16:centre.worldSpace=&otherSpace;break;
   case 17:centre.refID=123;break;
  }
  Raining();assert(ContextRevision()!=revision);revision=ContextRevision();
  Raining();assert(ContextRevision()==revision);
 }
 for(unsigned change=0;change<8;change++){
  Init();currentWeather.flags=4;assert(Raining());revision=ContextRevision();
  callback=[&](const char* n){if(std::string(n)!="rain")return;
   switch(change){
    case 0:sky.currWeather=&priorWeather;break;case 1:sky.transWeather=&priorWeather;break;
    case 2:sky.weatherPercent=.5f;break;case 3:physics.refObject=&otherHavok;break;
    case 4:tes.currentInterior=&otherCell;break;case 5:grid.gridCells=nullptr;break;
    case 6:activeSky=nullptr;break;case 7:setting.data.uint=7;break;
   }
  };assert(!Raining());
  if(change!=2)assert(ContextRevision()!=revision);
 }
 Init();auto* allocated=new Sky(sky);activeSky=allocated;currentWeather.flags=4;
 callback=[&](const char* n){if(std::string(n)=="rain"){activeSky=&otherSky;delete allocated;}};
 assert(!Raining());
 Init();sky.weatherPercent=NAN;assert(!Raining()&&!rainCalls);
}
void AdmissionChecks(){
 Init();assert(Probe(1,1)==Exposure::Open&&rayCalls==1);assert(rayFrom.z==110&&rayTo.z-rayFrom.z==4096);
 resultHit=true;assert(Probe(1,2)==Exposure::Covered&&rayFrom.z==220);
 resultHit=false;secondHorse.parentCell=&otherCell;assert(Probe(2,1)==Exposure::Open);
 Init();cell.cellFlags=1;assert(Probe(1,1)==Exposure::Covered&&!rayCalls&&!gridCalls);
 for(float scale:{0.f,-1.f,11.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
  Init();assert(Probe(1,scale)==Exposure::Unknown&&!rayCalls);
 }
 for(unsigned i=0;i<25;i++){
  Init();switch(i){
   case 0:target=nullptr;break;case 1:horse.reference=false;break;case 2:horse.actor=false;break;
   case 3:horse.disabled=true;break;case 4:horse.deleted=true;break;case 5:horse.dead=true;break;
   case 6:horse.rootNode=nullptr;break;case 7:horse.parentCell=nullptr;break;
   case 8:cell.loadingStage=5;break;case 9:cell.worldSpace=&otherSpace;break;
   case 10:activeTES=nullptr;break;case 11:tes.currentInterior=&otherCell;break;
   case 12:tes.currentWrldspc=nullptr;break;case 13:tes.gridCellArray=nullptr;break;
   case 14:activePhysics=nullptr;break;case 15:physics.refObject=nullptr;break;
   case 16:cells[12]=nullptr;break;case 17:centre.loadingStage=5;break;
   case 18:centre.worldSpace=&otherSpace;break;case 19:centre.cellFlags=1;break;
   case 20:setting.data.uint=7;break;case 21:grid.gridCells=nullptr;break;
   case 22:activeSky=nullptr;break;case 23:base.refID=99;break;case 24:horse.position.z=NAN;break;
  }assert(Probe(1,1)==Exposure::Unknown&&!rayCalls);
 }
 for(unsigned size:{0u,2u,32u,1000000u}){Init();grid.gridSize=setting.data.uint=size;assert(Probe(1,1)==Exposure::Unknown&&!rayCalls);}
 Init();grid.gridSize=setting.data.uint=7;assert(Probe(1,1)==Exposure::Open);
 Init();invalidGridResult=true;assert(Probe(1,1)==Exposure::Unknown&&!rayCalls);
 Init();filterInfo=LAYER_PATHPICK;assert(Probe(1,1)==Exposure::Unknown&&!rayCalls);
 Init();resultComplete=false;assert(Probe(1,1)==Exposure::Unknown&&rayCalls==1);
 Init();resultActor=1;resultHit=true;assert(Probe(1,1)==Exposure::Unknown);
 Init();resultActor=2;resultHit=true;assert(Probe(1,1)==Exposure::Unknown);
 for(float fraction:{-1.f,2.f,NAN,INFINITY}){Init();resultHit=true;resultFraction=fraction;assert(Probe(1,1)==Exposure::Unknown);}
}
void MutationChecks(){
 for(const char* site:{"grid","filter","ray"})for(unsigned mutation=0;mutation<15;++mutation){
  Init();bool changed=false;
  callback=[&](const char* n){if(changed||std::string(n)!=site)return;changed=true;
   switch(mutation){
    case 0:horse.rootNode=&otherRoot;break;case 1:horse.parentCell=&otherCell;break;
    case 2:horse.position.x+=1;break;case 3:horse.dead=true;break;
    case 4:target=&secondHorse;break;case 5:cell.worldSpace=&otherSpace;break;
    case 6:tes.currentWrldspc=&otherSpace;break;case 7:activeTES=&otherTES;break;
    case 8:activeSky=&otherSky;break;case 9:activePhysics=&otherPhysics;break;
    case 10:physics.refObject=&otherHavok;break;case 11:tes.currentInterior=&otherCell;break;
    case 12:tes.gridCellArray=&otherGrid;break;case 13:base.refID=99;break;
    case 14:cells[12]=nullptr;break;
   }
  };assert(Probe(1,1)==Exposure::Unknown&&changed);
 }
 Init();assert(Probe(1,1)==Exposure::Open);unsigned count=boundaries.size();
 for(unsigned at=0;at<count;at++){
  Init();unsigned index=0;bool entered=false;
  callback=[&](const char*){if(index++!=at)return;entered=true;assert(Probe(2,1)==Exposure::Unknown);assert(!Raining());};
  assert(Probe(1,1)==Exposure::Unknown&&entered);
  callback={};assert(Probe(1,1)==Exposure::Open);
 }
 printf("coat weather: reentry canceled at all %u native boundaries\n",count);
 for(const char* site:{"reference","actor","disabled","filter","ray"}){
  Init();auto* allocated=new Actor(horse);target=allocated;bool freed=false;
  callback=[&](const char* n){if(freed||std::string(n)!=site)return;freed=true;target=nullptr;delete allocated;};
  assert(Probe(1,1)==Exposure::Unknown&&freed);
 }
 Init();auto** allocated=new TESObjectCELL*[25];for(unsigned i=0;i<25;i++)allocated[i]=&centre;
 grid.gridCells=allocated;bool freed=false;
 callback=[&](const char* n){if(freed||std::string(n)!="grid")return;freed=true;grid.gridCells=cells;delete[] allocated;};
 assert(Probe(1,1)==Exposure::Unknown&&freed);
 for(unsigned change=0;change<4;change++){
  Init();bool queried=false,changed=false;
  callback=[&](const char* n){
   if(std::string(n)=="ray")queried=true;
   if(!queried||changed||std::string(n)!="lookup")return;changed=true;
   if(change==0)tes.currentWrldspc=&otherSpace;
   else if(change==1)cells[12]=&otherCell;
   else if(change==2)centre.loadingStage=4;
   else sky.currWeather=&priorWeather;
  };assert(Probe(1,1)==Exposure::Unknown&&changed);
 }
}
int main(){RainChecks();ContextChecks();AdmissionChecks();MutationChecks();Init();
 puts("coat weather: native transition predicate, per-horse admission, one bounded ray, missing-world rejection, actor exclusion and scene/global lifetime checks passed");}
'''
with TemporaryDirectory(prefix="horse-coat-weather-") as tmp:
    cpp, exe = Path(tmp) / "weather.cpp", Path(tmp) / "weather"
    cpp.write_text(fixture + source + checks)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

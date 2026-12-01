#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <map>
#include <vector>
#include <functional>
#include "../drivables/RoadsideSignProfiles.h"
#include "../drivables/RoadsideStreetPlacements.h"
#define _stricmp strcasecmp
constexpr unsigned kFormType_TESObjectREFR=0x3A,kFormType_TESObjectSTAT=0x20,kFormType_BGSMovableStatic=0x22;
constexpr unsigned kAddr_PlaceAtMe=0x5C4B30;
struct NiVector3 {float x=0,y=0,z=0;};
struct Cell {bool attached=true;};
struct TESForm {
 unsigned typeID=kFormType_TESObjectSTAT,refID=0;const char* name=nullptr;
 const char* GetEditorID(){return name;}
};
struct TESObjectSTAT:TESForm {
 struct Model {const char* path=nullptr;const char* GetModelPath(){return path;}} model;
};
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;Cell* parentCell=nullptr;NiVector3 position,rotation;float scale=1;
 bool deleted=false,disabled=false;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
static std::map<unsigned,TESForm*> forms;
static std::vector<TESObjectREFR*> loaded;
static std::vector<TESObjectREFR*> spawned;
static bool interior=false;
static unsigned places=0,deletes=0,nextID=0xFF000100;
static std::function<void()> onPlace;
static void Log(const char* f,...){(void)f;}
static TESForm* LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
static void DeleteTemporaryReference(TESObjectREFR* r){
 assert((r->refID>>24)==0xFF && r->baseForm->typeID==kFormType_TESObjectSTAT);
 ++deletes;r->deleted=true;forms.erase(r->refID);
}
template<class T> T CdeclCall(unsigned address,TESObjectREFR* at,TESForm* base,int count,int distance,int direction,float health){
 assert(address==kAddr_PlaceAtMe && count==1 && !distance && !direction && health==0.0f);
 assert(base->typeID==kFormType_TESObjectSTAT && at->baseForm && at->baseForm->typeID==kFormType_TESObjectSTAT);
 auto kept=new TESObjectREFR;kept->typeID=kFormType_TESObjectREFR;kept->refID=nextID++;kept->baseForm=base;
 kept->parentCell=at->parentCell;kept->position=at->position;kept->rotation=at->rotation;
 forms[kept->refID]=kept;loaded.push_back(kept);spawned.push_back(kept);++places;
 if(onPlace){auto call=onPlace;onPlace=nullptr;call();}
 return kept;
}
template<class Visit> static bool ForEachLoadedRef(Visit&& visit){
 if(interior)return false;
 for(auto ref:loaded)if(ref->parentCell && ref->parentCell->attached)visit(ref);
 return true;
}
static bool Attached(TESObjectREFR* ref){return ref->parentCell && ref->parentCell->attached;}
#define ROADSIDE_REMAINS_TEST
#include "../drivables/RoadsideRemains.cpp"

using namespace Drivables;
static const RoadsideSigns::Profile* track=nullptr;
static TESObjectSTAT railBase,bedBase,bed132Base;
static Cell cellA,cellB;
static unsigned railA=0,railB=0;
static const RoadsideSigns::Profile* track132=nullptr;
static TESObjectREFR sourceA,sourceB;
static void World(){
 forms.clear();loaded.clear();for(auto r:spawned)delete r;spawned.clear();
 places=deletes=0;interior=false;onPlace=nullptr;cellA.attached=cellB.attached=true;
 railBase.refID=track->baseID;railBase.name="RRSign";railBase.model.path=track->sourcePath;
 bedBase.refID=(0x2Fu<<24)|track->keptLow;bedBase.name=track->keptMarker;
 bed132Base.refID=(0x2Fu<<24)|track132->keptLow;bed132Base.name=track132->keptMarker;
 forms[railBase.refID]=&railBase;forms[bedBase.refID]=&bedBase;forms[bed132Base.refID]=&bed132Base;
 unsigned ids[]={railA,railB};TESObjectREFR* refs[]={&sourceA,&sourceB};Cell* cells[]={&cellA,&cellB};
 for(int i=0;i<2;++i){
  auto r=refs[i];*r=TESObjectREFR();r->typeID=kFormType_TESObjectREFR;r->refID=ids[i];r->baseForm=&railBase;
  r->parentCell=cells[i];r->position={-44685.6f+i*600,-12981.5f,6479.2f};r->rotation={0,0,.44f};
  forms[r->refID]=r;loaded.push_back(r);
 }
 RoadsideRemains::Reset();
}
static unsigned LiveBeds(const TESObjectREFR& source){
 unsigned n=0;
 for(auto r:spawned)if(!r->deleted && r->position.x==source.position.x && r->position.y==source.position.y)++n;
 return n;
}
static void Sweep(){RoadsideRemains::Update(.016f,0x2F);}

int main(){
 for(const auto& p:RoadsideSigns::profiles)if(p.keptLow && p.scale==1.0f)track=&p;
 for(const auto& p:RoadsideSigns::profiles)if(p.keptLow && std::fabs(p.scale-1.32f)<.001f)track132=&p;
 assert(track && track->baseID==0x000CCF68 && !strcmp(track->keptMarker,"DrvRoadsideRRSignPost"));
 assert(track132 && !strcmp(track132->keptMarker,"DrvRoadsideRRSignPost132"));
 unsigned kept=0;for(const auto& p:RoadsideSigns::profiles)kept+=p.keptLow!=0;assert(kept==3);
 for(const auto& s:RoadsideSigns::streetPlacements)if(s.baseID==0x000CCF68){if(!railA)railA=s.refID;else if(!railB)railB=s.refID;}
 assert(railA && railB);

 World();
 assert(RoadsideRemains::Ready(*track,0x2F) && !RoadsideRemains::Ready(*track,0xFF) && !RoadsideRemains::Ready(*track,0x30));
 bedBase.name="Other";assert(!RoadsideRemains::Ready(*track,0x2F));bedBase.name=track->keptMarker;
 bedBase.typeID=kFormType_BGSMovableStatic;assert(!RoadsideRemains::Ready(*track,0x2F));bedBase.typeID=kFormType_TESObjectSTAT;

 //strike: bed at the exact source pose before the source is disabled, then the sweep keeps it
 World();Sweep();assert(!places && !deletes);
 assert(RoadsideRemains::Place(&sourceA,*track,0x2F) && places==1);
 auto bed=spawned.back();
 assert(bed->baseForm==&bedBase && bed->position.x==sourceA.position.x && bed->position.z==sourceA.position.z && bed->rotation.z==sourceA.rotation.z);
 sourceA.disabled=true;
 RoadsideRemains::Reset();Sweep();assert(places==1 && !deletes && LiveBeds(sourceA)==1);

 //save then load: the saved bed comes back with the disabled source and is adopted, not duplicated
 RoadsideRemains::Reset();Sweep();Sweep();assert(places==1 && !deletes);

 //a save from before beds existed: a disabled approved source gets its bed on the first sweep
 World();sourceA.disabled=true;Sweep();assert(places==1 && LiveBeds(sourceA)==1 && !LiveBeds(sourceB));

 //source restored by a reset, console enable or reload: the bed goes with it
 sourceA.disabled=false;RoadsideRemains::Reset();Sweep();assert(deletes==1 && !LiveBeds(sourceA) && places==1);

 //throttled: no sweep inside the interval in the same cell, a cell change or reset forces one
 World();Sweep();sourceA.disabled=true;Sweep();assert(!places);
 RoadsideRemains::Update(1.1f,0x2F);assert(places==1);
 sourceA.disabled=false;PlayerCharacter::GetSingleton()->parentCell=&cellB;Sweep();assert(deletes==1);
 PlayerCharacter::GetSingleton()->parentCell=nullptr;

 //duplicates, orphans and foreign copies
 World();sourceA.disabled=true;Sweep();
 RoadsideRemains::Place(&sourceA,*track,0x2F);assert(places==2);
 RoadsideRemains::Reset();Sweep();assert(deletes==1 && LiveBeds(sourceA)==1);
 RoadsideRemains::Place(&sourceB,*track,0x2F);
 sourceB.deleted=true;forms.erase(sourceB.refID);RoadsideRemains::Reset();Sweep();assert(deletes==2 && !LiveBeds(sourceB));
 auto stray=spawned.back();assert(stray->deleted);

 //a source whose base model a mod swapped is not ours: its bed is removed and none is placed
 World();sourceA.disabled=true;Sweep();assert(places==1);
 railBase.model.path="other.nif";RoadsideRemains::Reset();Sweep();assert(deletes==1 && places==1);

 //interior or a detached cell: nothing is placed or removed
 World();sourceA.disabled=true;interior=true;Sweep();assert(!places && !deletes);
 interior=false;cellA.attached=false;RoadsideRemains::Reset();Sweep();assert(!places && !deletes);
 cellA.attached=true;RoadsideRemains::Reset();Sweep();assert(places==1);
 RoadsideRemains::Reset();cellA.attached=false;sourceA.disabled=false;Sweep();assert(!deletes);

 //reentry from the placement callback is refused
 World();sourceA.disabled=true;sourceB.disabled=true;
 onPlace=[]{assert(!RoadsideRemains::Place(&sourceB,*track,0x2F));RoadsideRemains::Reset();RoadsideRemains::Update(5,0x2F);};
 Sweep();assert(places==2 && LiveBeds(sourceA)==1 && LiveBeds(sourceB)==1);
 Sweep();assert(places==2 && !deletes);

 //a scaled source is kept with the remainder built at its scale, an unbuilt scale gets none
 World();sourceA.scale=1.32f;sourceA.disabled=true;Sweep();assert(places==1 && spawned.back()->baseForm==&bed132Base);
 World();sourceA.scale=1.1f;sourceA.disabled=true;Sweep();assert(!places);

 for(auto r:spawned)delete r;spawned.clear();
 puts("roadside remains PASS: per-scale remainder, strike placement at the source pose, save/load adoption without duplicates, pre-feature saves, restore/delete/model-swap removal, throttle, interior and detached cells, reentry");
}

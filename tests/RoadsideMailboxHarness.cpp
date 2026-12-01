#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <map>
#include <limits>
#include "../drivables/RoadsideFx.h"
using UInt32=unsigned;
#define _stricmp strcasecmp
constexpr unsigned kFormType_TESObjectREFR=0x3A,kFormType_TESObjectCONT=0x1B,kFormType_BGSMovableStatic=0x22;
struct NiVector3 {float x,y,z;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct Model {const char* path="drivables\\roadside\\MailboxCollapsed.nif";const char* GetModelPath(){return path;}};
struct DestructionStage {
 enum {kFlags_CapDamage=1};
 unsigned healthPrc=50,flags=1,selfDmgSec=0;void* explosion=nullptr;void* debris=nullptr;Model* replacement=nullptr;
};
struct DestructibleData {unsigned health=100,stageCount=1;DestructionStage** stages=nullptr;};
static unsigned copies=0,damages=0,sounds=0,loads=0;
struct BGSDestructibleObjectForm {
 DestructibleData* data=nullptr;DestructibleData owned;DestructionStage stage;Model model;DestructionStage* rows[1];
 void CopyFromBase(BGSDestructibleObjectForm* src){
  assert(!data);++copies;owned=*src->data;stage=*src->data->stages[0];model=*stage.replacement;
  stage.replacement=&model;rows[0]=&stage;owned.stages=rows;data=&owned;
 }
};
struct TESForm {
 enum {kFormFlag_Destructible=0x01000000};
 unsigned refID=0,typeID=0,flags=0;const char* name=nullptr;BGSDestructibleObjectForm component;
 const char* GetEditorID(){return name;}BGSDestructibleObjectForm* GetDestructibleForm(){return &component;}
};
struct TESObjectCONT:TESForm {struct {void* script=nullptr;} scriptForm;unsigned inventory[3]={101,102,103};};
struct ExtraHealth {float health=100;};
struct ExtraDataList {ExtraHealth health;bool hasHealth=false,modelSwap=false;};
#define GetExtraType(list,type) ((list)->hasHealth?&(list)->health:nullptr)
static void Callback(unsigned stage);
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;void* parentCell=this;void* root=this;
 bool deleted=false,disabled=false,protectedRef=false;ExtraDataList extraDataList;unsigned addedLoot=7;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}void* GetRefNiNode(){return root;}
 void DamageObject(float damage,bool force){
  assert((flags&kFormFlag_Destructible) && damage==60 && !force);++damages;
  //0x475b20: cap-damage stage clamps health, writes ExtraHealth and native ExtraModelSwap.
  extraDataList.hasHealth=true;extraDataList.health.health=50;extraDataList.modelSwap=true;Callback(2);
 }
};
namespace Drivables::RoadsideSafety {
 constexpr unsigned kMailboxBase=0x17F2E;
 const char* Rejection(TESObjectREFR* r,bool preserve=false){
  return !r||r->deleted||r->disabled||r->protectedRef||r->extraDataList.modelSwap||!preserve
   ||!r->baseForm||r->baseForm->typeID!=kFormType_TESObjectCONT?"protected":nullptr;
 }
}
namespace VehicleImpact {bool enabled=true;bool Enabled(){return enabled;}}
static std::map<unsigned,TESForm*> forms;
static TESObjectREFR* live=nullptr;
static unsigned eventStage=0,eventChange=0;
static bool modelReady=true;
static TESForm* LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
static void Log(const char*,...){}
static void PlayRandomFromFolder(const char* path,float gain,NiVector3*){
 assert(strstr(path,"metal") && gain==.85f);++sounds;Callback(3);
}
struct ModelLoader {
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 void* LoadModel(const char* path,unsigned a,bool b,bool c,bool d){
  assert(strstr(path,"MailboxCollapsed.nif") && !a && b && !c && !d);
  ++loads;Callback(1);return modelReady?this:nullptr;
 }
};
#define ROADSIDE_MAILBOX_TEST
#include "../drivables/RoadsideMailbox.cpp"
static Drivables::RoadsideFx::Impact hit{{1,2,30},{1,0,0},5};
static void Callback(unsigned stage){
 if(stage!=eventStage)return;
 eventStage=0;
 assert(!Drivables::RoadsideMailbox::Damage(live,hit));
 if(eventChange==1)live->protectedRef=true;
 if(eventChange==2){forms.erase(live->refID);delete live;live=nullptr;}
 if(eventChange==3)Drivables::RoadsideMailbox::Reset();
}
struct Fixture {
 TESObjectCONT base;TESForm donor;DestructibleData data;DestructionStage stage;Model model;DestructionStage* rows[1];
 Fixture(){
  using namespace Drivables::RoadsideMailbox;
  s_installed=s_warmed=s_busy=false;Reset();copies=damages=sounds=loads=0;eventStage=eventChange=0;
  modelReady=true;VehicleImpact::enabled=true;forms.clear();
  base.typeID=kFormType_TESObjectCONT;base.refID=0x17F2E;base.name="MailboxDestroyed";
  donor.typeID=kFormType_BGSMovableStatic;donor.refID=0x2F000C06;donor.name="DrvRoadsideMailboxDamage";
  stage.replacement=&model;rows[0]=&stage;data.stages=rows;donor.component.data=&data;
  live=new TESObjectREFR;live->typeID=kFormType_TESObjectREFR;live->refID=0x10758F;live->baseForm=&base;
  forms[base.refID]=&base;forms[donor.refID]=&donor;forms[live->refID]=live;
 }
 ~Fixture(){delete live;live=nullptr;forms.clear();}
};
int main(){
 using namespace Drivables::RoadsideMailbox;
 {
  Fixture f;Bind(0x2F);assert(s_installed && copies==1);
  assert(f.base.component.data!=f.donor.component.data && f.base.component.data->stages!=f.data.stages);
  assert(f.base.component.data->stages[0]->replacement!=&f.model);
  auto original=live;Bind(0x2F);assert(copies==1);
  assert(Damage(live,hit) && live==original && damages==1 && sounds==1);
  assert(live->addedLoot==7 && f.base.inventory[0]==101 && f.base.inventory[1]==102 && f.base.inventory[2]==103);
  assert(live->extraDataList.modelSwap && live->extraDataList.health.health==50 && !live->disabled && !live->deleted);
  assert(!(live->flags&TESForm::kFormFlag_Destructible));
  assert(!Damage(live,hit) && damages==1);Reset();assert(live->addedLoot==7 && !live->disabled);
 }
 for(unsigned failure=0;failure<13;++failure){
  Fixture f;
  switch(failure){
   case 0:f.base.scriptForm.script=&f;break;
   case 1:f.base.typeID=0;break;
   case 2:f.donor.typeID=kFormType_TESObjectCONT;break;
   case 3:f.donor.name="not ours";break;
   case 4:f.data.health=200;break;
   case 5:f.data.stageCount=2;break;
   case 6:f.stage.flags=3;break;
   case 7:f.stage.flags=5;break;
   case 8:f.stage.explosion=&f;break;
   case 9:f.stage.debris=&f;break;
   case 10:f.model.path="other.nif";break;
   case 11:f.base.component.owned.health=200;f.base.component.data=&f.base.component.owned;break;
   case 12:forms.erase(f.donor.refID);break;
  }
  Bind(0x2F);assert(!s_installed && !copies && !Damage(live,hit) && !damages);
  assert(f.base.inventory[0]==101 && live->addedLoot==7 && !live->disabled);
 }
 for(unsigned failure=0;failure<7;++failure){
  Fixture f;Bind(0x2F);auto bad=hit;
  switch(failure){
   case 0:modelReady=false;break;
   case 1:live->protectedRef=true;break;
   case 2:live->root=nullptr;break;
   case 3:live->parentCell=nullptr;break;
   case 4:bad.point.x=std::numeric_limits<float>::quiet_NaN();break;
   case 5:live->extraDataList.hasHealth=true;live->extraDataList.health.health=50;break;
   case 6:live->extraDataList.hasHealth=true;live->extraDataList.health.health=std::numeric_limits<float>::quiet_NaN();break;
  }
  assert(!Damage(live,bad) && !damages && !sounds && !live->disabled && !s_busy);
 }
 for(unsigned stage=1;stage<=3;++stage)for(unsigned change=1;change<=3;++change){
  Fixture f;Bind(0x2F);eventStage=stage;eventChange=change;
  bool result=Damage(live,hit);
  if(stage==1)assert(!result && !damages);
  if(change==3)assert(!result);
  if(stage==2 && change==2)assert(!result && !sounds);
  assert(!s_busy && f.base.inventory[0]==101);
 }
 {Fixture f;Bind(0x2F);VehicleImpact::enabled=false;assert(Damage(live,hit) && !sounds);}
 {Fixture f;Bind(0x2F);live->flags|=TESForm::kFormFlag_Destructible;
  assert(Damage(live,hit) && (live->flags&TESForm::kFormFlag_Destructible));}
 puts("mailbox PASS: component-only copy, strict native cap stage, same container and loot, no removal fallback, failure retention, callback deletion/reset/reentry");
}

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <map>
#include <limits>
#include "../drivables/RoadsideFx.h"
#include "../drivables/RoadsideSignProfiles.h"
#include "../dynamics/HavokBody.h"
using UInt32=unsigned;using UInt8=unsigned char;
#define __thiscall
#define _stricmp strcasecmp
constexpr unsigned kFormType_TESObjectREFR=0x3A,kFormType_TESObjectSTAT=0x20,kFormType_BGSMovableStatic=0x22;
constexpr unsigned kAddr_PlaceAtMe=0x5C4B30;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}
};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale=1;};
struct hkVector4 {
 float x=0,y=0,z=0,w=0;
 hkVector4()=default;hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}
};
struct NiQuaternion {
 float x=0,y=0,z=0,w=1;
 void FromRotationMatrix(const NiMatrix33& m){
  float s=std::sqrt(1+m.cr[0][0]+m.cr[1][1]+m.cr[2][2]);
  w=s*.5f;x=(m.cr[2][1]-m.cr[1][2])*.5f/s;y=(m.cr[0][2]-m.cr[2][0])*.5f/s;z=(m.cr[1][0]-m.cr[0][1])*.5f/s;
 }
};
struct hkQuaternion:hkVector4 {
 void operator=(const NiQuaternion& q){x=q.x;y=q.y;z=q.z;w=q.w;}
};
struct TESForm {
 unsigned typeID=kFormType_TESObjectSTAT,refID=0;
 const char* name=nullptr;const char* GetEditorID(){return name;}
};
struct TESObjectSTAT:TESForm {
 struct Model {const char* path=nullptr;const char* GetModelPath(){return path;}} model;
};
static void Callback(unsigned stage);
struct hkpMotion {
 enum {kMotionType_Dynamic=1,kMotionType_Box=3,kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};
 unsigned type=kMotionType_Box;
 float bodyMassInv=1.f/22;
 hkVector4 linear,angular,impulse,point;unsigned pushes=0;
 void SetLinearVelocity(hkVector4* v){linear=*v;}
 void SetAngularVelocity(hkVector4* v){angular=*v;}
 void ApplyPointImpulse(hkVector4* j,hkVector4* p){impulse=*j;point=*p;++pushes;}
};
struct hkpWorldObject {enum {kFilterFlag_NoCollision=0x40,kFilterFlag_Linked=0x80};unsigned collisionType=1;};
struct hkpRigidBody:hkpWorldObject {
 unsigned filterFlags=0x40,group=0x2CA;void* pWorld=this;hkpMotion motion;
 struct {void* shape=(void*)0x1234;} cdBody;
 void UpdateMotion(){}
};
struct bhkWorldM {static bhkWorldM* GetSingleton(){static bhkWorldM world;return &world;}};
struct bhkWorldObject {
 hkpRigidBody* body=nullptr;hkpWorldObject* refObject=nullptr;unsigned filters=0;
 void UpdateCollisionFilter(){++filters;Callback(4);}
 bool ForceAdd(bhkWorldM*){body->pWorld=this;Callback(2);return true;}
};
struct bhkRigidBody:bhkWorldObject {
 hkVector4 position;hkQuaternion rotation;unsigned warps=0;
 void SetPositionAndRotation(hkVector4* p,hkQuaternion* r){position=*p;rotation=*r;++warps;}
};
struct Collision {bhkWorldObject* worldObj=nullptr;void CollisionObjTransformToTargetNode(){Callback(3);}};
struct NiFixedString {const char* str;static NiFixedString Intern(const char* name){return {name};}};
struct NiNode;
struct NiAVObject {
 const char* name=nullptr;NiNode* m_parent=nullptr;Collision* m_collisionObject=nullptr;
 NiAVObject* child=nullptr;unsigned searches=0;
 NiTransform m_transformWorld;bool hidden=true;
 const char* GetName(){return name;}void SetHidden(bool value){hidden=value;}
 NiAVObject* GetObjectByName(NiFixedString* key){
  ++searches;
  if(name && !strcmp(name,key->str))return this;
  return child?child->GetObjectByName(key):nullptr;
 }
};
struct NiNode:NiAVObject {void AddObject(NiAVObject* obj,bool){obj->m_parent=this;Callback(7);}};
struct Cell {NiNode* dynamic=nullptr;};
static Cell sharedCell;
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;Cell* parentCell=nullptr;NiVector3 position;
 NiNode* root=nullptr;hkpRigidBody* body=nullptr;bhkRigidBody* wrapper=nullptr;
 bool deleted=false,disabled=false,protectedRef=false;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return root;}
};
struct PlayerCharacter:TESObjectREFR {
 static PlayerCharacter* GetSingleton(){static PlayerCharacter player;return &player;}
};
namespace Drivables::RoadsideSafety {
 const char* Rejection(TESObjectREFR* r){
  return !r||r->deleted||r->disabled||r->protectedRef||!r->baseForm||r->baseForm->typeID!=kFormType_TESObjectSTAT?"protected":nullptr;
 }
}
namespace VehicleImpact {bool enabled=true;bool Enabled(){return enabled;}}
static std::map<unsigned,TESForm*> forms;
static TESObjectREFR* nextProp=nullptr;
static TESObjectREFR* original=nullptr;
static unsigned keptPlaces=0,keptUpdates=0,keptResets=0;static bool keptReady=true,keptPlace=true;
namespace Drivables::RoadsideRemains {
 bool Ready(const Drivables::RoadsideSigns::Profile& p,unsigned char mod){assert(p.keptLow && mod==0x2F);return keptReady;}
 bool Place(TESObjectREFR* source,const Drivables::RoadsideSigns::Profile& p,unsigned char mod){
  assert(source==original && !source->disabled && p.keptLow && mod==0x2F);
  assert(nextProp && nextProp->root->hidden && nextProp->body->motion.pushes==1);
  ++keptPlaces;return keptPlace;
 }
 void Update(float,unsigned char){++keptUpdates;}
 void Reset(){++keptResets;}
}
static unsigned places=0,deletes=0,disables=0,sounds=0,loads=0;
static const char* lastSoundFolder=nullptr;
static bool modelsReady=true;static unsigned eventStage=0,eventChange=0;
static TESForm* LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
static void Log(const char*,...){}
static void DeleteTemporaryReference(TESObjectREFR* r){
 assert(r!=original && r->typeID==kFormType_TESObjectREFR && (r->refID>>24)==0xFF);
 ++deletes;r->deleted=true;forms.erase(r->refID);
}
static void Disable(TESObjectREFR* ref){
 assert(ref==original && !Drivables::RoadsideSafety::Rejection(ref));
 assert(nextProp && nextProp->root && nextProp->root->hidden);
 assert(!(nextProp->body->filterFlags&0xC0) && nextProp->body->motion.pushes==1);
 ++disables;ref->disabled=true;Callback(5);
}
static size_t kAddr_RefrDisable=(size_t)&Disable;
static void PlayRandomFromFolder(const char* path,float gain,NiVector3*){
 assert((strstr(path,"metal") || strstr(path,"wood")) && gain==.85f);
 assert(disables==1 && !nextProp->root->hidden);lastSoundFolder=path;++sounds;Callback(6);
}
struct ModelLoader {
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 void* LoadModel(const char*,unsigned,bool,bool,bool){++loads;return modelsReady?this:nullptr;}
};
template<class T> T ThisCall(unsigned address,Cell* cell){assert(address==0x5497A0);return cell->dynamic;}
template<class T> T CdeclCall(unsigned address,hkVector4* out,NiVector3* input){
 assert(address==0x4A3E00);*out=hkVector4(input->x/7,input->y/7,input->z/7,0);return out;
}
template<class T,class... A> T CdeclCall(unsigned address,TESObjectREFR* source,TESForm* base,A...){
 assert(address==kAddr_PlaceAtMe && source==original && base->typeID==kFormType_BGSMovableStatic);
 assert(!source->disabled);++places;Callback(1);return nextProp;
}
static UInt8* HkResolveBody(TESObjectREFR* ref,UInt8** wrapper,NiAVObject** root){
 if(!ref||!ref->body||!ref->root||!ref->root->m_collisionObject||!ref->wrapper)return nullptr;
 *wrapper=(UInt8*)ref->wrapper;*root=ref->root;return (UInt8*)ref->body;
}
namespace Drivables {
	float s_hkImpScale = 2;
	bool s_loadingWindow = false;
	bool SaveLoadWindowOpen() { return s_loadingWindow; }
}
#define ROADSIDE_SIGNS_TEST
#include "../drivables/RoadsideSigns.cpp"
struct Fixture {
 TESObjectSTAT base;TESObjectREFR ref;NiNode root,child,oldParent,dynamic;Cell cell;Collision collision;hkpRigidBody body;bhkRigidBody wrapper;
 Fixture(bool source,unsigned profileIndex=3){
  const auto& p=Drivables::RoadsideSigns::profiles[profileIndex];
  base.refID=source?p.baseID:0x2F000000|p.propLow;base.typeID=source?kFormType_TESObjectSTAT:kFormType_BGSMovableStatic;
  base.name=source?p.sourceMarker:p.marker;base.model.path=p.sourcePath;
  ref.refID=source?0x123456:0xFF000001;ref.typeID=kFormType_TESObjectREFR;ref.baseForm=&base;ref.parentCell=&sharedCell;
  ref.root=&root;ref.body=&body;ref.wrapper=&wrapper;ref.position={100,200,300};
  sharedCell.dynamic=&dynamic;root.m_parent=&oldParent;root.m_collisionObject=&collision;
  root.name=source?p.sourceMarker:p.marker;root.m_transformWorld.translate=ref.position;root.hidden=!source;
  if(source)root.m_transformWorld.scale=p.scale;
  wrapper.body=&body;wrapper.refObject=&body;collision.worldObj=&wrapper;
  if(source && *p.sourceCollisionNode){
   root.m_collisionObject=nullptr;root.child=&child;child.name=p.sourceCollisionNode;
   child.m_parent=&root;child.m_collisionObject=&collision;
  }
  forms[ref.refID]=&ref;forms[base.refID]=&base;
  body.motion.bodyMassInv=1.f/p.mass;
  if(source && p.placedOnly){
   forms.erase(ref.refID);
   for(const auto& placement:Drivables::RoadsideSigns::streetPlacements)
    if(Drivables::RoadsideSigns::ApprovedStreetPlacement(placement.refID,p.baseID)){ref.refID=placement.refID;break;}
   forms[ref.refID]=&ref;
  }
 }
 ~Fixture(){forms.erase(ref.refID);}
};
static Fixture* disposable=nullptr;
static void Callback(unsigned stage){
 if(!eventStage || stage!=eventStage)return;
 eventStage=0;
 Drivables::RoadsideSigns::Update(.1f);
 assert(!Drivables::RoadsideSigns::Strike(original,{{100,200,350},{0,1,0},10}));
 if(eventChange==1)original->protectedRef=true;
 if(eventChange==2){original->deleted=true;forms.erase(original->refID);}
 if(eventChange==3){Drivables::RoadsideSigns::Reset();}
 if(eventChange==4){nextProp->deleted=true;forms.erase(nextProp->refID);}
 if(eventChange==5){forms.erase(nextProp->refID);delete disposable;disposable=nullptr;nextProp=nullptr;}
}
int main(){
 using namespace Drivables::RoadsideSigns;
 auto prepare=[]{
  eventStage=eventChange=0;Reset();forms.clear();original=nextProp=nullptr;
  places=deletes=disables=sounds=loads=0;s_warmed=false;
  lastSoundFolder=nullptr;
  for(auto& ready:s_ready)ready=false;
  modelsReady=true;VehicleImpact::enabled=true;s_logTimer=0;Bind(0x2F);SetSaveCleanupReady(true);Update(.01f);
 };
 Drivables::RoadsideFx::Impact hit{{100,200,350},{0,1,0},10};
 //a profile with a strike box is hit at the middle of its loose piece
 auto hitFor=[&](unsigned index){
  auto at=hit;const float* b=profiles[index].strikeBox;const float s=profiles[index].scale;
  if(b[3]>b[0])at.point={100+(b[0]+b[3])/2*s,200+(b[1]+b[4])/2*s,300+(b[2]+b[5])/2*s};
  return at;
 };
 for(unsigned index=0;index<sizeof(profiles)/sizeof(profiles[0]);++index){
  prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
  const auto at=hitFor(index);
  assert(Supports(source.base.refID));
  if(profiles[index].placedOnly){
   float point[]={at.point.x,at.point.y,at.point.z};
   assert(ResolveContact((uintptr_t)&source.body,(uintptr_t)source.body.cdBody.shape,
    (uintptr_t)source.body.pWorld,source.body.group,point)==original);
  }
  assert(Strike(original,at));
  assert(places==1 && disables==1 && sounds==1 && !prop.root.hidden && source.ref.disabled);
  assert(strstr(lastSoundFolder,profiles[index].wood?"wood":"metal"));
  assert(prop.root.m_parent==&prop.dynamic && prop.wrapper.warps==1);
  assert(std::fabs(prop.wrapper.position.z-300.f/7)<.00001f);
  assert(prop.body.motion.pushes==1 && prop.body.motion.impulse.x==0 && prop.body.motion.impulse.y>0);
  float expected=hit.speed*profiles[index].speedFraction*HavokBody::kMetresToGame*HavokBody::kVelScale*2*profiles[index].mass;
  assert(std::fabs(prop.body.motion.impulse.y-expected)<.1f);
  assert(std::fabs(prop.body.motion.point.z-at.point.z/7)<.00001f);
  assert(prop.body.motion.angular.x==0 && prop.body.motion.angular.y==0 && prop.body.motion.angular.z==0);
  assert(!(prop.body.filterFlags&0xC0) && !Strike(original,at) && places==1);
  Update(80);assert(!prop.ref.deleted);PlayerCharacter::GetSingleton()->position={10000,10000,0};
  Update(1);assert(prop.ref.deleted && source.ref.disabled);PlayerCharacter::GetSingleton()->position={};
 }
 assert(!Supports(0x0016AE6E) && !Supports(0x0016AE6F));
 assert(!Supports(0x001093CF) && !Supports(0x01015479));
 assert(!Supports(0x0001DCC4) && !Supports(0x0001E021) && !Supports(0x000195D5));
 assert(!ApprovedStreetPlacement(0x0015F525,0x0001F970));
 assert(!ApprovedStreetPlacement(0x00105A58,0));
 assert(!Supports(0x00127621) && !Supports(0x00127622));
 assert(Supports(0x000CCF68) && !Supports(0x00078578) && !Supports(0x0005F342));
 assert(Supports(0x001482E0) && !profiles[20].placedOnly && !profiles[20].keptLow && profiles[20].scale==1.0f);
 for(unsigned failure=0;failure<5;++failure){
  prepare();Fixture source(true,13),prop(false,13);original=&source.ref;nextProp=&prop.ref;
  forms.erase(source.ref.refID);
  source.ref.refID=failure==0?0x000E615A:failure==1?0x000FD0DC:failure==2?0xFF123456:0x00142DC8;
  forms[source.ref.refID]=original;
  if(failure>=3){source.base.refID=0x000F1D4B;source.root.name=profiles[14].sourceMarker;source.base.model.path=profiles[14].sourcePath;}
  if(failure==4)source.base.refID=0x000F1D4C;
  assert(!Strike(original,hit) && !places && !disables && !sounds);
 }
 for(unsigned id:{0x00157D47u,0x00157D45u,0x000E4222u,0x000E4220u})assert(ApprovedStreetPlacement(id,0x000BE80B));
 for(unsigned id:{0x000E5686u,0x000E5685u,0x00137826u,0x000F7CD7u})assert(ApprovedStreetPlacement(id,0x000CCF68));
 assert(!ApprovedStreetPlacement(0x0012DE03,0x000CCF68));
 for(unsigned index=17;index<20;++index){
  assert(profiles[index].baseID==0x000CCF68 && profiles[index].placedOnly && !profiles[index].wood);
  for(unsigned other=17;other<20;++other){
   prepare();Fixture source(true,other),prop(false,index);original=&source.ref;nextProp=&prop.ref;
   source.root.m_transformWorld.scale=profiles[index].scale;
   prop.base.refID=0x2F000000|profiles[index].propLow;forms[prop.base.refID]=&prop.base;
   assert(Strike(original,hitFor(index)) && places==1);
  }
  {prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
   source.root.m_transformWorld.scale=1.1f;
   assert(!Strike(original,hitFor(index)) && !places && !disables);}
  //the post, foot and lamps take the hit like any static, only the arm comes away
  for(auto point:{NiVector3{100,200,350},NiVector3{100,200,300+150*profiles[index].scale},NiVector3{100-40*profiles[index].scale,200,360}}){
   prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
   auto post=hit;post.point={point.x,point.y,point.z};keptPlaces=0;
   assert(!Strike(original,post) && !places && !disables && !keptPlaces && !source.ref.disabled);
  }
  //a yawed source still finds its arm, the box is in the source's own frame
  {prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
   auto& m=source.root.m_transformWorld.rotate.cr;m[0][0]=0;m[0][1]=-1;m[1][0]=1;m[1][1]=0;
   auto at=hitFor(index);float dx=at.point.x-100;at.point.x=100;at.point.y=200+dx;
   assert(Strike(original,at) && places==1);}
  //the post goes down before the source leaves, or the original is retained
  for(unsigned failure=0;failure<3;++failure){
   prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
   keptPlaces=0;keptReady=failure!=1;keptPlace=failure!=2;
   bool struck=Strike(original,hitFor(index));
   assert(struck==(failure==0) && source.ref.disabled==(failure==0));
   assert(keptPlaces==(failure==1?0u:1u) && places==(failure==1?0u:1u));
   if(failure==2)assert(prop.ref.deleted && !disables);
   keptReady=keptPlace=true;
  }
 }
 prepare();{Fixture source(true,3),prop(false,3);original=&source.ref;nextProp=&prop.ref;
  keptPlaces=0;assert(Strike(original,hit) && !keptPlaces);}
 keptResets=keptUpdates=0;prepare();assert(keptResets==1 && keptUpdates==1);
 for(unsigned index:{3u,9u}){
  prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
  auto corner=hit;corner.point={100+300,200+300,350};
  bool reaches=profiles[index].extent+256>std::sqrt(300.f*300*2+50*50);
  assert(Strike(original,corner)==reaches && places==(reaches?1u:0u) && disables==(reaches?1u:0u));
  assert(reaches==(index==9));
 }
 for(unsigned index=13;index<17;++index){
  prepare();Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
  prop.ref.body=nullptr;
  assert(!Strike(original,hit) && places==1 && !disables);
  Update(.1f);prop.ref.body=&prop.body;Update(.1f);
  assert(disables==1 && sounds==1 && !prop.root.hidden && prop.body.motion.pushes==1);
 }
 for(unsigned id:{0x00105A58u,0x001711EAu,0x001711FEu,0x00171203u}){
  prepare();unsigned index=id==0x001711EA?12:11;
  Fixture source(true,index),prop(false,index);original=&source.ref;nextProp=&prop.ref;
  forms.erase(source.ref.refID);source.ref.refID=id;forms[id]=original;
  unsigned oldBase=index==11?0x00022609:0x0002260A;
  assert(ApprovedStreetPlacement(id,source.base.refID));
  assert(!Resolve(id,oldBase));
  assert(Resolve(id,oldBase,true)==original);
  assert(!ApprovedStreetPlacement(id,index==11?0x00127620:0x0012761F));
  source.ref.position=source.root.m_transformWorld.translate={-70803.63f,4398.79f,8483.67f};
  float point[]={-70803.6f,4403.f,8457.2f};
  assert(ResolveContact((uintptr_t)&source.body,(uintptr_t)source.body.cdBody.shape,
   (uintptr_t)source.body.pWorld,source.body.group,point)==original);
  assert(!source.root.m_collisionObject && source.root.searches==1 && source.child.searches==1);
  Drivables::RoadsideFx::Impact recorded{{point[0],point[1],point[2]},{0,1,0},14.231f};
  assert(Strike(original,recorded) && disables==1 && sounds==1 && !prop.root.hidden);
 }
 for(unsigned failure=0;failure<9;++failure){
  prepare();Fixture source(true,11);
  float point[]={100,200,350};
  auto expected=(uintptr_t)&source.body,shape=(uintptr_t)source.body.cdBody.shape,world=(uintptr_t)source.body.pWorld;
  switch(failure){
   case 0:source.root.child=nullptr;break;
   case 1:source.child.name="wrong node";break;
   case 2:source.child.m_collisionObject=nullptr;break;
   case 3:source.collision.worldObj=nullptr;break;
   case 4:source.wrapper.refObject=nullptr;break;
   case 5:source.body.collisionType=2;break;
   case 6:expected=123;break;
   case 7:shape=123;break;
   case 8:world=123;break;
  }
  assert(!ResolveContact(expected,shape,world,source.body.group,point));
  assert(!disables && !places);
 }
 prepare();Fixture changing(true,11),pending(false,11);original=&changing.ref;nextProp=&pending.ref;
 pending.ref.body=nullptr;
 assert(!Strike(original,hit) && places==1 && !disables);
 changing.base.refID=0x00022609;
 Update(.1f);
 assert(!disables && pending.ref.deleted);
 for(unsigned failure=0;failure<3;++failure){
  prepare();Fixture source(true,9),prop(false,9);original=&source.ref;nextProp=&prop.ref;
  if(failure==0){forms.erase(source.ref.refID);source.ref.refID=0xFF123456;forms[source.ref.refID]=original;}
  if(failure==1)source.base.refID=0x0002260A;
  if(failure==2)prop.body.motion.bodyMassInv=1.f/22;
  assert(!Strike(original,hit) && !disables && !sounds);
  if(failure==2)assert(deletes==1);
  else assert(!places);
 }
 for(unsigned failure=0;failure<12;++failure){
  prepare();Fixture source(true),prop(false);original=&source.ref;nextProp=&prop.ref;
  auto attempt=hit;
  switch(failure){
   case 0:source.ref.protectedRef=true;break;
   case 1:source.root.m_transformWorld.scale=1.1f;break;
   case 2:source.root.name="ChangedByMod";break;
   case 3:source.base.model.path="unknown.nif";break;
   case 4:prop.base.typeID=0x1B;break;
   case 5:attempt.speed=std::numeric_limits<float>::quiet_NaN();break;
   case 6:attempt.direction={0,0,0};break;
   case 7:attempt.point.z=10000;break;
   case 8:Bind(0xFF);break;
   case 9:s_ready[3]=false;break;
   case 10:prop.base.name=nullptr;break;
   case 11:SetSaveCleanupReady(false);break;
  }
  assert(!Strike(original,attempt) && !places && !disables && !sounds);
  assert(!source.ref.disabled && !source.root.hidden && prop.root.hidden);
 }
 prepare();Fixture source(true),prop(false);original=&source.ref;nextProp=&prop.ref;
 prop.ref.body=nullptr;
 assert(!Strike(original,hit) && places==1 && !disables);
 assert(!Strike(original,hit) && places==1 && prop.root.hidden);
 Update(.2f);assert(!disables);prop.ref.body=&prop.body;Update(.1f);
 assert(disables==1 && sounds==1 && !prop.root.hidden && prop.wrapper.warps==1);
 Reset();assert(prop.ref.deleted && source.ref.disabled);

 for(unsigned stage=1;stage<=7;++stage)for(unsigned change=1;change<=4;++change){
  if(stage>=5 && (change==1||change==2))continue;
  prepare();Fixture a(true),b(false);original=&a.ref;nextProp=&b.ref;
  eventStage=stage;eventChange=change;
  if(stage==2)b.body.pWorld=nullptr;
  bool committed=Strike(original,hit);
  if(stage<5){assert(!disables && !committed);Update(.02f);assert(b.ref.deleted || change==4);}
  else if(change==3)assert(b.ref.deleted);
  assert(!s_busy);
 }
 for(unsigned stage:{3u,4u,6u}){
  prepare();Fixture a(true);disposable=new Fixture(false);original=&a.ref;nextProp=&disposable->ref;
  eventStage=stage;eventChange=5;
  Strike(original,hit);Update(.1f);assert(!disposable && !s_busy);
 }
 prepare();Fixture slow(true),lost(false);original=&slow.ref;nextProp=&lost.ref;lost.ref.body=nullptr;
 Strike(original,hit);Update(1.1f);assert(lost.ref.deleted && !slow.ref.disabled);
 prepare();Fixture moving(true),copy(false);original=&moving.ref;nextProp=&copy.ref;copy.ref.body=nullptr;
 Strike(original,hit);moving.root.m_transformWorld.translate.x+=5;
 Update(.1f);assert(copy.ref.deleted && !moving.ref.disabled);
 prepare();Fixture reversed(true),back(false);original=&reversed.ref;nextProp=&back.ref;
 auto reverse=hit;reverse.direction={0,-2,0};reverse.speed=100;
 assert(Strike(original,reverse));float impulse=back.body.motion.impulse.y;
 assert(std::fabs(impulse+12*HavokBody::kMetresToGame*HavokBody::kVelScale*2*22)<.01f);
 prepare();Fixture disabledAudio(true),silent(false);original=&disabledAudio.ref;nextProp=&silent.ref;
 VehicleImpact::enabled=false;assert(Strike(original,hit) && !sounds);
 prepare();Fixture full(true),unused(false);original=&full.ref;nextProp=&unused.ref;
 for(auto& row:s_pending)row.sourceID=999;
 assert(!Strike(original,hit) && !places && !disables);Reset();
 prepare();Fixture goodsprings(true,1);
 forms.erase(goodsprings.ref.refID);goodsprings.ref.refID=0x00106BBF;forms[goodsprings.ref.refID]=&goodsprings.ref;
 goodsprings.ref.position={-66438.265625f,-1655.43103f,8351.23535f};
 float contact[]={-66448.2f,-1655.0f,8458.6f};
 auto recover=[&]{return ResolveContact((uintptr_t)&goodsprings.body,(uintptr_t)goodsprings.body.cdBody.shape,
  (uintptr_t)goodsprings.body.pWorld,0x2CA,contact);};
 assert(recover()==&goodsprings.ref);
 assert(!ResolveContact(0x1F3DAD00,(uintptr_t)goodsprings.body.cdBody.shape,(uintptr_t)goodsprings.body.pWorld,0x2CA,contact));
 assert(!ResolveContact((uintptr_t)&goodsprings.body,123,(uintptr_t)goodsprings.body.pWorld,0x2CA,contact));
 assert(!ResolveContact((uintptr_t)&goodsprings.body,(uintptr_t)goodsprings.body.cdBody.shape,123,0x2CA,contact));
 goodsprings.body.group=1;assert(!recover());goodsprings.body.group=0x2CA;
 goodsprings.ref.disabled=true;assert(!recover());goodsprings.ref.disabled=false;
 goodsprings.ref.deleted=true;assert(!recover());goodsprings.ref.deleted=false;
 goodsprings.base.refID=0x123;assert(!recover());goodsprings.base.refID=0x15474;
 contact[0]+=1000;assert(!recover());contact[0]=std::numeric_limits<float>::quiet_NaN();assert(!recover());
 forms.erase(goodsprings.ref.refID);goodsprings.ref.refID=0x0010B1B0;forms[goodsprings.ref.refID]=&goodsprings.ref;
 goodsprings.base.refID=0x000E2A08;contact[0]=goodsprings.ref.position.x;
 assert(recover()==&goodsprings.ref);
 assert(!Supports(goodsprings.base.refID));
 //a waiting source stops colliding at once, its collision comes back if the strike is dropped before commit
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted && places == 1 && !disables);
	 assert(source.body.filterFlags == 0x40 && source.wrapper.filters == 1 && !source.ref.disabled);
	 assert(!Strike(original, hit, &accepted) && !accepted && source.wrapper.filters == 1);
	 Update(1.1f);
	 assert(prop.ref.deleted && !source.body.filterFlags && source.wrapper.filters == 2 && !disables);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted);
	 prop.ref.body = &prop.body;
	 Update(.1f);
	 assert(disables == 1 && source.ref.disabled && source.body.filterFlags == 0x40 && source.wrapper.filters == 1);
	 Reset();
	 assert(source.body.filterFlags == 0x40 && source.wrapper.filters == 1);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 bool accepted = false;
	 assert(Strike(original, hit, &accepted) && accepted && disables == 1);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 source.ref.protectedRef = true;
	 bool accepted = true;
	 assert(!Strike(original, hit, &accepted) && !accepted && !source.body.filterFlags && !source.wrapper.filters);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted && source.body.filterFlags == 0x40);
	 source.root.m_transformWorld.translate.x += 5;
	 Update(.1f);
	 assert(prop.ref.deleted && !source.body.filterFlags && source.wrapper.filters == 2 && !source.ref.disabled);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted && source.body.filterFlags == 0x40 && !source.wrapper.filters);
	 Update(1.1f);
	 assert(prop.ref.deleted && source.body.filterFlags == 0x40 && !source.wrapper.filters);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted);
	 hkpRigidBody recycled;
	 recycled.filterFlags = 0x40;
	 source.ref.body = &recycled;
	 Update(1.1f);
	 assert(prop.ref.deleted && recycled.filterFlags == 0x40 && source.wrapper.filters == 1);
	 source.ref.body = &source.body;
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted);
	 Reset();
	 assert(prop.ref.deleted && !source.body.filterFlags && source.wrapper.filters == 2);
 }
 {
	 prepare();
	 Fixture source(true, 11), prop(false, 11);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!source.root.m_collisionObject && !Strike(original, hit, &accepted) && accepted);
	 assert(source.body.filterFlags == 0x40 && source.wrapper.filters == 1);
	 Update(1.1f);
	 assert(!source.body.filterFlags && source.wrapper.filters == 2);
 }
 for (unsigned stage : {1u, 4u}) {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 eventStage = stage;
	 eventChange = 3;
	 bool accepted = true;
	 assert(!Strike(original, hit, &accepted) && !accepted && !s_busy);
	 assert(!source.body.filterFlags && prop.ref.deleted);
 }
 {
	 prepare();
	 Fixture source(true), prop(false);
	 original = &source.ref;
	 nextProp = &prop.ref;
	 source.body.filterFlags = 0;
	 prop.ref.body = nullptr;
	 bool accepted = false;
	 assert(!Strike(original, hit, &accepted) && accepted);
	 assert(source.wrapper.filters == 1);
	 Drivables::s_loadingWindow = true;
	 Reset();
	 Drivables::s_loadingWindow = false;
	 assert(!prop.ref.deleted && source.body.filterFlags == 0x40 && source.wrapper.filters == 1);
 }
 puts("sign source collision PASS: off while the replacement loads, restored on timeout/cancel/reset, skipped during save/load window, kept off once toppled, same-body only, child collision, accepted only for a strike that clears the source");
 puts("roadside props PASS: 21 profiles, visible/collision handoff, profile mass and point impulse, delayed readiness, failure retention, reverse, capacity, cleanup");
 puts("small barriers PASS: exterior identity gate, linked/supported-neighbour refusal, lean and idle markers beside a barrier allowed, delayed readiness");
 puts("impact reach PASS: scales with profile extent");
 puts("crossing gate arms PASS: audited RRSign placements, arm variant picked by source scale, unbuilt scales refused, post/foot/lamp hits refused, yawed strike box, signal kept before the source leaves or the original retained");
 puts("nv pole regression PASS: 00105A58/001711EA/001711FE/00171203, child collision recovery/null safety, exact snapshot lifetime, no cross-family aliases");
 puts("street fixtures PASS: audited placement gate, Nellis script exclusion, group/pylon exclusion, wrong mass rejection");
 puts("roadside signs PASS: recorded Goodsprings Sign50 body recovery, exact body/shape/world/group, identity, liveness and distance gates");
 puts("roadside signs PASS: callback protection/deletion/reset, heap lifetime, no smoke fallback, source/prop namespace isolation");
}

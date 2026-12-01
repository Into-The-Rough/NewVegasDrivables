#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;
template<size_t N,class...A> int sprintf_s(char(&s)[N],const char* f,A...a){return std::snprintf(s,N,f,a...);}
static std::function<void(const char*)> callback;
static unsigned stored,swapped,activated,filters,clones,loads,unloads,motions,logs;
static bool allowed=true,occupied=false,fleet=false,wakeAllowed=true,badMarker=false,failClone=false,badDonor=false;
static void Event(const char* name){if(callback)callback(name);}
struct World {unsigned criticalOperationsLockCount=0;} world;
struct hkpMotion {
 enum{kMotionType_Dynamic=1,kMotionType_Sphere=2,kMotionType_Box=3,kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5,kMotionType_ThinBox=6};
 unsigned type=5,refs=1,savedQualityType=0;float bodyMassInv=0;hkpMotion* savedMotion=nullptr;bool heap=false;
 static hkpMotion* New(){auto p=new hkpMotion;p->heap=true;p->type=3;p->bodyMassInv=.001f;++motions;return p;}
 static void Release(hkpMotion* p){if(p&&!--p->refs){assert(p->heap);--motions;delete p;}}
 void SetStoredMotion(hkpMotion* p){if(p)++p->refs;Release(savedMotion);savedMotion=p;++stored;Event("stored");}
 ~hkpMotion(){Release(savedMotion);}
};
using hkpKeyframedRigidMotion=hkpMotion;
struct bhkShape;
struct hkpShape {bhkShape* shape=nullptr;};
struct bhkShape {hkpShape* refObject=nullptr;};
static hkpShape originals[3],replacements[3];
static bhkShape originalWrappers[3],replacementWrappers[3];
struct hkpRigidBody {unsigned collisionType=1,layerType=1,quality=0;World* pWorld=&world;struct{hkpShape* shape=nullptr;}cdBody;hkpMotion motion;};
struct bhkRigidBody {
 hkpRigidBody* refObject=nullptr;bhkRigidBody* GetRigidBody(){return this;}
 void UpdateCollisionFilter(){++filters;Event("filter");}
};
struct NiAVObject;
struct Collision {
 bhkRigidBody* worldObj=nullptr;NiAVObject* linkedNode=nullptr;
 void SetMotionType(unsigned type,bhkRigidBody* w,bool update){
  assert(type==1&&update&&w==worldObj);auto& m=w->refObject->motion;assert(m.savedMotion);
  w->refObject->quality=m.savedQualityType;
  m.type=m.savedMotion->type;m.bodyMassInv=m.savedMotion->bodyMassInv;
  hkpMotion::Release(m.savedMotion);m.savedMotion=nullptr;++activated;Event("motion");
 }
};
struct NiAVObject {
 std::string name;struct{float scale=1;}m_transformWorld;
 std::unique_ptr<hkpRigidBody> body;bhkRigidBody wrapper;Collision collision;Collision* m_collisionObject=nullptr;
 virtual ~NiAVObject()=default;
};
struct NiFixedString {std::string value;static NiFixedString Intern(const char* s){return{s};}};
struct NiNode:NiAVObject {
 unsigned refs=0;std::vector<std::unique_ptr<NiAVObject>> children;
 const char* GetName(){return name.c_str();}NiNode* GetNiNode(){return this;}NiNode* Clone();
 NiAVObject* GetObjectByName(NiFixedString* key){for(auto& p:children)if(p->name==key->value)return p.get();return nullptr;}
};
static std::unique_ptr<NiNode> root;
struct TESObjectREFR {
 UInt32 refID=19;bool disabled=false;
 bool GetIsReference(){return true;}NiNode* GetRefNiNode(){return root.get();}
};
static std::unique_ptr<TESObjectREFR> ref;
static NiNode model;
static NiAVObject* MakePart(unsigned i,bool donor){
 auto p=new NiAVObject;p->name="DrvLoadBody0"+std::to_string(i);p->body=std::make_unique<hkpRigidBody>();
 p->body->cdBody.shape=donor?&replacements[i]:&originals[i];p->wrapper.refObject=p->body.get();
 p->collision.worldObj=&p->wrapper;p->collision.linkedNode=p;p->m_collisionObject=&p->collision;
 if(donor){p->body->pWorld=nullptr;p->body->motion.type=4;p->body->motion.savedQualityType=4;p->body->motion.savedMotion=hkpMotion::New();if(badDonor&&i==1)p->body->motion.savedMotion->bodyMassInv=0;}
 return p;
}
NiNode* NiNode::Clone(){
 if(failClone)return nullptr;
 auto p=new NiNode;p->name=name;
 for(unsigned i=0;i<2;++i)p->children.emplace_back(MakePart(i,true));
 ++clones;Event("clone");return p;
}
void NiReplaceObject(NiNode** out,NiNode* p){assert(!*out);*out=p;if(p)++p->refs;}
void NiReleaseObject(NiNode* p){if(p){assert(p->refs);if(!--p->refs)delete p;}}
struct ModelLoader {
 static ModelLoader* GetSingleton(){static ModelLoader instance;return &instance;}
 NiNode* LoadModel(const char*,unsigned,bool,bool,bool){++loads;model.name=badMarker?"wrong":"digest";Event("load");return &model;}
};
void ThisCall(unsigned address,ModelLoader*,const char*){assert(address==0x45A5E0);++unloads;Event("unload");}
#include "../drivables/BucketLoaderProbe.h"
namespace Drivables {
 constexpr unsigned LAYER_CLUTTER=4;
 TESObjectREFR* LookupForm(unsigned id){return id==19?ref.get():nullptr;}
 bool RideVehicleRidden(unsigned){return occupied;}
 void Log(const char*,...){++logs;}
 namespace CarCrushCollisionMesh {
  struct Source{unsigned index;};struct Asset{std::vector<Source>bodies;} asset;
  bool CountBodies(NiNode* n,unsigned& count){count=n->children.size();return true;}
  NiAVObject* Find(NiNode* n,const Source& s){return s.index<n->children.size()?n->children[s.index].get():nullptr;}
 }
 namespace CarCrush {
  bool Loadable(TESObjectREFR* r){return r&&allowed&&!r->disabled;}
  const CarCrushCollisionMesh::Asset* ReleaseForLoading(unsigned,const char** p,const char** m){*p="load.nif";*m="digest";Event("release");return &CarCrushCollisionMesh::asset;}
 }
 namespace BucketLoaderCollision {
  bool Replace(hkpRigidBody* body,bhkShape* shape){assert(!body->pWorld->criticalOperationsLockCount);body->cdBody.shape=shape->refObject;++swapped;Event("shape");return true;}
 }
 namespace OneBody {
  bool IsHull(unsigned){return fleet;}
  bool WakeHull(unsigned,float){if(!wakeAllowed)return false;auto& p=*root->children[0];p.collision.SetMotionType(1,&p.wrapper,true);return true;}
 }
}
#define BUCKET_LOADER_LOADS_TEST
#include "../drivables/BucketLoaderLoads.cpp"
using namespace Drivables::BucketLoaderLoads;
static Drivables::BucketLoaderProbe::WakeTarget target;
static void Clean(){
 callback={};Reset();ref.reset();root.reset();assert(!motions);
 allowed=wakeAllowed=true;occupied=fleet=badMarker=failClone=badDonor=false;world={};
 stored=swapped=activated=filters=clones=loads=unloads=logs=0;
 root=std::make_unique<NiNode>();ref=std::make_unique<TESObjectREFR>();
 for(unsigned i=0;i<3;++i){originals[i].shape=&originalWrappers[i];originalWrappers[i].refObject=&originals[i];replacements[i].shape=&replacementWrappers[i];replacementWrappers[i].refObject=&replacements[i];}
 for(unsigned i=0;i<2;++i)root->children.emplace_back(MakePart(i,false));
 Drivables::CarCrushCollisionMesh::asset.bodies={{0},{1}};
 target={19,(std::uintptr_t)ref.get(),(std::uintptr_t)root->children[1]->body.get(),(std::uintptr_t)&originals[1],true};
}
int main(){
 Clean();assert(Drivables::BucketLoaderLoads::Wake(target));assert(stored==2&&swapped==2&&activated==2&&filters==2&&clones==1&&loads==unloads&&!motions&&logs==1&&Prepared(ref.get()));
 assert(root->children[0]->body->quality==4&&root->children[1]->body->quality==4);
 assert(root->children[0]->body->motion.type==3&&root->children[1]->body->motion.type==3);
 target.shape=(std::uintptr_t)&replacements[1];assert(Drivables::BucketLoaderLoads::Wake(target)&&clones==1&&logs==1);
 Clean();for(auto& p:root->children){p->body->motion.type=4;p->body->motion.savedQualityType=4;p->body->motion.savedMotion=hkpMotion::New();}
 assert(Drivables::BucketLoaderLoads::Wake(target)&&!clones&&!swapped&&activated==2&&!motions);
 for(unsigned invalid=0;invalid<9;++invalid){
  Clean();switch(invalid){case 0:allowed=false;break;case 1:occupied=true;break;case 2:world.criticalOperationsLockCount=1;break;
   case 3:root->children.emplace_back(MakePart(2,false));break;case 4:root->children[1]->m_transformWorld.scale=2;break;
   case 5:badMarker=true;break;case 6:failClone=true;break;case 7:badDonor=true;break;case 8:target.shape=0;break;}
  assert(!Drivables::BucketLoaderLoads::Wake(target)&&!stored&&!swapped&&!activated&&loads==unloads&&!motions&&!s_busy);
 }
 for(const char* stage: {"release","load","clone","unload","stored","shape","motion","filter"}){
  Clean();bool fired=false;callback=[&](const char* n){if(!fired&&!strcmp(n,stage)){fired=true;Reset();}};
  assert(!Drivables::BucketLoaderLoads::Wake(target)&&fired&&!s_busy&&loads==unloads);
  Clean();fired=false;callback=[&](const char* n){if(!fired&&!strcmp(n,stage)){fired=true;ref.reset();root.reset();}};
  assert(!Drivables::BucketLoaderLoads::Wake(target)&&fired&&!s_busy&&loads==unloads&&!motions);
  Clean();fired=false;callback=[&](const char* n){if(!fired&&!strcmp(n,stage)){fired=true;assert(!Drivables::BucketLoaderLoads::Wake(target));}};
  assert(Drivables::BucketLoaderLoads::Wake(target)&&fired&&!s_busy&&!motions);
 }
 Clean();callback=[](const char* n){if(!strcmp(n,"shape"))root->children[0]->body->cdBody.shape=&originals[2];};assert(!Drivables::BucketLoaderLoads::Wake(target)&&!activated);
 Clean();ref.reset();root.reset();assert(!motions);
 puts("PASS: static conversion, complete compound wake, existing motion reuse, independent donor ownership, eligibility, missing assets, locks, reset/deletion/reentry at every native boundary");
}

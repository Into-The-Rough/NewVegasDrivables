#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <limits>
using UInt32=uintptr_t;
using UInt8=uint8_t;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct hkVector4 {float x=0,y=0,z=0,w=0;};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform {
	NiMatrix33 rotate;NiVector3 translate;float scale=std::numeric_limits<float>::quiet_NaN();
	NiTransform& operator=(const NiTransform& other){rotate=other.rotate;translate=other.translate;return *this;}
};
struct NiUpdateData {};
struct NiFixedString {std::string text;static NiFixedString Intern(const char* name){return {name};}};
struct bhkNiCollisionObject;
struct NiAVObject {
	NiTransform m_transformWorld;
	bhkNiCollisionObject* m_collisionObject=nullptr;
	std::map<std::string,NiAVObject*> nodes;
	unsigned refs=1;bool hidden=false;
	NiAVObject(){m_transformWorld.scale=1;}
	NiAVObject* GetObjectByName(const NiFixedString* name){auto found=nodes.find(name->text);return found==nodes.end()?nullptr:found->second;}
	void SetHidden(bool value){hidden=value;}
	void UpdateDownwardPass(NiUpdateData&,int){}
};
using NiNode=NiAVObject;
struct hkpShape;
struct bhkShape {hkpShape* refObject=nullptr;unsigned refs=1;};
struct hkpShape {bhkShape* shape=nullptr;};
struct hkpWorld {unsigned criticalOperationsLockCount=0;};
struct hkpWorldObject {unsigned collisionType=1;struct {hkpShape* shape=nullptr;}cdBody;};
static std::function<void()> shapeCallback;
static unsigned swaps=0;
struct hkpRigidBody:hkpWorldObject {
	hkpWorld* pWorld=nullptr;
	struct {hkVector4 linVelocity,angVelocity;} motion;
	void SetShape(hkpShape* shape) {
		assert(pWorld&&!pWorld->criticalOperationsLockCount&&shape);
		++swaps;cdBody.shape=shape;
		if(shapeCallback){auto callback=shapeCallback;shapeCallback={};callback();}
	}
};
struct bhkWorldObject {hkpWorldObject* refObject=nullptr;};
struct bhkNiCollisionObject {bhkWorldObject* worldObj=nullptr;};
template<class T> void NiReplaceObject(T** slot,T* incoming){if(incoming)++incoming->refs;if(*slot){assert((*slot)->refs);--(*slot)->refs;}*slot=incoming;}
template<class T> void NiReplaceObject(T** slot,std::nullptr_t){NiReplaceObject(slot,(T*)nullptr);}
struct TESForm {unsigned refID=0,typeID=1;};
constexpr unsigned kFormType_TESObjectREFR=1;
struct TESObjectREFR:TESForm {
	TESForm base;TESForm* baseForm=&base;NiNode* root=nullptr;hkpRigidBody* body=nullptr;
	bool disabled=false,deleted=false;
	bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return root;}
};
static std::map<unsigned,TESObjectREFR*> refs;
static unsigned now=1000;
unsigned GetTickCount(){return now;}
struct ModelLoader {
	static NiNode* models[4];
	static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
	NiNode* LoadModel(const char* path,unsigned,bool,bool,bool){return models[path[std::strlen(path)-5]-'0'];}
};
NiNode* ModelLoader::models[4]{};
template<class... A> void ThisCall(unsigned,A...){}
template<class T> T CdeclCall(unsigned address,hkVector4* out,NiVector3* p){assert(address==0x4A3E00);*out={p->x/7,p->y/7,p->z/7,0};return out;}
namespace RagdollSpring {
	hkpWorld* WritableWorld(hkpRigidBody* body){return body&&body->pWorld&&!body->pWorld->criticalOperationsLockCount?body->pWorld:nullptr;}
	void PointVelocity(hkVector4& out,hkpRigidBody* body,const hkVector4& point){
		auto& v=body->motion.linVelocity;auto& w=body->motion.angVelocity;
		out={v.x+w.y*point.z-w.z*point.y,v.y+w.z*point.x-w.x*point.z,v.z+w.x*point.y-w.y*point.x,0};
	}
}
namespace HavokBody {constexpr float kVelScale=1;}
struct NVSESerializationInterface {
	std::vector<uint8_t> data;size_t offset=0;unsigned version=0;
	bool OpenRecord(unsigned,unsigned value){version=value;data.clear();offset=0;return true;}
	void WriteRecord32(UInt32 value){uint32_t v=(uint32_t)value;WriteRecordData(&v,4);}
	void WriteRecordData(const void* p,unsigned size){auto bytes=(const uint8_t*)p;data.insert(data.end(),bytes,bytes+size);}
	UInt32 ReadRecord32(){uint32_t v=0;ReadRecordData(&v,4);return v;}
	unsigned ReadRecordData(void* p,unsigned size){if(offset+size>data.size())return 0;std::memcpy(p,data.data()+offset,size);offset+=size;return size;}
	bool ResolveRefID(UInt32 id,UInt32* out){*out=id;return refs.count((unsigned)id)!=0;}
};
#include "../dynamics/BumperContact.h"
#include "../drivables/BodyDeformation.h"
static unsigned spawns=0;
static bool surfaceValid=true,contactValid=true;
namespace Drivables {
	static unsigned s_vehRefID=0;static float s_hkImpScale=1;
	TESForm* LookupForm(UInt32 id){auto it=refs.find((unsigned)id);return it==refs.end()?nullptr:it->second;}
	void Log(const char*,...){}void CornerMessage(const char*){}
	UInt8* HkResolveBody(TESObjectREFR* ref,UInt8**,NiAVObject** root){if(!ref)return nullptr;*root=ref->root;return (UInt8*)ref->body;}
	UInt32 BuiltinVehicleLow(UInt32 formID) { return formID < 0x1000000 ? formID : 0; }
	namespace OneBody {
		bool IsHull(UInt32 id){return refs.count((unsigned)id)!=0;}
		unsigned ProfileFormForRef(TESObjectREFR*){return 0xC1B;}
		unsigned ProfileFormForHull(UInt32 id){return IsHull(id)?0xC1B:0;}
		float Health(unsigned){return 1000;}
	}
	namespace BonnetDebris {bool Spawn(TESObjectREFR*,unsigned,const NiTransform& pose,const NiVector3&,const NiVector3&){assert(pose.scale==1);++spawns;return true;}}
	namespace BumperContacts {
		void Bind(TESObjectREFR*){}
		TESObjectREFR* ResolveCurrent(const BumperContact::Binding& binding){return contactValid?(TESObjectREFR*)LookupForm(binding.refID):nullptr;}
	}
	namespace BodyDeformation {
		TESObjectREFR* ResolveSurface(const MeleeHit& hit){
			auto ref=(TESObjectREFR*)LookupForm(hit.id);
			return surfaceValid&&ref&&(UInt32)ref==hit.identity&&(UInt32)ref->root==hit.root&&!ref->disabled?ref:nullptr;
		}
	}
}
#define PLANE_DAMAGE_TEST
#include "../drivables/PlaneDamage.cpp"

struct Fixture {
	NiNode root,marker,wings[2],caps[2];bhkShape wrapper;hkpShape shape;hkpWorld world;hkpRigidBody body;
	bhkWorldObject worldWrapper;bhkNiCollisionObject collision;TESObjectREFR ref;
	Fixture(unsigned id) {
		wrapper.refObject=&shape;shape.shape=&wrapper;body.cdBody.shape=&shape;body.pWorld=&world;
		worldWrapper.refObject=&body;collision.worldObj=&worldWrapper;root.m_collisionObject=&collision;
		root.nodes["PlaneDamageRigv1"]=&marker;
		for(unsigned i=0;i<2;++i){root.nodes[PlaneDamagePolicy::kNodes[i]]=&wings[i];root.nodes[PlaneDamagePolicy::kCaps[i]]=&caps[i];}
		ref.refID=id;ref.base.refID=0xC1B;ref.root=&root;ref.body=&body;
	}
};

int main()
{
	using namespace Drivables::PlaneDamage;
	Fixture templates[4]={{100},{101},{102},{103}};
	for(unsigned i=0;i<4;++i)ModelLoader::models[i]=&templates[i].root;
	Fixture first(1),second(2);refs[1]=&first.ref;refs[2]=&second.ref;
	Track(1);Track(2);Update();assert(first.caps[0].hidden&&second.caps[1].hidden);
	auto crash=[&](unsigned id,unsigned side,float speed){
		BumperContact::Contact c;c.vehicle[0].refID=id;c.vehicle[0].profile=0xC1B;c.vehicle[0].epoch=1;
		c.body[0]=id;c.body[1]=900;c.tick=now;c.local[0][0]=80;c.local[0][1]=side?-400:400;c.local[0][2]=115;
		QueueContact(c,0,speed);
	};
	for(unsigned i=0;i<100;++i)crash(1,0,17.51f);
	Update();assert(Missing(1)==0&&spawns==0&&Find(1)->damage[0]<.16f);
	first.world.criticalOperationsLockCount=1;now+=1000;crash(1,0,26);Update();
	assert(Missing(1)==0&&first.body.cdBody.shape==&first.shape&&!first.wings[0].hidden);
	first.world.criticalOperationsLockCount=0;Update();
	assert(Missing(1)==1&&spawns==1&&first.wings[0].hidden&&!first.caps[0].hidden);
	assert(first.body.cdBody.shape==&templates[1].shape&&second.body.cdBody.shape==&second.shape&&!second.wings[0].hidden);
	unsigned prior=swaps;for(unsigned i=0;i<100;++i)Update();assert(swaps==prior&&spawns==1);
	NVSESerializationInterface save;Save(&save);Reset();Load(&save,save.version,(unsigned)save.data.size());Update();
	assert(Missing(1)==1&&spawns==1);
	Repair(1);Update();assert(Missing(1)==0&&!first.wings[0].hidden&&first.caps[0].hidden);
	assert(first.body.cdBody.shape==&templates[0].shape);
	Drivables::BodyDeformation::Shot shot;shot.surface.id=1;shot.surface.identity=(UInt32)&first.ref;shot.surface.root=(UInt32)&first.root;
	shot.surface.point={80,-400,115};shot.surface.tick=now;shot.damage=450;
	Drivables::PlaneDamage::QueueShot(shot);Repair(1);Update();assert(Missing(1)==0);
	Drivables::PlaneDamage::QueueShot(shot);now+=501;Update();assert(Missing(1)==0);
	shot.surface.tick=now;Drivables::PlaneDamage::QueueShot(shot);surfaceValid=false;Update();surfaceValid=true;assert(Missing(1)==0);
	Drivables::PlaneDamage::QueueShot(shot);shapeCallback=[](){Reset();Update();};Update();assert(Missing(1)==0&&spawns==1);
	Track(1);Update();assert(first.body.cdBody.shape==&templates[0].shape&&!first.wings[1].hidden);
	Drivables::PlaneDamage::QueueShot(shot);shapeCallback=[](){Repair(1);};Update();Update();
	assert(Missing(1)==0&&spawns==1);
	Drivables::PlaneDamage::QueueShot(shot);Update();assert(Missing(1)==2&&spawns==2);
	unsigned wingSwaps=swaps,wingSpawns=spawns;
	shot.surface.point={120,110,127};shot.damage=175;
	Drivables::PlaneDamage::QueueShot(shot);Update();
	float engines[PlaneSpec::kMaxEngines];Engines(1,engines);assert(engines[0]==.5f&&engines[1]==0);
	assert(Missing(1)==2&&swaps==wingSwaps&&spawns==wingSpawns);
	Engines(2,engines);assert(engines[0]==0&&engines[1]==0);
	BumperContact::Contact engineHit;engineHit.vehicle[0].refID=1;engineHit.vehicle[0].profile=0xC1B;engineHit.vehicle[0].epoch=1;
	engineHit.body[0]=1;engineHit.body[1]=901;engineHit.tick=now;
	engineHit.local[0][0]=120;engineHit.local[0][1]=-110;engineHit.local[0][2]=127;
	for(unsigned i=0;i<100;++i)QueueContact(engineHit,0,17);
	Update();Engines(1,engines);assert(engines[0]==.5f&&engines[1]==.25f);
	QueueContact(engineHit,0,26);Update();Engines(1,engines);assert(engines[1]==1);
	Save(&save);assert(save.version==3&&save.data.size()==32);
	Reset();Load(&save,save.version,(unsigned)save.data.size());Update();
	Engines(1,engines);assert(engines[0]==.5f&&engines[1]==1&&Missing(1)==2&&spawns==wingSpawns);
	Drivables::PlaneDamage::QueueShot(shot);Repair(1);Update();Engines(1,engines);
	assert(engines[0]==0&&engines[1]==0&&Missing(1)==0);
	NVSESerializationInterface old;old.WriteRecord32(1);old.WriteRecord32(1);float legacy[2]={0,1};old.WriteRecordData(legacy,sizeof(legacy));
	Reset();Load(&old,1,(unsigned)old.data.size());Update();Engines(1,engines);
	assert(engines[0]==0&&engines[1]==0&&Missing(1)==2&&spawns==wingSpawns);
	for(float invalid:{-1.0f,1.01f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
		NVSESerializationInterface bad=save;bad.offset=0;
		std::memcpy(bad.data.data()+16,&invalid,4);
		Reset();Load(&bad,2,(unsigned)bad.data.size());assert(!Find(1));
	}
	for(unsigned length:{0u,4u,23u,25u}) {
		save.offset=0;Reset();Load(&save,2,length);assert(!Find(1));
	}
	old.offset=0;Reset();Load(&old,1,(unsigned)old.data.size());Update();
	Fixture rebuilt(3);first.ref.root=&rebuilt.root;first.ref.body=&rebuilt.body;Update();
	assert(rebuilt.body.cdBody.shape==&templates[2].shape&&rebuilt.wings[1].hidden&&spawns==2);
	hkpShape foreign;rebuilt.body.cdBody.shape=&foreign;Repair(1);Update();assert(rebuilt.body.cdBody.shape==&foreign);
	Reset();refs.clear();
	assert(first.wrapper.refs==1&&second.wrapper.refs==1&&rebuilt.wrapper.refs==1);
	std::puts("PASS plane damage runtime: independent wings/engines and instances, contact deduplication, native world-lock gate, collision before visibility, bounded swaps/debris, v1/v2 save/load, malformed saves, repair, stale shots, reset reentry, rebuilt bodies and foreign collision preservation");
}

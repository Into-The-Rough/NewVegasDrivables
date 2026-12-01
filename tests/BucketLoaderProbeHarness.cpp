#include <cassert>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <limits>
#include <functional>
using UInt8=uint8_t;using UInt16=uint16_t;using UInt32=uint32_t;
#define __fastcall
struct hkVector4{float x,y,z,w;};
struct hkTransform{struct{float cr[3][4];}rotation;hkVector4 translation;};
struct hkDiagonal{hkVector4 pt0,pt1;};
struct hkpShape{void GetSpaceDiagonal(hkTransform* t,float,hkDiagonal* out){out->pt0={t->translation.x-1,t->translation.y-2,t->translation.z-3,0};out->pt1={t->translation.x+1,t->translation.y+2,t->translation.z+3,0};}};
struct NiAVObject;
struct TESObjectREFR{UInt32 refID=17;bool actor=false,deleted=false,disabled=false;bool IsActor(){return actor;}bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}};
struct hkCdBody{hkpShape* shape=nullptr;const hkCdBody* parent=nullptr;TESObjectREFR* owner=nullptr;TESObjectREFR* GetParentRef()const{return owner;}const hkCdBody* GetRoot()const{return parent?parent->GetRoot():this;}};
struct hkpCollidableHeader:hkCdBody{int8_t ownerOffset=0;unsigned collisionType=0,filterInfo=0;};
struct hkpWorld{unsigned criticalOperationsLockCount=0;};
struct hkpMotion{enum{kMotionType_Dynamic=1,kMotionType_Sphere=2,kMotionType_Box=3,kMotionType_ThinBox=6,kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};unsigned type=1;float bodyMassInv=1;hkpMotion* savedMotion=nullptr;struct{hkTransform transform;}motionState;};
struct hkpRigidBody{hkpWorld* pWorld=nullptr;hkpCollidableHeader cdBody;hkpMotion motion;UInt16 group=0;};
constexpr unsigned LAYER_BIPED=8;
struct bhkRigidBody{hkpRigidBody* body=nullptr;};
static unsigned wakeCalls;static bool queryActive,wakeAllowed=true,fleet;
static std::function<void()> wakeCallback;
struct bhkNiCollisionObject{void SetMotionType(unsigned motion,bhkRigidBody* wrapper,bool update){assert(!queryActive&&motion==1&&update);++wakeCalls;wrapper->body->motion.type=3;if(wakeCallback){auto f=wakeCallback;wakeCallback={};f();}}};
struct NiAVObject{bhkNiCollisionObject* m_collisionObject=nullptr;};
static TESObjectREFR ref;static NiAVObject root;static bhkNiCollisionObject collision;static bhkRigidBody wrapper;static hkpRigidBody* resolved;
#include "../drivables/BucketLoaderProbe.h"
static bool crushable,prepared;
namespace Drivables{
UInt8* HkResolveBodyByID(UInt32 id,UInt8** outWrapper,NiAVObject** outRoot,TESObjectREFR** outRef){if(id!=ref.refID||!resolved)return nullptr;*outWrapper=(UInt8*)&wrapper;*outRoot=&root;*outRef=&ref;return (UInt8*)resolved;}
namespace OneBody{bool IsHull(UInt32){return fleet;}bool WakeHull(UInt32,float){assert(!queryActive);if(!wakeAllowed)return false;collision.SetMotionType(1,&wrapper,true);return true;}}
namespace BucketLoaderLoads {
 bool Supports(TESObjectREFR*){return crushable;}
 bool Prepared(TESObjectREFR*){return prepared;}
 bool Wake(const BucketLoaderProbe::WakeTarget& target){assert(!queryActive&&target.load);++wakeCalls;return wakeAllowed;}
}
}
namespace FlightQuery{
constexpr unsigned kCapExactCast=1;
static unsigned capabilities=1;
unsigned Capabilities(){return capabilities;}
struct HkCdPointView{float pos[4]={},normal[3]={};float fraction=0;const hkCdBody* cdBodyA=nullptr;const hkCdBody* cdBodyB=nullptr;};
struct HkLinearCastInput{float to[4]={};float maxExtraPenetration=0,startPointTolerance=0;float pad[2]={};};
}
static hkpShape* sourceShape;
static unsigned constructed,castCalls;static float extent[4];static UInt32 expectedFilter;
static std::function<void(void*,void*,void*)> nativeCast;
template<class R,class...Args> R ThisCall(unsigned address,void* object,Args...args)
{
	if constexpr(sizeof...(args)==2){assert(address==0xC9DDB0);++constructed;auto arguments=std::make_tuple(args...);memcpy(extent,std::get<0>(arguments),sizeof(extent));}
	if constexpr(sizeof...(args)==3){assert(address==0xCD2D80);++constructed;auto header=(hkpCollidableHeader*)object;*header={};auto arguments=std::make_tuple(args...);header->shape=std::get<0>(arguments);}
	if constexpr(sizeof...(args)==4){assert(address==0xC92430);++castCalls;auto arguments=std::make_tuple(args...);assert(((hkpCollidableHeader*)std::get<0>(arguments))->filterInfo==expectedFilter);assert(((hkpCollidableHeader*)std::get<0>(arguments))->shape==sourceShape);queryActive=true;if(nativeCast)nativeCast(std::get<0>(arguments),std::get<2>(arguments),std::get<3>(arguments));queryActive=false;}
}
#define BUCKET_LOADER_PROBE_TEST
#include "../drivables/BucketLoaderProbe.cpp"
using namespace Drivables::BucketLoaderProbe;
static hkpWorld world;
static hkpShape shape;
static hkpRigidBody source,other,ownBody;
static hkTransform target;
static const hkpRigidBody* own[4];
static FlightQuery::HkCdPointView point;
static void Setup()
{
	source={};other={};ownBody={};world={};shape={};target={};constructed=castCalls=0;crushable=prepared=false;
 ref={};root.m_collisionObject=&collision;wrapper.body=&other;resolved=&other;wakeCalls=0;queryActive=fleet=false;wakeAllowed=true;wakeCallback={};other.cdBody.owner=&ref;
	sourceShape=&shape;source.pWorld=other.pWorld=&world;source.cdBody.shape=other.cdBody.shape=&shape;
	source.cdBody.ownerOffset=int8_t((const char*)&source-(const char*)&source.cdBody);other.cdBody.ownerOffset=source.cdBody.ownerOffset;
	source.cdBody.collisionType=other.cdBody.collisionType=1;
	source.group=0x1234;source.cdBody.filterInfo=0x12340004;expectedFilter=source.cdBody.filterInfo;other.cdBody.filterInfo=0x23450004;
	own[0]=&ownBody;own[1]=&source;own[2]=own[3]=nullptr;
	point={};point.normal[0]=-1;point.fraction=.5f;point.cdBodyB=&other.cdBody;
	target.translation.x=1;FlightQuery::capabilities=1;
	for(unsigned i=0;i<3;++i)source.motion.motionState.transform.rotation.cr[i][i]=target.rotation.cr[i][i]=1;
	nativeCast=[](void* self,void* collector,void*){point.cdBodyA=(const hkCdBody*)self;Hit((Collector*)collector,nullptr,point);};
}
int main()
{
	Setup();assert(Clear(&source,target,.1f,own));assert(constructed==2&&castCalls==2);
	for(unsigned motion:{1u,2u,3u,6u}){Setup();other.motion.type=motion;assert(Clear(&source,target,.1f,own));}
	for(unsigned motion:{4u,5u,7u}){Setup();other.motion.type=motion;assert(!Clear(&source,target,.1f,own));}
	Setup();other.cdBody.filterInfo=0x23450008;assert(!Clear(&source,target,.1f,own));
	Setup();other.motion.type=5;other.cdBody.filterInfo=expectedFilter;assert(Clear(&source,target,.1f,own));
	Setup();other.motion.type=5;own[0]=&other;assert(Clear(&source,target,.1f,own));
	Setup();other.motion.type=5;point.cdBodyB=nullptr;assert(!Clear(&source,target,.1f,own));
	Setup();point.fraction=std::numeric_limits<float>::quiet_NaN();assert(!Clear(&source,target,.1f,own));
	Setup();other.motion.type=5;nativeCast=[](void* self,void* cast,void* start){point.cdBodyA=(const hkCdBody*)self;point.fraction=-.2f;Hit((Collector*)start,nullptr,point);assert(((Collector*)cast)->earlyOut==0);};assert(!Clear(&source,target,.1f,own));
	Setup();other.motion.type=5;nativeCast=[](void* self,void*,void* start){point.cdBodyA=&other.cdBody;point.cdBodyB=(const hkCdBody*)self;point.normal[0]=-1;point.fraction=-.2f;Hit((Collector*)start,nullptr,point);};assert(Clear(&source,target,.1f,own));
	Setup();nativeCast=[](void* self,void* cast,void*){point.cdBodyA=(const hkCdBody*)self;for(unsigned i=0;i<513;++i)Hit((Collector*)cast,nullptr,point);assert(((Collector*)cast)->earlyOut==0);};assert(!Clear(&source,target,.1f,own));
	Setup();world.criticalOperationsLockCount=1;assert(!Clear(&source,target,.1f,own)&&castCalls==0);
	Setup();FlightQuery::capabilities=0;assert(!Clear(&source,target,.1f,own)&&castCalls==0);
	Setup();target=source.motion.motionState.transform;assert(Clear(&source,target,.1f,own)&&castCalls==0);
	for(float angle:{-.1f,.1f}) {
		Setup();other.motion.type=5;target.translation.x=0;
		target.rotation.cr[0][0]=target.rotation.cr[2][2]=std::cos(angle);
		target.rotation.cr[0][2]=std::sin(angle);target.rotation.cr[2][0]=-std::sin(angle);
		point.pos[0]=1;point.normal[0]=0;point.normal[2]=1;point.fraction=0;
		nativeCast=[](void* self,void*,void* start){point.cdBodyA=(const hkCdBody*)self;Hit((Collector*)start,nullptr,point);};
		assert(Clear(&source,target,.001f,own)==(angle>0));
	}
	Setup();target.translation.x=3;assert(!Clear(&source,target,.1f,own)&&castCalls==0);
	WakeList wake;hkpMotion saved;
 Setup();other.motion.type=4;other.motion.savedMotion=&saved;wake={};assert(Clear(&source,target,.1f,own,&wake)&&wake.count==1&&wakeCalls==0);assert(Wake(wake.targets[0])&&wakeCalls==1);
 Setup();fleet=true;other.motion.type=4;other.motion.savedMotion=&saved;wake={};assert(Clear(&source,target,.1f,own,&wake));assert(Wake(wake.targets[0])&&wakeCalls==1);
 Setup();fleet=true;wakeAllowed=false;other.motion.type=4;other.motion.savedMotion=&saved;wake={};assert(Clear(&source,target,.1f,own,&wake));assert(!Wake(wake.targets[0])&&!wakeCalls);
 Setup();other.motion.type=5;other.motion.savedMotion=&saved;wake={};ref.actor=true;assert(!Clear(&source,target,.1f,own,&wake)&&!wake.count);
 Setup();other.motion.type=5;other.motion.savedMotion=&saved;saved.bodyMassInv=0;wake={};assert(!Clear(&source,target,.1f,own,&wake));saved.bodyMassInv=1;
 Setup();other.motion.type=4;other.motion.savedMotion=&saved;wake={};assert(Clear(&source,target,.1f,own,&wake));other.cdBody.shape=nullptr;assert(!Wake(wake.targets[0])&&!wakeCalls);
 Setup();other.motion.type=4;other.motion.savedMotion=&saved;wake={};assert(Clear(&source,target,.1f,own,&wake));world.criticalOperationsLockCount=1;assert(!Wake(wake.targets[0])&&!wakeCalls);
 Setup();other.motion.type=4;other.motion.savedMotion=&saved;wake={};assert(Clear(&source,target,.1f,own,&wake));wakeCallback=[](){resolved=nullptr;};assert(!Wake(wake.targets[0])&&wakeCalls==1);
 Setup();other.motion.type=4;other.motion.savedMotion=&saved;wake={};wake.count=16;assert(!Clear(&source,target,.1f,own,&wake));
 Setup();crushable=true;other.motion.type=5;wake={};assert(Clear(&source,target,.1f,own,&wake)&&wake.count==1&&wake.targets[0].load&&!wakeCalls);assert(Wake(wake.targets[0])&&wakeCalls==1);
 Setup();crushable=true;wake={};assert(Clear(&source,target,.1f,own,&wake)&&wake.count==1);prepared=true;wake={};assert(Clear(&source,target,.1f,own,&wake)&&!wake.count);
 puts("bucket loader: native hollow shapes, endpoint checks, angular separation and bounded casts passed");
}

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
using UInt32 = uint32_t;
struct NiVector3 { float x=0,y=0,z=0; };
struct NiMatrix33 { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; };
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale=1; };
struct hkVector4 { float x=0,y=0,z=0,w=0; hkVector4()=default; hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
struct hkTransform { struct { float cr[3][4]={}; } rotation; hkVector4 translation; };
struct bhkShape;
struct hkpShape { bhkShape* shape=nullptr; unsigned refs=1; std::vector<hkpShape*> children; hkTransform transform; };
struct bhkShape { hkpShape* refObject=nullptr; unsigned refs=0,materialType=5; };
static unsigned liveNi,liveHk,allocations,failAt;
static bool failInit;
static std::function<void()> shapeCallback;
static void HkRelease(hkpShape* shape)
{
	if (!shape || --shape->refs) return;
	for (auto child:shape->children) HkRelease(child);
	--liveHk;delete shape;
}
static void NiReleaseObject(bhkShape* shape)
{
	if (!shape || --shape->refs) return;
	auto hk=shape->refObject;
	if (hk) {
		for (auto child:hk->children) NiReleaseObject(child->shape);
		hk->shape=nullptr;
		HkRelease(hk);
	}
	--liveNi;delete shape;
}
static void NiReplaceObject(bhkShape** slot,bhkShape* shape)
{
	if (*slot==shape) return;
	NiReleaseObject(*slot);*slot=shape;if(shape)++shape->refs;
}
struct hkpWorld { unsigned criticalOperationsLockCount=0; };
struct hkpRigidBody
{
	hkpWorld* pWorld=nullptr;
	struct { hkpShape* shape=nullptr; } cdBody;
	void SetShape(hkpShape* target) {
		assert(pWorld&&!pWorld->criticalOperationsLockCount);
		++target->refs;auto old=cdBody.shape;cdBody.shape=target;HkRelease(old);
		if(shapeCallback){auto f=shapeCallback;shapeCallback={};f();}
	}
};
namespace Drivables { constexpr float kGameUnitsPerHavok=6.999125481f; }
#define BUCKET_LOADER_COLLISION_TEST
#include "../internal/BucketLoaderHavok.h"
template<class R> R CdeclCall(unsigned address)
{
	assert(address==0xC8C090||address==0xC8AE60);
	if(++allocations==failAt)return nullptr;
	++liveNi;return new bhkShape;
}
static void Init(bhkShape* wrapper,hkpShape** children,unsigned count)
{
	if(failInit)return;
	++liveHk;auto shape=new hkpShape;shape->shape=wrapper;wrapper->refObject=shape;
	for(unsigned i=0;i<count;++i){assert(children[i]&&children[i]->shape);shape->children.push_back(children[i]);++children[i]->refs;++children[i]->shape->refs;}
}
template<class R> R ThisCall(unsigned address,bhkShape* wrapper,BucketLoaderHavok::TransformInfo* info)
{
	assert(address==0xC8C5B0);Init(wrapper,&info->child,1);
	if(wrapper->refObject)wrapper->refObject->transform=info->transform;
}
template<class R> R ThisCall(unsigned address,bhkShape* wrapper,BucketLoaderHavok::ListInfo* info)
{
	assert(address==0xC8B090&&info->count==4&&!info->filters&&!info->filterCount);
	assert(info->capacity==0x80000000&&info->filterCapacity==0x80000000);
	Init(wrapper,info->children,info->count);
}
#include "../drivables/BucketLoaderCollision.cpp"
static bhkShape* Leaf()
{
	++liveNi;++liveHk;auto out=new bhkShape;out->refs=1;out->refObject=new hkpShape;out->refObject->shape=out;return out;
}
static void DestroyBody(hkpRigidBody& body)
{
	auto shape=body.cdBody.shape;body.cdBody.shape=nullptr;
	if(shape){NiReleaseObject(shape->shape);HkRelease(shape);}
}
int main()
{
	using namespace Drivables::BucketLoaderCollision;
	for(unsigned failure=0;failure<=5;++failure) {
		bhkShape* leaves[4];hkpShape* parts[3];NiTransform pose[3];
		for(unsigned i=0;i<4;++i){leaves[i]=Leaf();if(i)parts[i-1]=leaves[i]->refObject;}
		pose[0].translate={7,14,21};pose[1].rotate.cr[0][0]=0;pose[1].rotate.cr[0][1]=1;pose[1].rotate.cr[1][0]=-1;pose[1].rotate.cr[1][1]=0;
		allocations=0;failAt=failure;failInit=failure==5;
		auto built=Build(leaves[0]->refObject,parts,pose);
		if(failure){assert(!built&&liveNi==4&&liveHk==4);}
		else {
			assert(built&&built->refs==1&&built->refObject->children.size()==4);
			auto a=built->refObject->children[1],b=built->refObject->children[2];
			assert(std::fabs(a->transform.translation.z-21/Drivables::kGameUnitsPerHavok)<1e-6);
			assert(b->transform.rotation.cr[0][1]==-1&&b->transform.rotation.cr[1][0]==1);
			hkpWorld world;hkpRigidBody body;body.pWorld=&world;body.cdBody.shape=leaves[0]->refObject;
			++leaves[0]->refs;++body.cdBody.shape->refs;
			world.criticalOperationsLockCount=1;assert(!Replace(&body,built)&&built->refs==1);
			world.criticalOperationsLockCount=0;assert(Replace(&body,built)&&built->refs==2);
			assert(Replace(&body,built)&&built->refs==2);
			Release(built);assert(body.cdBody.shape->shape->refs==1);
			assert(Replace(&body,leaves[0]));assert(liveNi==4&&liveHk==4);
			built=Build(leaves[0]->refObject,parts,pose);
			shapeCallback=[&](){DestroyBody(body);};assert(Replace(&body,built));
			assert(!body.cdBody.shape&&built->refs==1);Release(built);
		}
		for(auto leaf:leaves)Release(leaf);
		assert(!liveNi&&!liveHk);
	}
	puts("posed loader collision: native factories, transforms, ownership, failure cleanup and body deletion passed");
}

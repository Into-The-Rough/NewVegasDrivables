#include "../drivables/WreckPhysics.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

using UInt32 = unsigned;
using UInt8 = unsigned char;
constexpr unsigned kFormType_TESObjectREFR = 1;
struct hkVector4 {
	float x=0,y=0,z=0,w=0;
	hkVector4() = default;
	hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d) {}
};
using hkQuaternion = hkVector4;
struct hkpMotion {
	enum { kMotionType_Dynamic=1, kMotionType_KeyframedRigid=4, kMotionType_FixedRigid=5 };
	unsigned type=kMotionType_Dynamic;
	float bodyMassInv=0.001f;
	hkVector4 linVelocity,angVelocity;
	void SetLinearVelocity(hkVector4* v) { linVelocity=*v; }
	void SetAngularVelocity(hkVector4* v) { angVelocity=*v; }
};
struct hkpRigidBody {
	void* pWorld=this;
	hkpMotion motion;
	unsigned wakes=0;
	void UpdateMotion() { wakes++; }
};
struct bhkRigidBody {
	hkVector4 position{11,22,33,0};
	hkQuaternion rotation{0,0,0,1};
	unsigned warps=0;
	void GetPosition(hkVector4* v) { *v=position; }
	void GetRotation(hkQuaternion* v) { *v=rotation; }
	void SetPositionAndRotation(hkVector4* p,hkQuaternion* q) { position=*p;rotation=*q;warps++; }
};
static void (*onSync)()=nullptr;
struct Collision {
	unsigned syncs=0;
	void CollisionObjTransformToTargetNode() { syncs++;if(onSync)onSync(); }
};
struct NiNode;
struct NiAVObject {
	const char* name="DrivablesDynamicWreck";
	NiNode* m_parent=nullptr;
	Collision* m_collisionObject=nullptr;
	struct { hkVector4 translate; } m_transformWorld;
	const char* GetName() { return name; }
};
struct NiNode {
	unsigned adds=0;
	void AddObject(NiAVObject* node,bool) { node->m_parent=this;adds++; }
};
struct TESForm { unsigned typeID=kFormType_TESObjectREFR, refID=0; };
struct Cell { UInt32 refID=7; NiNode* dynamic=nullptr; };
struct TESObjectREFR : TESForm {
	TESForm* baseForm=nullptr;
	Cell* parentCell=nullptr;
	bool deleted=false,disabled=false;
	hkpRigidBody* body=nullptr;
	bhkRigidBody* wrapper=nullptr;
	NiAVObject* root=nullptr;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
};
template<class T> T ThisCall(unsigned address,Cell* cell) {
	assert(address==0x5497A0);
	return cell->dynamic;
}
static std::map<unsigned,TESForm*> forms;
static unsigned logs=0,lookups=0;
static TESForm* LookupForm(unsigned id) { lookups++;auto i=forms.find(id);return i==forms.end()?nullptr:i->second; }
static void Log(const char*,...) { logs++; }
namespace Drivables {
	struct Config { bool oneBody=true,hoverRigidFlight=false,car=true,tyres=true; };
	static Config config;
	static bool HasCarStorage(const Config& c) { return c.car; }
	static bool UsesTyreContact(const Config& c) { return c.tyres; }
	static Config* ProfileForVehicle(TESObjectREFR*) { return &config; }
	namespace CarCrush { static bool crushed=false,claiming=false; bool IsCrushed(unsigned){return crushed;} bool IsClaiming(unsigned){return claiming;} }
	namespace OneBody { static bool registered=true; static bool IsHull(unsigned) { return registered; } }
	static UInt8* HkResolveBody(TESObjectREFR* r,UInt8** wrapper,NiAVObject** root) {
		if (!r || !r->body || !r->wrapper || !r->root) return nullptr;
		*wrapper=(UInt8*)r->wrapper;*root=r->root;return (UInt8*)r->body;
	}
}
#include <WreckPhysicsImplementation.inc>

struct Fixture {
	TESForm base;
	NiNode oldParent,dynamic;
	Cell cell;
	Collision collision;
	NiAVObject root;
	hkpRigidBody body;
	bhkRigidBody wrapper;
	TESObjectREFR ref;
	Fixture(unsigned id) {
		base.refID=55;cell.dynamic=&dynamic;
		root.m_parent=&oldParent;root.m_collisionObject=&collision;
		ref.refID=id;ref.baseForm=&base;ref.parentCell=&cell;
		ref.body=&body;ref.wrapper=&wrapper;ref.root=&root;forms[id]=&ref;
	}
};

static Fixture* disposable=nullptr;
static void DeleteDuringNotification()
{
	forms.erase(disposable->ref.refID);
	delete disposable;
	disposable=nullptr;
	onSync=nullptr;
}

static void ResetDuringNotification()
{
	Drivables::WreckPhysics::Update(0.1f);
	Drivables::WreckPhysics::Reset();
	onSync=nullptr;
}

int main()
{
	using namespace Drivables;
	using namespace Drivables::WreckPhysics;
	Fixture source(1),wreck(2);
	source.body.motion.linVelocity={70,-30,-90,0};
	source.body.motion.angVelocity={1,2,-3,0};
	source.wrapper.rotation={0.6f,0,0,0.8f};
	auto state=Capture(&source.ref);
	assert(state.valid && state.position[2]==33 && state.rotation[0]==0.6f);
	//parking and removing the old body cannot modify the captured value snapshot
	source.body.motion.linVelocity={};source.body.motion.angVelocity={};
	source.wrapper.position={};source.wrapper.rotation={};
	Begin(&wreck.ref,state);
	assert(wreck.wrapper.warps==1 && wreck.body.wakes==1 && wreck.collision.syncs==1);
	assert(wreck.wrapper.position.z==33 && wreck.wrapper.rotation.x==0.6f);
	assert(wreck.body.motion.linVelocity.z==-90 && wreck.body.motion.angVelocity.z==-3);
	assert(wreck.root.m_parent==&wreck.dynamic && wreck.dynamic.adds==1);
	unsigned count=lookups;
	for (unsigned i=0;i<120;i++) Update(1.0f/60);
	assert(wreck.wrapper.warps==1 && lookups==count);
	Fixture late(3);
	late.ref.body=nullptr;
	Begin(&late.ref,state);
	Update(0.1f);
	assert(late.wrapper.warps==0 && s_count==1);
	late.ref.body=&late.body;
	Update(0.1f);
	assert(late.wrapper.warps==1 && s_count==0);

	for (unsigned rejection=0;rejection<10;rejection++) {
		Fixture invalid(4);
		invalid.ref.body=nullptr;
		Begin(&invalid.ref,state);
		invalid.ref.body=&invalid.body;
		if(rejection==0) invalid.ref.deleted=true;
		if(rejection==1) invalid.ref.disabled=true;
		if(rejection==2) invalid.cell.refID++;
		if(rejection==3) invalid.base.refID++;
		if(rejection==4) forms.erase(4);
		if(rejection==5) invalid.ref.typeID=42;
		if(rejection==6) invalid.root.name="ordinary-car";
		if(rejection==7) invalid.body.motion.type=hkpMotion::kMotionType_FixedRigid;
		if(rejection==8) CarCrush::crushed=true;
		if(rejection==9) CarCrush::claiming=true;
		Update(0.1f);
		CarCrush::crushed=CarCrush::claiming=false;
		assert(invalid.wrapper.warps==0 && invalid.body.wakes==0 && s_count==0);
		forms.erase(4);
	}
	late.ref.body=nullptr;
	Begin(&late.ref,state);
	Update(2.1f);
	late.ref.body=&late.body;
	Update(0.1f);
	assert(late.wrapper.warps==1 && s_count==0);
	late.cell.dynamic=nullptr;
	Begin(&late.ref,state);
	assert(s_count==1);
	Reset();
	late.cell.dynamic=&late.dynamic;
	Update(0.1f);
	assert(late.wrapper.warps==1);
	disposable=new Fixture(5);
	onSync=DeleteDuringNotification;
	Begin(&disposable->ref,state);
	assert(!disposable && s_count==0);
	disposable=new Fixture(5);
	disposable->ref.body=nullptr;
	Begin(&disposable->ref,state);
	disposable->ref.body=&disposable->body;
	onSync=DeleteDuringNotification;
	Update(0.1f);
	assert(!disposable && s_count==0);
	late.ref.body=nullptr;
	Begin(&late.ref,state);
	late.ref.body=&late.body;
	onSync=ResetDuringNotification;
	Update(0.1f);
	assert(late.wrapper.warps==2 && s_count==0 && !s_updating);

	source.wrapper.rotation={0,0,0,1};
	assert(!Capture(nullptr).valid);
	OneBody::registered=false;assert(!Capture(&source.ref).valid);OneBody::registered=true;
	config.oneBody=false;assert(!Capture(&source.ref).valid);config.oneBody=true;
	config.car=false;assert(!Capture(&source.ref).valid);config.car=true;
	config.tyres=false;assert(!Capture(&source.ref).valid);config.tyres=true;
	config.hoverRigidFlight=true;assert(!Capture(&source.ref).valid);config.hoverRigidFlight=false;
	source.body.motion.linVelocity.z=std::numeric_limits<float>::quiet_NaN();
	assert(!Capture(&source.ref).valid);
	source.body.motion.linVelocity.z=0;source.wrapper.rotation={};
	assert(!Capture(&source.ref).valid);
	Begin(&wreck.ref,Snapshot());
	assert(wreck.wrapper.warps==1);
	late.ref.body=nullptr;
	for(unsigned i=0;i<kPendingCapacity+2;i++) Begin(&late.ref,state);
	assert(s_count==kPendingCapacity);
	Update(std::numeric_limits<float>::quiet_NaN());
	assert(s_count==kPendingCapacity);
	Reset();
	std::puts("wreck snapshot, native handoff, deferred lifetime and profile boundaries passed");
}

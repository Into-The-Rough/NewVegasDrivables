#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

using UInt32 = unsigned;
using UInt8 = unsigned char;
constexpr unsigned kFormType_TESObjectREFR = 1;
constexpr unsigned kFormType_BGSMovableStatic = 2;
constexpr unsigned kFormType_TESObjectCONT = 3;
constexpr unsigned kAddr_PlaceAtMe = 0x5C4B30;
struct NiVector3 {
	float x=0,y=0,z=0;
	NiVector3() = default;
	NiVector3(float a,float b,float c):x(a),y(b),z(c) {}
};
struct NiMatrix33 { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; };
struct NiQuaternion {
	float w=1,x=0,y=0,z=0;
	void FromRotationMatrix(const NiMatrix33& matrix) {
		//native 0xa6df40's positive-trace branch, sufficient for these identity/yaw/pitch fixtures
		const auto& m=matrix.cr;
		float s=std::sqrt(1+m[0][0]+m[1][1]+m[2][2]);
		w=s*.5f;x=(m[2][1]-m[1][2])*.5f/s;
		y=(m[0][2]-m[2][0])*.5f/s;z=(m[1][0]-m[0][1])*.5f/s;
	}
};
struct hkVector4 {
	float x=0,y=0,z=0,w=0;
	hkVector4() = default;
	hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d) {}
};
struct hkQuaternion : hkVector4 {
	using hkVector4::hkVector4;
	void operator=(const NiQuaternion& q) {
		x=q.x;y=q.y;z=q.z;w=q.w;
	}
};
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale=1; };
struct hkpMotion {
	enum { kMotionType_Dynamic=1,kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5 };
	unsigned type=kMotionType_Dynamic;
	float bodyMassInv=1.f/35;
	hkVector4 linVelocity,angVelocity;
	void SetLinearVelocity(hkVector4* v) { linVelocity=*v; }
	void SetAngularVelocity(hkVector4* v) { angVelocity=*v; }
};
struct hkpWorldObject { enum { kFilterFlag_NoCollision=0x40,kFilterFlag_Linked=0x80 }; };
struct hkpRigidBody { void* pWorld=this; unsigned filterFlags=0; hkpMotion motion; void UpdateMotion() {} };
struct bhkWorldM { static bhkWorldM* GetSingleton() { static bhkWorldM world;return &world; } };
struct bhkWorldObject {
	hkpRigidBody* body=nullptr;
	unsigned filters=0;
	void UpdateCollisionFilter() { filters++; }
	bool ForceAdd(bhkWorldM*) { body->pWorld=this;return true; }
};
struct bhkRigidBody : bhkWorldObject {
	hkVector4 position;hkQuaternion rotation;unsigned warps=0;
	void SetPositionAndRotation(hkVector4* p,hkQuaternion* q) { position=*p;rotation=*q;warps++; }
};
static void (*onSync)()=nullptr;
struct Collision {
	bool allowMotionChange=true;
	void CollisionObjTransformToTargetNode() { if(onSync)onSync(); }
	void SetMotionType(unsigned type,bhkRigidBody* wrapper,bool) {
		assert(type==hkpMotion::kMotionType_Dynamic);
		if(allowMotionChange) { wrapper->body->motion.type=type;wrapper->body->motion.bodyMassInv=1.f/35; }
	}
};
struct NiNode;
struct BSFadeNode;
struct NiFixedString {
	const char* value;
	static NiFixedString Intern(const char* s) { return {s}; }
};
struct NiAVObject {
	enum { kNiFlag_TopFadeNode=0x4000,kNiFlag_IgnoreFade=0x8000 };
	unsigned m_flags=0x10;
	bool fadeNode=true;
	const char* name="HighwaymanBonnetDebris";
	NiNode* m_parent=nullptr;Collision* m_collisionObject=nullptr;
	NiAVObject* child = nullptr;
	const char* GetName() { return name; }
	NiAVObject* GetObjectByName(NiFixedString* key) { return child && !strcmp(child->name, key->value) ? child : nullptr; }
	void SetHidden(bool hidden) { m_flags = (m_flags & ~1u) | unsigned(hidden); }
	NiVector3 position;
	const NiVector3& WorldTranslate() { return position; }
	BSFadeNode* GetFadeNode();
};
struct BSFadeNode : NiAVObject {
	float lastFade=0,currentFade=0,shaderFade=0;
	unsigned alphaUpdates=0;
	void SetAlphaRecurse(float alpha) { shaderFade=alpha;++alphaUpdates; }
};
BSFadeNode* NiAVObject::GetFadeNode() { return fadeNode ? static_cast<BSFadeNode*>(this) : nullptr; }
struct NiNode { void AddObject(NiAVObject* node,bool) { node->m_parent=this; } };
struct TESForm { unsigned typeID=kFormType_TESObjectREFR,refID=0; };
struct Cell { NiNode* dynamic=nullptr; };
struct TESObjectREFR : TESForm {
	TESForm* baseForm=nullptr;Cell* parentCell=nullptr;
	bool deleted=false,disabled=false;
	hkpRigidBody* body=nullptr;bhkRigidBody* wrapper=nullptr;NiAVObject* root=nullptr;
	bool IsDeleted() { return deleted; }bool GetDisabled() { return disabled; }
};
static std::map<unsigned,TESForm*> forms;
static TESObjectREFR* nextProp=nullptr;
static void (*onPlace)()=nullptr;
static unsigned placeCount=0,deleteCount=0;
constexpr float kRuntimePositionScale=1.0f/6.99912548f;
static TESForm* LookupForm(unsigned id) { auto i=forms.find(id);return i==forms.end()?nullptr:i->second; }
static void Log(const char*,...) {}
static void DeleteTemporaryReference(TESObjectREFR* ref) { ref->deleted=true;forms.erase(ref->refID);deleteCount++; }
template<class T> T ThisCall(unsigned address,Cell* cell) { assert(address==0x5497A0);return cell->dynamic; }
template<class T> T ThisCall(unsigned address,BSFadeNode* fade) {
	assert(address==0x476AB0);
	fade->lastFade=fade->currentFade=1;
	fade->m_flags|=NiAVObject::kNiFlag_TopFadeNode;
}
template<class T,class... Args> T CdeclCall(unsigned address,Args...) {
	assert(address==kAddr_PlaceAtMe);placeCount++;if(onPlace)onPlace();return nextProp;
}
template<class T> T CdeclCall(unsigned address,hkVector4* out,NiVector3* input) {
	assert(address==0x4A3E00);
	*out=hkVector4(input->x*kRuntimePositionScale,input->y*kRuntimePositionScale,
		input->z*kRuntimePositionScale,0);return out;
}
static UInt8* HkResolveBody(TESObjectREFR* ref,UInt8** wrapper,NiAVObject** root) {
	if(!ref||!ref->body||!ref->wrapper||!ref->root)return nullptr;
	*wrapper=(UInt8*)ref->wrapper;*root=ref->root;return (UInt8*)ref->body;
}
#define BONNET_DEBRIS_TEST
namespace Drivables {
	unsigned SiblingFormID(TESObjectREFR* vehicle, unsigned form) {
		return form > 0xFFFFFF ? form : (vehicle->baseForm->refID & 0xFF000000) | form;
	}
}
#include "../drivables/BonnetDebris.h"
#include "../drivables/BonnetDebris.cpp"
#include "../drivables/BonnetDamage.h"
namespace Drivables::LiveryParts {
	void Prepare(TESForm*) {}
	void Apply(TESObjectREFR*, TESObjectREFR*) {}
}
namespace Drivables::VehicleDirt {
	void Inherit(UInt32, UInt32) {}
}

static NiVector3 spin(.8f,-4.5f,0);
namespace Drivables::BonnetDebris {
	static bool Spawn(TESObjectREFR* ref,unsigned id,const NiTransform& pose,const NiVector3& velocity) {
		return Spawn(ref,id,pose,velocity,spin);
	}
}

struct Fixture {
	TESForm base;NiNode oldParent,dynamic;Cell cell;Collision collision;
	BSFadeNode root;hkpRigidBody body;bhkRigidBody wrapper;TESObjectREFR ref;
	Fixture(unsigned id) {
		base.typeID=kFormType_BGSMovableStatic;base.refID=0x01000B98;
		cell.dynamic=&dynamic;root.m_parent=&oldParent;root.m_collisionObject=&collision;
		wrapper.body=&body;ref.refID=id;ref.baseForm=&base;ref.parentCell=&cell;
		ref.body=&body;ref.wrapper=&wrapper;ref.root=&root;
		forms[id]=&ref;forms[base.refID]=&base;
	}
};
static Fixture* disposable=nullptr;
static void DestroyOnSync() { forms.erase(disposable->ref.refID);delete disposable;disposable=nullptr;onSync=nullptr; }
static void ResetOnSync() { Drivables::BonnetDebris::Update(.1f);Drivables::BonnetDebris::Reset();onSync=nullptr; }
static void ResetOnPlace() { Drivables::BonnetDebris::Reset();onPlace=nullptr; }

int main()
{
	using namespace Drivables::BonnetDebris;
	Fixture vehicle(1),prop(2);nextProp=&prop.ref;
	NiTransform pose;pose.translate={70,140,210};NiVector3 velocity(11,22,33);
	assert(Spawn(&vehicle.ref,0xB98,pose,velocity));
	assert(prop.wrapper.position.x==70*kRuntimePositionScale
		&&prop.wrapper.position.y==140*kRuntimePositionScale&&prop.wrapper.position.z==210*kRuntimePositionScale);
	assert(prop.body.motion.linVelocity.z==33&&prop.root.m_parent==&prop.dynamic);
	assert(prop.body.motion.angVelocity.x==.8f&&prop.body.motion.angVelocity.y==-4.5f);
	assert(prop.body.filterFlags&0x40);
	assert(prop.root.m_flags==(0x10|NiAVObject::kNiFlag_IgnoreFade|NiAVObject::kNiFlag_TopFadeNode)
		&&prop.root.lastFade==1&&prop.root.currentFade==1&&prop.root.shaderFade==1);
	Update(.29f);assert(prop.body.filterFlags&0x40);
	Update(.02f);assert(!(prop.body.filterFlags&0xC0));
	for(unsigned i=0;i<100;i++)Update(.1f);
	assert(prop.wrapper.warps==1);
	assert(prop.root.alphaUpdates==1);
	Update(30);assert(prop.ref.deleted);
	Fixture late(3);nextProp=&late.ref;late.ref.body=nullptr;
	assert(Spawn(&vehicle.ref,0xB98,pose,velocity));
	Update(.5f);assert(late.wrapper.warps==0);
	pose.translate={700,1400,2100};velocity.z=999;spin.y=99;
	late.ref.body=&late.body;late.body.pWorld=nullptr;
	Update(.1f);assert(late.wrapper.position.x==70*kRuntimePositionScale&&late.body.motion.linVelocity.z==33);
	assert(late.root.shaderFade==1&&late.root.currentFade==1&&late.root.alphaUpdates==1);
	assert(late.body.motion.angVelocity.y==-4.5f);spin.y=-4.5f;
	assert(late.body.filterFlags&0x40);Update(.1f);assert(late.body.filterFlags&0x40);
	Update(.21f);assert(!(late.body.filterFlags&0xC0));Reset();
	Fixture missing(4);nextProp=&missing.ref;missing.ref.body=nullptr;
	assert(Spawn(&vehicle.ref,0xB98,pose,velocity));Update(2.1f);assert(missing.ref.deleted);
	disposable=new Fixture(5);nextProp=&disposable->ref;onSync=DestroyOnSync;
	assert(Spawn(&vehicle.ref,0xB98,pose,velocity));Update(.1f);assert(!disposable);
	Fixture reset(6);nextProp=&reset.ref;onSync=ResetOnSync;
	assert(Spawn(&vehicle.ref,0xB98,pose,velocity));assert(reset.ref.deleted);
	Fixture placing(7);nextProp=&placing.ref;onPlace=ResetOnPlace;
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));assert(!s_busy&&placing.ref.deleted);
	Fixture scaled(8);nextProp=&scaled.ref;pose.scale=2;
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));pose.scale=1;
	pose.scale=std::numeric_limits<float>::quiet_NaN();
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));
	pose.scale=std::numeric_limits<float>::infinity();
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));pose.scale=1;
	spin.z=std::numeric_limits<float>::quiet_NaN();
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));spin.z=0;
	pose.translate.x=std::numeric_limits<float>::quiet_NaN();
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));pose.translate.x=70;
	pose.rotate.cr[0][0]=.8660254f;pose.rotate.cr[0][2]=-.5f;
	pose.rotate.cr[2][0]=.5f;pose.rotate.cr[2][2]=.8660254f;
	assert(Spawn(&vehicle.ref,0xB98,pose,velocity));
	assert(std::fabs(scaled.wrapper.rotation.y+.258819f)<.00001f);
	assert(std::fabs(scaled.wrapper.rotation.w-.9659258f)<.00001f);Reset();
	for(unsigned i=0;i<kCapacity;i++)s_pending[i].refID=100+i;
	assert(!Spawn(&vehicle.ref,0xB98,pose,velocity));Reset();
	Fixture corvega(9);nextProp=&corvega.ref;
	corvega.base.typeID=kFormType_TESObjectCONT;corvega.base.refID=0x01000B24;
	forms[corvega.base.refID]=&corvega.base;corvega.root.name="CorvegaHoodProp";
	corvega.body.motion.bodyMassInv=1.f/45;
	assert(Spawn(&vehicle.ref,0xB24,pose,velocity));
	assert(corvega.wrapper.warps==1&&corvega.body.motion.linVelocity.z==velocity.z);
	assert(corvega.body.motion.angVelocity.y==spin.y);
	Update(.31f);assert(!(corvega.body.filterFlags&0xC0));Reset();
	Fixture wrongType(10);nextProp=&wrongType.ref;
	wrongType.base.refID=0x01000B24;forms[wrongType.base.refID]=&wrongType.base;
	assert(!Spawn(&vehicle.ref,0xB24,pose,velocity));
	assert(!Spawn(&vehicle.ref,0xFFFF,pose,velocity));
	Fixture wrongMarker(11);nextProp=&wrongMarker.ref;
	wrongMarker.base.typeID=kFormType_TESObjectCONT;wrongMarker.base.refID=0x01000B24;
	forms[wrongMarker.base.refID]=&wrongMarker.base;
	assert(Spawn(&vehicle.ref,0xB24,pose,velocity));
	assert(wrongMarker.wrapper.warps==0);Update(2.1f);assert(wrongMarker.ref.deleted);
	assert(wrongMarker.root.alphaUpdates==0&&wrongMarker.root.m_flags==0x10);
	for (const auto& profile : Drivables::BumperProfiles::kProfiles)
		for (unsigned i=0;i<profile.count;++i) {
			const auto& part=profile.parts[i];
			Fixture bumper(12+i);nextProp=&bumper.ref;
			bumper.base.refID=0x01000000|part.propLow;
			forms[bumper.base.refID]=&bumper.base;bumper.root.name=part.marker;
			assert(Spawn(&vehicle.ref,part.propLow,pose,velocity));
			assert(bumper.wrapper.warps==1&&bumper.body.motion.linVelocity.z==velocity.z);
			Update(.31f);assert(!(bumper.body.filterFlags&0xC0));Reset();
			bumper.base.typeID=kFormType_TESObjectCONT;
			assert(!Spawn(&vehicle.ref,part.propLow,pose,velocity));
			forms.erase(bumper.base.refID);
		}
	for(unsigned low : Drivables::DoorCrash::kProps) {
		Fixture door(15);nextProp=&door.ref;
		door.base.refID=0x01000000|low;forms[door.base.refID]=&door.base;
		door.root.name=Drivables::DoorCrash::PropMarker(low);
		assert(Spawn(&vehicle.ref,low,pose,velocity));
		assert(door.wrapper.warps==1&&door.body.motion.linVelocity.z==velocity.z);
		Update(.31f);assert(!(door.body.filterFlags&0xC0));Reset();
		door.base.typeID=kFormType_TESObjectCONT;assert(!Spawn(&vehicle.ref,low,pose,velocity));
		forms.erase(door.base.refID);
	}
	using Drivables::BonnetDamage::HighwaymanHit;
	for (const auto& p : Drivables::BootProfiles::kProfiles) {
		Fixture boot(16);nextProp=&boot.ref;
		boot.base.refID=0x01000000|p.propLow;forms[boot.base.refID]=&boot.base;
		boot.root.name=p.marker;boot.body.motion.bodyMassInv=1.f/20;
		assert(Spawn(&vehicle.ref,p.propLow,pose,velocity));
		assert(boot.wrapper.warps==1&&boot.body.motion.linVelocity.z==velocity.z);
		Update(.31f);assert(!(boot.body.filterFlags&0xC0));Reset();
		boot.base.typeID=kFormType_TESObjectCONT;
		assert(!Spawn(&vehicle.ref,p.propLow,pose,velocity));
		forms.erase(boot.base.refID);
	}
	assert(HighwaymanHit(120,0,80));assert(HighwaymanHit(120,0,122));
	assert(!HighwaymanHit(0,70,80));assert(!HighwaymanHit(120,85,80));
	assert(!HighwaymanHit(120,0,35));assert(!HighwaymanHit(120,0,170));
	assert(!HighwaymanHit(std::numeric_limits<float>::quiet_NaN(),0,80));
	std::puts("bonnet debris lifecycle, engine boundary and hit regions PASS");
	return 0;
}

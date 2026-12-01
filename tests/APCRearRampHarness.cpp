#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

using UInt32 = uintptr_t;
using UInt8 = uint8_t;
struct NiVector3 { float x = 0, y = 0, z = 0; NiVector3() = default; NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
struct NiMatrix33 { float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}}; };
struct NiTransform { NiVector3 translate; NiMatrix33 rotate; float scale = 1; };
struct NiUpdateData {};
struct NiFixedString { std::string text; static NiFixedString Intern(const char* s) { return {s}; } };
struct bhkNiCollisionObject;
static std::function<void()> presentCallback;
struct NiAVObject
{
	NiTransform m_transformWorld, m_transformLocal;
	bhkNiCollisionObject* m_collisionObject = nullptr;
	unsigned refs = 1;
	std::map<std::string,NiAVObject*> nodes;
	NiAVObject* GetObjectByName(NiFixedString* key) { auto it=nodes.find(key->text);return it==nodes.end()?nullptr:it->second; }
	void UpdateDownwardPass(NiUpdateData&, unsigned) { if(presentCallback) presentCallback(); }
};
using NiNode = NiAVObject;
struct hkpShape {};
struct hkpWorldObject { unsigned collisionType = 1; struct { hkpShape* shape = nullptr; } cdBody; };
static std::function<void()> shapeCallback, loadCallback;
static unsigned shapeChanges, presentations;
struct hkpRigidBody : hkpWorldObject
{
	bool writable = true;
	void SetShape(hkpShape* target) { assert(writable); ++shapeChanges;cdBody.shape=target;if(shapeCallback){auto f=shapeCallback;shapeCallback={};f();} }
};
struct bhkWorldObject { hkpWorldObject* refObject = nullptr; };
struct bhkNiCollisionObject { bhkWorldObject* worldObj = nullptr; };
template<class T> void NiReplaceObject(T** slot,T* object) { if(object)++object->refs;if(*slot)--(*slot)->refs;*slot=object; }
struct TESForm { UInt32 refID=0; unsigned typeID=1; };
constexpr unsigned kFormType_TESObjectREFR=1;
class TESObjectREFR : public TESForm
{
public:
	NiNode* root=nullptr; hkpRigidBody* body=nullptr;
	NiVector3 position;
	bool deleted=false,disabled=false;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
	NiNode* GetNiNode_v() { return root; }
};
class PlayerCharacter : public TESObjectREFR
{
public:
	static PlayerCharacter* instance;
	static PlayerCharacter* GetSingleton() { return instance; }
};
PlayerCharacter* PlayerCharacter::instance;
static std::map<UInt32,TESObjectREFR*> refs;
static bool ridden,coasting,bumped,parkedReady=true;
static UInt32 driver;
static float speed,health=100;
struct ModelLoader
{
	static NiNode* models[2];
	static ModelLoader* GetSingleton() { static ModelLoader loader;return &loader; }
	NiNode* LoadModel(const char* path,unsigned,bool,bool,bool) { if(loadCallback){auto f=loadCallback;loadCallback={};f();}return models[std::strstr(path,"_open")?1:0]; }
};
NiNode* ModelLoader::models[2];
namespace RagdollSpring { hkpRigidBody* WritableWorld(hkpRigidBody* body) { return body&&body->writable?body:nullptr; } }
template<class R> R ThisCall(unsigned address,TESObjectREFR* ref,PlayerCharacter* player,bool,bool)
{
	assert(address==0x5723B0);
	float x=ref->position.x-player->position.x,y=ref->position.y-player->position.y,z=ref->position.z-player->position.z;
	return R(std::sqrt(x*x+y*y+z*z));
}
void ThisCall(unsigned address,ModelLoader*,const char*) { assert(address==0x45A5E0); }
void ThisCall(unsigned address,NiMatrix33* m,float x,float y,float z)
{
	assert(address==0xA59540&&x==0&&z==0);
	float c=std::cos(y),s=std::sin(y);
	*m={{{c,0,-s},{0,1,0},{s,0,c}}};
}
struct NVSESerializationInterface
{
	std::vector<uint8_t> data;size_t offset=0;unsigned version=0;UInt32 remap=0;
	bool OpenRecord(unsigned,unsigned v) { data.clear();offset=0;version=v;return true; }
	void WriteRecord32(UInt32 value) { for(unsigned i=0;i<4;++i)data.push_back(uint8_t(value>>(i*8))); }
	UInt32 ReadRecord32() { if(offset+4>data.size())return 0;UInt32 v=0;for(unsigned i=0;i<4;++i)v|=UInt32(data[offset++])<<(i*8);return v; }
	bool ResolveRefID(UInt32 id,UInt32* out) { *out=id+remap;return refs.count(*out); }
};
namespace Drivables
{
	TESForm* LookupForm(UInt32 id) { auto it=refs.find(id);return it==refs.end()?nullptr:it->second; }
	UInt32 BuiltinVehicleLow(UInt32 id) { return id; }
	void Log(const char*,...) {}
	bool RideVehicleRidden(UInt32) { return ridden; }
	UInt32 RideDriverForVehicle(UInt32) { return driver; }
	bool IsUnoccupiedCoasting(UInt32) { return coasting; }
	float VehicleSpeed(UInt32) { return speed; }
	UInt8* HkResolveBody(TESObjectREFR* ref,UInt8**,NiAVObject** root) { if(!ref)return nullptr;*root=ref->root;return (UInt8*)ref->body; }
	NiVector3 WorldDeltaToLocal(NiAVObject* root,const NiVector3& d) {
		const auto& m=root->m_transformWorld.rotate.cr;
		return {(m[0][0]*d.x+m[1][0]*d.y+m[2][0]*d.z)/root->m_transformWorld.scale,
			(m[0][1]*d.x+m[1][1]*d.y+m[2][1]*d.z)/root->m_transformWorld.scale,
			(m[0][2]*d.x+m[1][2]*d.y+m[2][2]*d.z)/root->m_transformWorld.scale};
	}
	namespace OneBody {
		bool IsHull(UInt32 id) { return refs.count(id); }
		UInt32 ProfileFormForRef(TESObjectREFR*) { return 0xC72; }
		bool IsBumped(UInt32) { return bumped; }
		bool ReadyForParkedAction(UInt32) { return parkedReady; }
		float Health(UInt32) { return health; }
	}
}
#define APC_REAR_RAMP_TEST
#include "../drivables/APCRearRamp.cpp"

using namespace Drivables::APCRearRamp;
static void Animate() { for(unsigned i=0;i<12;++i)Update(.1f); }

int main()
{
	NiNode model[2],root,ramp,marker;
	hkpShape shapes[4];
	hkpRigidBody templates[2],body;
	bhkWorldObject wrappers[2];bhkNiCollisionObject collisions[2];
	for(unsigned i=0;i<2;++i){templates[i].cdBody.shape=&shapes[i];wrappers[i].refObject=&templates[i];collisions[i].worldObj=&wrappers[i];model[i].m_collisionObject=&collisions[i];ModelLoader::models[i]=&model[i];}
	root.nodes={{"RearRamp",&ramp},{"MarineAPCRampRigv1",&marker}};
	TESObjectREFR hull;hull.refID=100;hull.root=&root;hull.body=&body;body.cdBody.shape=&shapes[2];refs[100]=&hull;
	PlayerCharacter player;player.position={-600,0,0};PlayerCharacter::instance=&player;
	const char* error=nullptr;
	assert(Supports(&hull));
	root.nodes.erase("MarineAPCRampRigv1");assert(!Supports(&hull));root.nodes["MarineAPCRampRigv1"]=&marker;
	ridden=true;assert(!Toggle(&hull,&error));ridden=false;
	coasting=true;assert(!Toggle(&hull));coasting=false;
	bumped=true;assert(!Toggle(&hull));bumped=false;
	driver=5;assert(!Toggle(&hull));driver=0;
	speed=1;assert(!Toggle(&hull));speed=0;
	parkedReady=false;assert(!Toggle(&hull));parkedReady=true;
	assert(Toggle(&hull));assert(IsOpen(100)&&BlocksMovement(100));
	loadCallback=[&]{assert(!Toggle(&hull));Reset();};
	Update(.1f);assert(!BlocksMovement(100)&&shapeChanges==0);
	assert(Toggle(&hull));
	body.writable=false;Update(.1f);assert(shapeChanges==0);body.writable=true;
	root.m_transformWorld.scale=2;Update(.1f);assert(shapeChanges==0);root.m_transformWorld.scale=1;
	presentCallback=[&]{++presentations;assert(body.cdBody.shape==&shapes[1]);};
	shapeCallback=[&]{assert(!Toggle(&hull));assert(!CloseForMount(&hull));};
	Animate();assert(shapeChanges==1&&presentations>0&&IsOpen(100));
	assert(std::fabs(ramp.m_transformLocal.rotate.cr[0][2]+1)<1e-5f);
	assert(std::fabs(ramp.m_transformLocal.rotate.cr[2][0]-1)<1e-5f);
	unsigned presented=presentations;Animate();assert(shapeChanges==1&&presentations==presented);
	player.position={-100,0,35};assert(!Toggle(&hull,&error));assert(!CloseForMount(&hull,&error));assert(IsOpen(100));
	player.position={-367,0,0};assert(!CloseForMount(&hull));
	player.position={-340,0,-20};assert(!CloseForMount(&hull));
	root.m_transformWorld.rotate={{{0,0,-1},{0,1,0},{1,0,0}}};
	player.position={0,0,-367};assert(!CloseForMount(&hull));
	root.m_transformWorld.rotate={{{1,0,0},{0,1,0},{0,0,1}}};
	root.m_transformWorld.translate={1000,0,0};root.m_transformWorld.rotate={{{0,-1,0},{1,0,0},{0,0,1}}};
	hull.position={1000,0,0};player.position={1000,-100,35};assert(!CloseForMount(&hull));
	root.m_transformWorld.translate={0,0,0};root.m_transformWorld.rotate={{{1,0,0},{0,1,0},{0,0,1}}};hull.position={0,0,0};
	player.position={-600,0,0};assert(!CloseForMount(&hull,&error));assert(!IsOpen(100)&&BlocksMovement(100));
	presentCallback=[&]{++presentations;assert(body.cdBody.shape==&shapes[0]);};
	Animate();assert(shapeChanges==2&&!BlocksMovement(100)&&CloseForMount(&hull));
	assert(std::fabs(ramp.m_transformLocal.rotate.cr[0][0]-1)<1e-5f);
	presentCallback={};
	assert(Toggle(&hull));Animate();
	NVSESerializationInterface save;Save(&save);assert(save.version==1&&save.data.size()==8);
	Reset();hull.refID=110;refs.erase(100);refs[110]=&hull;save.remap=10;Load(&save,1,8);assert(IsOpen(110)&&!IsOpen(100));
	Reset();hull.refID=100;refs.erase(110);refs[100]=&hull;save.remap=0;save.offset=0;
	Reset();Load(&save,1,8);assert(IsOpen(100));Animate();assert(body.cdBody.shape==&shapes[1]);
	assert(std::fabs(ramp.m_transformLocal.rotate.cr[0][2]+1)<1e-5f);
	hkpRigidBody foreignBody;foreignBody.cdBody.shape=&shapes[3];
	hull.body=&foreignBody;unsigned unchanged=shapeChanges;Update(.1f);
	assert(shapeChanges==unchanged&&foreignBody.cdBody.shape==&shapes[3]&&BlocksMovement(100));
	hull.body=&body;
	NiNode reloadedRoot=root,reloadedRamp=ramp;
	reloadedRoot.nodes["RearRamp"]=&reloadedRamp;
	hull.root=&reloadedRoot;body.cdBody.shape=&shapes[2];Update(.1f);
	assert(body.cdBody.shape==&shapes[1]&&std::fabs(reloadedRamp.m_transformLocal.rotate.cr[0][2]+1)<1e-5f);
	hull.root=&root;Update(.1f);
	body.cdBody.shape=&shapes[3];unsigned before=shapeChanges;Update(.1f);assert(shapeChanges==before&&BlocksMovement(100));assert(!Toggle(&hull));
	Forget(100);assert(!BlocksMovement(100));body.cdBody.shape=&shapes[2];
	assert(Toggle(&hull));
	shapeCallback=[&]{Reset();};before=presentations;Update(.1f);assert(!BlocksMovement(100)&&presentations==before);
	assert(Toggle(&hull));
	TESObjectREFR replacement=hull;replacement.root=&root;
	shapeCallback=[&]{refs[100]=&replacement;};body.cdBody.shape=&shapes[2];Update(.1f);assert(BlocksMovement(100));refs[100]=&hull;Forget(100);
	assert(Toggle(&hull));Animate();assert(!CloseForMount(&hull));
	player.position={-100,0,35};Update(.1f);assert(IsOpen(100)&&body.cdBody.shape==&shapes[1]);player.position={-600,0,0};
	Reset();save.offset=0;Load(&save,1,7);assert(!IsOpen(100));
	Save(&save);assert(save.data.size()==4);
	std::puts("apc rear-ramp lifecycle, collision ordering and serialization checks passed");
}

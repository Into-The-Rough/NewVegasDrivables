#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>
using UInt32 = uintptr_t;
using UInt16 = uint16_t;
using UInt8 = uint8_t;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiMatrix33 { float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}}; };
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale = 1;
	NiTransform& GetInverse(NiTransform& out){out={};for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)out.rotate.cr[i][j]=rotate.cr[j][i];float v[3]={translate.x,translate.y,translate.z};float* t=&out.translate.x;for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)t[i]-=out.rotate.cr[i][j]*v[j];return out;} };
struct hkVector4 { float x=0,y=0,z=0,w=0; hkVector4()=default; hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
struct hkTransform { struct { float cr[3][4] = {}; } rotation; hkVector4 translation; };
struct NiUpdateData { bool updateControllers=false; };
struct NiFixedString { std::string value; static NiFixedString Intern(const char* s) { return {s}; } };
struct hkpWorld { unsigned criticalOperationsLockCount=0; };
struct bhkShape;
struct hkpShape { bhkShape* shape=nullptr; };
struct bhkShape { hkpShape* refObject=nullptr; };
#include "../drivables/BucketLoaderProbe.h"
struct hkpMotion { enum { kMotionType_KeyframedRigid=4 }; unsigned type=4; struct { hkTransform transform; } motionState; hkVector4 linVelocity; };
struct hkpWorldObject { enum {kFilterFlag_Linked=128,kFilterFlag_NoCollision=64}; };
static std::function<void()> shapeCallback, targetCallback, loadCallback;
static unsigned shapeChanges, targets, loads, releases;
struct hkpRigidBody : hkpWorldObject
{
	unsigned collisionType=1;
	hkpWorld* pWorld=nullptr;
	struct { hkpShape* shape=nullptr; } cdBody;
	hkpMotion motion;
	UInt16 group=0;
	unsigned layerType=0,filterFlags=0;
	void SetShape(hkpShape* target){assert(pWorld&&!pWorld->criticalOperationsLockCount);++shapeChanges;cdBody.shape=target;if(shapeCallback){auto f=shapeCallback;shapeCallback={};f();}}
};
static std::function<void()> filterCallback, motionCallback, sceneCallback, probeCallback;
static unsigned filters, motions, scenes, probes;
static unsigned builds,wakes;
static bool failBuild,failWake,queueWake;
static std::function<void()> buildCallback,wakeCallback;
static NiTransform builtPose[3];
static hkpShape posedShape;
static bhkShape posedWrapper;
static hkTransform probeTargets[3];
struct bhkRigidBody
{
	hkpRigidBody* refObject=nullptr;
	bhkRigidBody* GetRigidBody(){return this;}
	void UpdateCollisionFilter(){++filters;if(filterCallback){auto f=filterCallback;filterCallback={};f();}}
};
struct NiAVObject;
struct bhkNiCollisionObject
{
	enum {kFlag_Active=1,kFlag_UseVelocity=32,kFlag_SetLocal=8,kFlag_Reset=64};
	unsigned flags=0;
	bhkRigidBody* worldObj=nullptr;
	NiAVObject* linkedNode=nullptr;
	void SetMotionType(unsigned type,bhkRigidBody* body,bool update){assert(update);body->refObject->motion.type=type;++motions;if(motionCallback){auto f=motionCallback;motionCallback={};f();}}
	void TargetNodeTransformToCollisionObj(){++targets;if(targetCallback){auto f=targetCallback;targetCallback={};f();}}
};
struct NiAVObject
{
	enum {kNiFlag_SelUpdRigid=16};
	NiAVObject* m_parent=nullptr;
	NiTransform m_transformLocal,m_transformWorld;
	bhkNiCollisionObject* m_collisionObject=nullptr;
	unsigned m_flags=0;
	std::map<std::string,NiAVObject*> named;
	NiAVObject* GetObjectByName(NiFixedString* name){auto found=named.find(name->value);return found==named.end()?nullptr:found->second;}
	void UpdateDownwardPass(NiUpdateData& data,unsigned){assert(!data.updateControllers);++scenes;if(sceneCallback){auto f=sceneCallback;sceneCallback={};f();}}
};
using NiNode=NiAVObject;
template<class T> void NiReplaceObject(T** slot,T* object){*slot=object;}
struct ModelLoader
{
	static NiNode* models[2];
	static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
	NiNode* LoadModel(const char* path,unsigned base,bool retain,bool flag,bool dontInc){assert(!base&&retain&&!flag&&!dontInc);++loads;if(loadCallback){auto f=loadCallback;loadCallback={};f();}return models[std::strstr(path,"_travel")?1:0];}
};
NiNode* ModelLoader::models[2];
static void ThisCall(unsigned address,ModelLoader*,const char*){assert(address==0x45A5E0);++releases;}
struct TESForm { UInt32 refID=0; unsigned typeID=1; };
constexpr unsigned kFormType_TESObjectREFR=1,LAYER_CLUTTER=4;
struct TESObjectREFR : TESForm
{
	NiNode* root=nullptr;
	bool deleted=false,disabled=false;
	bool IsDeleted(){return deleted;}
	bool GetDisabled(){return disabled;}
	NiNode* GetNiNode_v(){return root;}
};
static TESObjectREFR vehicle;
static UInt32 playerVehicle;
static float speed,health=100,simulationStep=.02f;
static bool probeClear=true;
static float TestSimulationStep(){return simulationStep;}
struct NVSESerializationInterface
{
	std::vector<UInt8> bytes;
	unsigned cursor=0;
	bool OpenRecord(unsigned,unsigned){bytes.clear();cursor=0;return true;}
	void WriteRecord32(UInt32 value){for(unsigned i=0;i<4;++i)bytes.push_back(UInt8(value>>(8*i)));}
	UInt32 ReadRecord32(){UInt32 out=0;for(unsigned i=0;i<4;++i)out|=UInt32(bytes.at(cursor++))<<(8*i);return out;}
	void WriteRecordData(const void* data,unsigned size){auto p=(const UInt8*)data;bytes.insert(bytes.end(),p,p+size);}
	unsigned ReadRecordData(void* data,unsigned size){if(cursor+size>bytes.size())return 0;memcpy(data,bytes.data()+cursor,size);cursor+=size;return size;}
	bool ResolveRefID(UInt32 id,UInt32* out){*out=id;return true;}
};
namespace Drivables
{
	constexpr unsigned kAddr_MatrixFromEuler=0xA59540;
	constexpr float kGameUnitsPerHavok=6.999125481f;
	TESForm* LookupForm(UInt32 id){return id==vehicle.refID?&vehicle:nullptr;}
	unsigned BuiltinVehicleLow(UInt32 id){return unsigned(id);}
	UInt32 GetPlayerVehicle(){return playerVehicle;}
	float VehicleSpeed(UInt32){return speed;}
	UInt32 VehicleFilterInfo(TESObjectREFR*,unsigned layer){return 0x42420000|layer;}
	namespace OneBody
	{
		bool IsHull(UInt32 id){return id==vehicle.refID;}
		UInt32 ProfileFormForRef(TESObjectREFR*){return 0xD42;}
		float Health(UInt32){return health;}
		bool IsBumped(UInt32){return false;}
	}
	namespace BucketLoaderProbe
	{
		bool Clear(hkpRigidBody* body,const hkTransform& target,float margin,const hkpRigidBody* const own[4],WakeList* wake){
			if(queueWake&&wake->count==0)wake->targets[wake->count++]={};
			assert(margin>=0&&margin<2);for(unsigned i=1;i<4;++i)if(body==own[i])probeTargets[i-1]=target;++probes;if(probeCallback){auto f=probeCallback;probeCallback={};f();}return probeClear;
		}
		bool Wake(const WakeTarget&){++wakes;if(wakeCallback){auto f=wakeCallback;wakeCallback={};f();}return !failWake;}
	}
	namespace BucketLoaderLoads { void Reset(){} }
	namespace BucketLoaderCollision
	{
		bhkShape* Build(hkpShape*,hkpShape* const[3],const NiTransform relative[3]){++builds;for(unsigned i=0;i<3;++i)builtPose[i]=relative[i];if(buildCallback){auto f=buildCallback;buildCallback={};f();}return failBuild?nullptr:&posedWrapper;}
		bool Replace(hkpRigidBody* body,bhkShape* shape){body->SetShape(shape->refObject);return true;}
		void Release(bhkShape*){}
	}
	NiVector3 WorldDeltaToLocal(NiAVObject*,const NiVector3& p){return p;}
	void Log(const char*,...){}
}
template<class R> R ThisCall(unsigned address,NiMatrix33* matrix,float x,float y,float z)
{
	assert(address==0xA59540&&x==0);
	*matrix={};
	float c=std::cos(y),s=std::sin(y);
	matrix->cr[0][0]=c;matrix->cr[0][2]=-s;matrix->cr[2][0]=s;matrix->cr[2][2]=c;
	if(z){c=std::cos(z);s=std::sin(z);*matrix={};matrix->cr[0][0]=c;matrix->cr[0][1]=s;matrix->cr[1][0]=-s;matrix->cr[1][1]=c;}
}
template<class R> R ThisCall(unsigned address,NiTransform* parent,NiTransform* out,NiTransform* local)
{
	assert(address==0x62C250);*out={};
 for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j){out->rotate.cr[i][j]=0;for(unsigned k=0;k<3;++k)out->rotate.cr[i][j]+=parent->rotate.cr[i][k]*local->rotate.cr[k][j];}
 float* t=&out->translate.x;const float* a=&parent->translate.x;const float* b=&local->translate.x;
 for(unsigned i=0;i<3;++i){t[i]=a[i];for(unsigned j=0;j<3;++j)t[i]+=parent->rotate.cr[i][j]*b[j];}return out;
}
#define BUCKET_LOADER_TEST
#include "../drivables/BucketLoader.cpp"

static hkpWorld world;
static hkpShape shapes[4];
static bhkShape shapeWrappers[4], templateShapeWrappers[2];
static hkpRigidBody bodies[4], foreign;
static bhkRigidBody wrappers[4];
static bhkNiCollisionObject collisions[4];
static NiNode root,mount,parts[3],marker,seat;
static NiNode templates[2];
static hkpShape templateShapes[2];
static hkpRigidBody templateBodies[2];
static bhkRigidBody templateWrappers[2];
static bhkNiCollisionObject templateCollisions[2];
static void Setup()
{
	using namespace Drivables::BucketLoader;
	Reset();vehicle={};vehicle.refID=0x123;vehicle.root=&root;playerVehicle=vehicle.refID;
	root={};mount={};marker={};seat={};
	world={};speed=0;health=100;simulationStep=.02f;probeClear=true;
	filters=motions=scenes=probes=0;
	shapeChanges=targets=loads=releases=0;
	filterCallback=motionCallback=sceneCallback=probeCallback={};
 builds=wakes=0;failBuild=failWake=queueWake=false;buildCallback=wakeCallback={};posedShape.shape=&posedWrapper;posedWrapper.refObject=&posedShape;
	shapeCallback=targetCallback=loadCallback={};
	s_attempted=false;
	for(unsigned i=0;i<2;++i){templates[i]={};templateShapes[i].shape=&templateShapeWrappers[i];templateShapeWrappers[i].refObject=&templateShapes[i];templateBodies[i]={};templateBodies[i].cdBody.shape=&templateShapes[i];templateWrappers[i]={&templateBodies[i]};templateCollisions[i]={};templateCollisions[i].worldObj=&templateWrappers[i];templates[i].m_collisionObject=&templateCollisions[i];ModelLoader::models[i]=&templates[i];s_templates[i]=nullptr;}
	root.named["BucketLoaderRigv1"]=&marker;root.named["RotControl"]=&mount;root.named["DriverSeat"]=&seat;
	mount.m_parent=&root;
	const char* names[]={"LoaderCabinYaw","LoaderBoomPitch","LoaderBucketCurl"};
	for(unsigned i=0;i<4;++i){shapes[i].shape=&shapeWrappers[i];shapeWrappers[i].refObject=&shapes[i];bodies[i]={};bodies[i].pWorld=&world;bodies[i].cdBody.shape=&shapes[i];wrappers[i]={&bodies[i]};collisions[i]={};collisions[i].worldObj=&wrappers[i];}
	root.m_collisionObject=&collisions[0];collisions[0].linkedNode=&root;
	for(unsigned i=0;i<3;++i){parts[i]={};parts[i].m_parent=i?&parts[i-1]:&mount;parts[i].m_collisionObject=&collisions[i+1];collisions[i+1].linkedNode=&parts[i];root.named[names[i]]=&parts[i];}
	Track(&vehicle);SetInput(vehicle.refID,{},true);Update(.02f);
}
static void Tick(Drivables::BucketLoader::Input input={},bool powered=true)
{
	Drivables::BucketLoader::SetInput(vehicle.refID,input,powered);Drivables::BucketLoader::Update(.02f);
}
int main()
{
	using namespace Drivables::BucketLoader;
	Setup();
	assert(loads==2&&releases==2&&shapeChanges==1&&bodies[0].cdBody.shape==&templateShapes[1]);
	for(unsigned i=1;i<4;++i){assert(bodies[i].motion.type==4);assert(bodies[i].group==0x4242);assert((collisions[i].flags&33)==33);assert(parts[i-1].m_flags&16);assert(bodies[i].filterFlags&64);}
	assert(Toggle(&vehicle,true));Tick({1,0,0});assert(CabinYaw(vehicle.refID)>0&&BlocksDriving(vehicle.refID));
	assert(shapeChanges==2&&bodies[0].cdBody.shape==&templateShapes[0]);
	for(unsigned i=1;i<4;++i)assert(!(bodies[i].filterFlags&64));
	unsigned oldTargets=targets;Tick();assert(targets==oldTargets+3);
	Tick({0,1,0});assert(parts[1].m_transformLocal.rotate.cr[2][0]>0);assert(probeTargets[1].rotation.cr[0][2]>0);
	float yaw=CabinYaw(vehicle.refID);
	simulationStep=.00002f;Tick({1,0,0});float slow=CabinYaw(vehicle.refID)-yaw;assert(slow>0&&slow<.000002f);
	yaw=CabinYaw(vehicle.refID);simulationStep=0;oldTargets=targets;Tick({1,0,0});assert(CabinYaw(vehicle.refID)==yaw&&targets==oldTargets);
	simulationStep=.2f;Tick({1,0,0});assert(CabinYaw(vehicle.refID)==yaw);
	simulationStep=.02f;Tick({1,0,0},false);assert(CabinYaw(vehicle.refID)==yaw);
	Update(.02f);assert(CabinYaw(vehicle.refID)==yaw);
	probeClear=false;Tick({1,0,0});assert(CabinYaw(vehicle.refID)==yaw&&Obstructed(vehicle.refID));
	probeClear=true;Tick({-1,0,0});assert(CabinYaw(vehicle.refID)<yaw&&!Obstructed(vehicle.refID));
	bodies[0].group=0x2345;Tick();for(unsigned i=1;i<4;++i)assert(bodies[i].group==0x2345);
	Tick({1,0,0});Stop(vehicle.refID);assert(!Working(vehicle.refID)&&BlocksDriving(vehicle.refID));
	assert(Toggle(&vehicle,true));assert(Toggle(&vehicle,true));for(unsigned i=0;i<20;++i)Tick();assert(!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));Tick({1,0,0});NVSESerializationInterface ser;Save(&ser);Reset();Load(&ser,1,unsigned(ser.bytes.size()));assert(CabinYaw(vehicle.refID)>0);SetInput(vehicle.refID,{},true);Update(.02f);assert(!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));unsigned oldScenes=scenes,oldProbes=probes;probeCallback=[](){Reset();};Tick({1,0,0});assert(scenes==oldScenes&&probes==oldProbes+1&&!BlocksDriving(vehicle.refID));
	Setup();bodies[0].group=0x3333;oldScenes=scenes;filterCallback=[](){Reset();};Tick();assert(scenes==oldScenes&&!BlocksDriving(vehicle.refID));
	Setup();bodies[1].motion.type=5;oldScenes=scenes;motionCallback=[](){Reset();};Tick();assert(scenes==oldScenes&&!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));foreign=bodies[1];wrappers[1].refObject=&foreign;oldScenes=scenes;Tick({1,0,0});assert(scenes==oldScenes&&Obstructed(vehicle.refID));
	Setup();sceneCallback=[](){Reset();};assert(Toggle(&vehicle,true));Tick({1,0,0});assert(!BlocksDriving(vehicle.refID));
	Setup();world.criticalOperationsLockCount=1;oldScenes=scenes;assert(Toggle(&vehicle,true));Tick({1,0,0});assert(scenes==oldScenes);
	Pose p;for(unsigned i=0;i<5000;++i){p=Advance(p,{1,-1,1},.02f,false);assert(Valid(p));}assert(p.dump==0&&p.lift==kLiftMin);
	for(unsigned i=0;i<5000;++i){p=Advance(p,{-1,1,1},.02f,false);assert(Valid(p));}assert(p.dump==kDumpMax);
	for(unsigned i=0;i<5000;++i){p=Advance(p,{0,-1,0},.02f,false);assert(Valid(p));}assert(p.lift==kDumpLift);
	for(unsigned i=0;i<5000&&!Stowed(p);++i){p=Advance(p,{},.02f,true);assert(Valid(p));}assert(Stowed(p));
	Setup();assert(Toggle(&vehicle,true));Tick({1,0,0});float savedYaw=CabinYaw(vehicle.refID);
	OnWorldReset(true);PrepareLoad();OnPostLoad(false);assert(CabinYaw(vehicle.refID)==savedYaw&&!Working(vehicle.refID));
	OnWorldReset(true);ClearPersistent(true);OnPostLoad(false);assert(CabinYaw(vehicle.refID)==savedYaw);
	OnWorldReset(true);OnPostLoad(true);assert(CabinYaw(vehicle.refID)==0);
	Setup();assert(Toggle(&vehicle,true));Tick({1,0,0});savedYaw=CabinYaw(vehicle.refID);Save(&ser);
	OnWorldReset(true);PrepareLoad();Load(&ser,1,unsigned(ser.bytes.size()));OnPostLoad(true);assert(CabinYaw(vehicle.refID)==savedYaw);
	OnWorldReset(false);assert(CabinYaw(vehicle.refID)==0);
	Setup();assert(Toggle(&vehicle,true));oldScenes=scenes;probeCallback=[](){Stop(vehicle.refID);};Tick({1,0,0});assert(scenes==oldScenes&&CabinYaw(vehicle.refID)==0);
	Setup();oldScenes=scenes;assert(Toggle(&vehicle,true));shapeCallback=[](){Reset();};Tick();assert(scenes==oldScenes&&!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));shapeCallback=[](){bodies[0].cdBody.shape=&shapes[0];};Tick();assert(Obstructed(vehicle.refID)&&BlocksDriving(vehicle.refID));
	Setup();foreign=bodies[0];wrappers[0].refObject=&foreign;Tick();assert(Obstructed(vehicle.refID)&&shapeChanges==1);
	Setup();assert(Toggle(&vehicle,true));oldTargets=targets;targetCallback=[](){Forget(vehicle.refID);};Tick();assert(targets==oldTargets+1&&!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));Tick();assert(Toggle(&vehicle,true));Tick();assert(!BlocksDriving(vehicle.refID)&&bodies[0].cdBody.shape==&templateShapes[1]);
	Setup();assert(Toggle(&vehicle,true));probeClear=false;Tick({1,0,0});assert(Obstructed(vehicle.refID));assert(Toggle(&vehicle,true));Tick();assert(!BlocksDriving(vehicle.refID)&&!Obstructed(vehicle.refID));
	Setup();oldScenes=scenes;world.criticalOperationsLockCount=1;assert(Toggle(&vehicle,true));Tick();assert(shapeChanges==1&&scenes==oldScenes);
	Setup();Reset();s_attempted=false;s_templates[0]=s_templates[1]=nullptr;Track(&vehicle);SetInput(vehicle.refID,{},true);loadCallback=[](){Reset();};oldScenes=scenes;Update(.02f);assert(scenes==oldScenes&&!BlocksDriving(vehicle.refID));
	Setup();Reset();s_attempted=false;s_templates[0]=s_templates[1]=nullptr;ModelLoader::models[1]=nullptr;Track(&vehicle);Tick();assert(BlocksDriving(vehicle.refID));
	Setup();parts[0].m_transformLocal.translate={0,0,104.0763f};parts[1].m_transformLocal.translate={187.2f,0,37.1f};parts[2].m_transformLocal.translate={593.3f,0,47.75f};
	assert(Toggle(&vehicle,true));for(unsigned i=0;i<250;++i)Tick({0,1,0});
	float raised=Find(vehicle.refID)->pose.lift;assert(raised>.29f);assert(Toggle(&vehicle,true));Tick();
	assert(!BlocksDriving(vehicle.refID)&&builds==1&&Find(vehicle.refID)->pose.lift==raised&&builtPose[2].translate.z>350);
	for(unsigned i=0;i<50;++i){speed=2;Tick();}assert(builds==1&&Find(vehicle.refID)->pose.lift==raised);
	speed=0;assert(Toggle(&vehicle,true));Tick({1,0,0});assert(Toggle(&vehicle,true));Tick();assert(builds==2&&!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));Tick({0,1,0});assert(Toggle(&vehicle,true));failBuild=true;Tick();assert(BlocksDriving(vehicle.refID));failBuild=false;Tick();assert(!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));Tick({0,1,0});assert(Toggle(&vehicle,true));filterCallback=[](){world.criticalOperationsLockCount=1;};Tick();assert(BlocksDriving(vehicle.refID));world.criticalOperationsLockCount=0;Tick();assert(!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));Tick({0,1,0});assert(Toggle(&vehicle,true));buildCallback=[](){Reset();};oldScenes=scenes;Tick();assert(scenes==oldScenes&&!BlocksDriving(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));queueWake=true;Tick({0,1,0});assert(wakes==1&&!Obstructed(vehicle.refID));
	Setup();assert(Toggle(&vehicle,true));queueWake=true;failWake=true;Tick({0,1,0});assert(wakes==1&&Obstructed(vehicle.refID)&&Find(vehicle.refID)->pose.lift==0);
	Setup();assert(Toggle(&vehicle,true));queueWake=true;wakeCallback=[](){Reset();};oldScenes=scenes;Tick({0,1,0});assert(scenes==oldScenes&&!BlocksDriving(vehicle.refID));
	Setup();queueWake=true;Tick();assert(wakes==1&&!BlocksDriving(vehicle.refID));
	oldProbes=probes;simulationStep=0;Tick();assert(probes==oldProbes);
	puts("bucket loader native-contract and lifetime harness passed");
}

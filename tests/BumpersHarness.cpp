#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

using UInt32 = unsigned;
using UInt8 = unsigned char;
constexpr unsigned kFormType_TESObjectREFR = 1;
struct NiVector3 {
	float x=0,y=0,z=0;
	NiVector3()=default;
	NiVector3(float a,float b,float c):x(a),y(b),z(c){}
};
struct NiMatrix33 { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; };
struct NiTransform {
	NiMatrix33 rotate; NiVector3 translate; float scale=1;
	NiTransform()=default;
	NiTransform(const NiTransform& t):rotate(t.rotate),translate(t.translate),scale(-999){}
};
struct NiFixedString { const char* value; static NiFixedString Intern(const char* s){return {s};} };
struct NiAVObject {
	NiTransform m_transformLocal,m_transformWorld;
	unsigned m_flags=14;
	const char* name="";
	NiAVObject* child[16]={};
	NiAVObject* GetNiNode(){return this;}
	NiAVObject* GetNiGeometry(){return this;}
	NiAVObject* GetObjectByName(NiFixedString* key){for(auto n:child)if(n&&!strcmp(n->name,key->value))return n;return nullptr;}
	NiMatrix33& LocalRotate(){return m_transformLocal.rotate;}
	NiMatrix33& WorldRotate(){return m_transformWorld.rotate;}
	NiVector3& LocalTranslate(){return m_transformLocal.translate;}
	NiVector3& WorldTranslate(){return m_transformWorld.translate;}
	void SetHidden(bool h){m_flags=(m_flags&~1u)|unsigned(h);}
};
struct TESForm { unsigned typeID=1,refID=0,flags=0; };
class TESObjectREFR:public TESForm {
public:
	void* parentCell=this;
	void* physics=nullptr;
	TESForm* baseForm=nullptr;NiAVObject* root=nullptr;
	bool deleted=false,disabled=false,hull=true,enabled=true;
	unsigned profile=0;float health=1000;
	NiVector3 position;
	bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
	NiAVObject* GetRefNiNode(){return root;}
};
class Projectile:public TESObjectREFR {
public:
	static constexpr unsigned kProjFlag_Bit0FUnk=0x8000;
	void* sourceRef=this;void* sourceWeap=this;
	bool hasImpacted=false;unsigned projFlags=0;float hitDamage=30;
	struct List{bool empty=true;bool Empty(){return empty;}} impactDataList;
	NiVector3 position,vector104;
};
struct Config {bool bumperDamage=true,hoodDamage=true,glassShatter=true; float mass=1500; const char* sndBodyKnock=""; const char* sndBump=""; const char* sndHeadlamp="";} config;
struct hkVector4 {
	float x=0,y=0,z=0,w=0;
	hkVector4()=default;
	hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}
	hkVector4 PS() const {return *this;}
	void SetPS(hkVector4 v){*this=v;}
};
struct HkMatrix {
	float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};
	hkVector4 MultiplyVector(hkVector4 v) const {hkVector4 r;for(unsigned i=0;i<3;++i)(&r.x)[i]=cr[i][0]*v.x+cr[i][1]*v.y+cr[i][2]*v.z;return r;}
};
struct hkTransform {HkMatrix rotation;hkVector4 translation;};
struct hkDiagonal {hkVector4 pt0,pt1;};
struct hkpShape {
	float minimum[3]={-252.53f/7,-95.f/7,20.f/7},maximum[3]={190.f/7,95.f/7,122.f/7};
	void GetSpaceDiagonal(hkTransform* t,float margin,hkDiagonal* out){
		//native D26230: transformed center +/- absolute rotated half extents
		for(unsigned r=0;r<3;++r){
			float center=(&t->translation.x)[r],extent=margin;
			for(unsigned k=0;k<3;++k){center+=t->rotation.cr[k][r]*(minimum[k]+maximum[k])*.5f;
				extent+=fabsf(t->rotation.cr[k][r])*(maximum[k]-minimum[k])*.5f;}
			(&out->pt0.x)[r]=center-extent;(&out->pt1.x)[r]=center+extent;
		}
	}
};
struct hkpMotion {
	enum MotionType {
		kMotionType_Dynamic = 1,
		kMotionType_Sphere,
		kMotionType_Box,
		kMotionType_KeyframedRigid,
		kMotionType_FixedRigid,
		kMotionType_ThinBox,
		kMotionType_Character
	};
};
struct Motion {
	unsigned type=2;
	float bodyMassInv=1.0f/1500.0f;
	NiVector3 inertia{.1f,.2f,.3f};
	NiVector3 linVelocity{10,20,30},angVelocity{.1f,.2f,.3f};
	struct State {hkTransform transform;}motionState;
};
struct hkpRigidBody {Motion motion;void* pWorld=(void*)1;unsigned collisionType=1,layerType=35,count=1,group=0;
	hkpShape shape;struct CdBody {hkpShape* shape;} cdBody{&shape};} body;
static std::map<unsigned,TESForm*> forms;
static unsigned now=1000,updates=0,spawns=0,picks=0;
static bool spawnSuccess=true,pickSuccess=true;
static void(*onUpdate)()=nullptr;static void(*onSpawn)()=nullptr;
static NiTransform launch;static NiVector3 launchVelocity,launchAngular;
static TESForm* LookupForm(unsigned id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
static unsigned GetTickCount(){return now;}
namespace HavokBody {constexpr float kVelScale=.0699219f;}
namespace Drivables {
	static unsigned SharedVehicleForm(unsigned form){return form;}
	static unsigned BuiltinVehicleLow(unsigned form){return (form >> 24) <= 1 ? form & 0xFFFFFF : 0;}
#ifndef BUMPER_CONTACTS_TEST
	namespace BumperContacts { void Bind(TESObjectREFR*){} void Forget(unsigned){} void Reset(){} }
#endif
	static float s_hkImpScale=1;
	static void Log(const char*,...){}
	static void NoteSeenVehicle(unsigned){}
	static Config* ProfileForVehicle(TESObjectREFR* v){config.bumperDamage=v&&v->enabled;return v?&config:nullptr;}
	static UInt8* GetVehicleNode(TESObjectREFR* v){return v?(UInt8*)v->root:nullptr;}
	static void UpdateSceneObject(UInt8*){++updates;if(onUpdate)onUpdate();}
	static UInt8* HkResolveBody(TESObjectREFR* v, UInt8** w, NiAVObject** root)
	{
		*root = v ? v->root : nullptr;
		*w = v && v->physics ? (UInt8*)v->physics : (UInt8*)&body;
		return *w;
	}
	static NiVector3 WorldDeltaToLocal(NiAVObject* r,const NiVector3& v){
		auto& m=r->WorldRotate().cr;float s=r->m_transformWorld.scale;if(fabsf(s)<.001f)s=1;
		return {(m[0][0]*v.x+m[1][0]*v.y+m[2][0]*v.z)/s,
			(m[0][1]*v.x+m[1][1]*v.y+m[2][1]*v.z)/s,(m[0][2]*v.x+m[1][2]*v.y+m[2][2]*v.z)/s};
	}
	namespace OneBody {
		bool IsHull(unsigned id){auto f=LookupForm(id);return f&&f->typeID==1&&((TESObjectREFR*)f)->hull;}
		unsigned ProfileFormForRef(TESObjectREFR* v){return v->profile;}
		float Health(unsigned id){auto f=LookupForm(id);return f?((TESObjectREFR*)f)->health:0;}
		unsigned MigratedHullFor(unsigned){return 0;}
		unsigned CopyHullRefs(unsigned low,unsigned* refs,unsigned capacity){
			unsigned count=0;
			for(auto entry:forms){
				if(count==capacity)break;
				auto v=(TESObjectREFR*)entry.second;
				if(v->typeID==1&&v->hull&&v->profile==low&&v->health>0)refs[count++]=entry.first;
			}
			return count;
		}
		unsigned CopyHullRefsForProfile(unsigned profile,unsigned* refs,unsigned capacity){return CopyHullRefs(profile,refs,capacity);}
		unsigned CopyHullRefsAfter(unsigned after,unsigned* refs,unsigned capacity,bool includeDestroyed=false){
			unsigned count=0;
			for(auto it=forms.upper_bound(after);it!=forms.end()&&count<capacity;++it){
				auto v=(TESObjectREFR*)it->second;
				if(v->typeID==1&&v->hull&&(includeDestroyed||v->health>0))refs[count++]=it->first;
			}
			return count;
		}
	}
	namespace BonnetDebris {
		bool Spawn(TESObjectREFR*,unsigned,const NiTransform& p,const NiVector3& v,const NiVector3& a){
			++spawns;launch.rotate=p.rotate;launch.translate=p.translate;launch.scale=p.scale;
			launchVelocity=v;launchAngular=a;if(onSpawn)onSpawn();return spawnSuccess;
		}
	}
}
static bool (*trianglePick)(NiAVObject*,NiVector3,NiVector3,float&)=nullptr;
struct NiPick {
	enum {PICK_FIRST=1,SORT_YES=0,INTERSECT_TRIANGLE=1,COORDS_WORLD=1};
	int pickType=-1,sortType=-1,intersectType=-1,coordType=-1;
	bool bFrontOnly=true,observeCull=false;unsigned numResults=0;
	struct Result{NiAVObject* result;float distance;};Result hit;
	struct Results{Result* hit=nullptr;unsigned Size(){return hit?1:0;}Result* operator[](unsigned){return hit;}}results;
	explicit NiPick(NiAVObject* n):hit{n,100}{}
	bool Pick(NiVector3 origin,NiVector3 d){
		++picks;assert(pickType==1&&sortType==0&&intersectType==1&&coordType==1&&!bFrontOnly);
		assert(fabsf(d.x*d.x+d.y*d.y+d.z*d.z-1)<.0001f);
		if(!pickSuccess||(observeCull&&(hit.result->m_flags&1)))return false;
		if(trianglePick&&!trianglePick(hit.result,origin,d,hit.distance))return false;
		numResults=1;results.hit=&hit;return true;
	}
};
struct NVSESerializationInterface {
	std::vector<unsigned char> bytes;unsigned cursor=0,type=0,version=0;
	std::vector<std::pair<unsigned,unsigned>> remaps;
	bool OpenRecord(unsigned t,unsigned v){type=t;version=v;bytes.clear();return true;}
	void WriteRecord32(unsigned x){WriteRecordData(&x,4);}
	void WriteRecordData(const void* p,unsigned n){auto b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+n);}
	unsigned ReadRecord32(){unsigned x=0;ReadRecordData(&x,4);return x;}
	unsigned ReadRecordData(void* p,unsigned n){if(cursor+n>bytes.size())return 0;memcpy(p,bytes.data()+cursor,n);cursor+=n;return n;}
	bool ResolveRefID(unsigned saved,UInt32* id){for(auto pair:remaps)if(pair.first==saved){*id=pair.second;return *id!=0;}*id=saved;return saved!=0;}
};
#define BUMPERS_TEST
#include "../drivables/Bumpers.cpp"

using namespace Drivables;
struct Fixture {
	TESForm base;TESObjectREFR ref;NiAVObject root,front,rear;
	Fixture(unsigned id,unsigned low){
		base.refID=0x01010000+id;ref.refID=id;ref.profile=low;ref.baseForm=&base;ref.root=&root;forms[id]=&ref;
		root.child[0]=&front;root.child[1]=&rear;front.name="BumperFront";rear.name="BumperRear";
		front.WorldTranslate()={100,200,300};rear.WorldTranslate()={-100,200,300};
	}
	~Fixture(){forms.erase(ref.refID);}
};
static void ResetDuringCallback(){onSpawn=onUpdate=nullptr;Bumpers::Reset();}
static void Reenter(){Bumpers::QueueCrash((TESObjectREFR*)LookupForm(1),0,100);Bumpers::Update();}

#ifndef BUMPER_MESH_TEST
int main()
{
	using namespace Bumpers;
	Fixture death(1,0xB17),truck(2,0xAFE),unknown(3,99);
	assert(BumperDamage::CrashDamage(5)==0&&BumperDamage::CrashDamage(6)==12);
	assert(BumperDamage::CrashDamage(std::numeric_limits<float>::infinity())==0);
	Apply(&death.ref);unsigned wrote=updates;Apply(&death.ref);assert(updates==wrote);
	Projectile p;p.position={350,0,34};NiVector3 contact{230,0,34};
	const auto& deathPart=BumperProfiles::Find(0xB17)->parts[0];
	for(auto logged:{NiVector3{204.4f,10.4f,31.4f},NiVector3{205.1f,16,35.9f},NiVector3{205.3f,42,37.3f}})
		assert(BumperDamage::NearContact(deathPart,&logged.x,0));
	for(unsigned side=0;side<2;++side){
		const auto& part=BumperProfiles::Find(0xAFE)->parts[side];
		assert(part.contactInset==16);
		NiVector3 boundary{side?part.maximum[0]+16:part.minimum[0]-16,0,(part.minimum[2]+part.maximum[2])*.5f};
		assert(BumperDamage::NearContact(part,&boundary.x,side));
		boundary.x+=side?.1f:-.1f;
		assert(!BumperDamage::NearContact(part,&boundary.x,side));
	}
	Shot shot=CaptureShot(&p,&death.ref,contact);assert(shot.refID==1&&shot.side==0);
	p.sourceWeap=nullptr;assert(!CaptureShot(&p,&death.ref,contact).refID);p.sourceWeap=&p;
	p.hasImpacted=true;assert(!CaptureShot(&p,&death.ref,contact).refID);p.hasImpacted=false;
	p.impactDataList.empty=false;assert(!CaptureShot(&p,&death.ref,contact).refID);p.impactDataList.empty=true;
	p.projFlags=0x8000;assert(!CaptureShot(&p,&death.ref,contact).refID);p.projFlags=0;
	pickSuccess=false;assert(!CaptureShot(&p,&death.ref,contact).refID);pickSuccess=true;
	assert(!CaptureShot(&p,&death.ref,{0,0,34}).refID);
	assert(!CaptureShot(&p,&death.ref,{230,0,140}).refID);
	assert(!CaptureShot(&p,&unknown.ref,contact).refID);
	ApplyShot(shot);auto state=Find(1,0xB17);assert(state&&state->damage[0]==30);
	assert(fabsf(death.front.LocalRotate().cr[2][1]-.099833f)<1e-6f);
	death.ref.enabled=false;Apply(&death.ref);assert(death.front.LocalRotate().cr[2][1]==0);death.ref.enabled=true;
	Apply(&death.ref);assert(death.front.LocalRotate().cr[2][1]>.09f);
	ApplyShot(shot);assert(state->damage[0]==60&&!spawns);
	onSpawn=Reenter;ApplyShot(shot);onSpawn=nullptr;
	assert(state->damage[0]==80&&spawns==1&&(death.front.m_flags&1)&&!s_crashCount);
	assert(launch.scale==1&&launchVelocity.x>body.motion.linVelocity.x&&launchVelocity.z>body.motion.linVelocity.z);
	assert(launchAngular.y>body.motion.angVelocity.y);
	ApplyShot(shot);assert(spawns==1);
	assert(!CaptureShot(&p,&death.ref,contact).refID);
	Repair(&death.ref);assert(!Find(1,0xB17)&&!(death.front.m_flags&1));
	ApplyShot(shot);assert(!Find(1,0xB17));
	shot=CaptureShot(&p,&death.ref,contact);shot.damage=100;
	spawnSuccess=false;ApplyShot(shot);spawnSuccess=true;
	assert(Find(1,0xB17)->damage[0]==0&&!(death.front.m_flags&1));
	onUpdate=ResetDuringCallback;unsigned spawned=spawns;ApplyShot(shot);
	assert(spawns==spawned&&!Find(1,0xB17));Update();
	QueueCrash(&truck.ref,0,5);assert(!s_crashCount);
	QueueCrash(&truck.ref,0,10);QueueCrash(&truck.ref,0,9);QueueCrash(&truck.ref,1,9);
	assert(s_crashCount==2);Update();assert(!s_crashCount);
	auto ts=Find(2,0xAFE);assert(ts&&ts->damage[0]==60&&ts->damage[1]==48);
	QueueCrash(&truck.ref,0,10);Update();assert(ts->damage[0]==60);
	now+=751;QueueCrash(&truck.ref,0,10);Update();assert(ts->damage[0]==120);
	NVSESerializationInterface ser;Save(&ser);assert(ser.type=='DRVB'&&ser.version==2);
	NVSESerializationInterface remapped;
	remapped.WriteRecord32(1);remapped.WriteRecord32(0xFF000123);remapped.WriteRecord32(0x02000AFE);
	const float savedDamage[]={60,48};remapped.WriteRecordData(savedDamage,sizeof(savedDamage));
	remapped.remaps={{0xFF000123,2},{0x02000AFE,0x01000AFE}};
	Reset();Load(&remapped,2,remapped.bytes.size());
	assert(Find(2,0x01000AFE)&&Find(2,0x01000AFE)->damage[0]==60&&!Find(2,0xAFE));
	remapped.cursor=0;remapped.remaps={{0xFF000123,2}};Reset();Load(&remapped,2,remapped.bytes.size());
	assert(!Find(2,0x02000AFE)&&!Find(2,0xAFE));
	remapped.cursor=0;remapped.remaps={{0xFF000123,2},{0x02000AFE,0}};Load(&remapped,2,remapped.bytes.size());
	assert(!Find(2,0x01000AFE));
	Reset();Load(&ser,2,ser.bytes.size());Apply(&truck.ref);
	ts=Find(2,0xAFE);assert(ts&&ts->damage[0]==120&&ts->damage[1]==48);
	unsigned size=ser.bytes.size();ser.cursor=0;Reset();Load(&ser,1,size-1);assert(!Find(2,0xAFE));
	ser.cursor=0;Load(&ser,1,size);truck.ref.enabled=false;
	QueueCrash(&truck.ref,0,100);assert(!s_crashCount);truck.ref.enabled=true;
	shot={2,truck.base.refID,0xAFE,s_generation,0,30};truck.ref.health=0;
	ApplyShot(shot);assert(Find(2,0xAFE)->damage[0]==120);truck.ref.health=1000;
	shot.baseID++;ApplyShot(shot);assert(Find(2,0xAFE)->damage[0]==120);shot.baseID--;
	onSpawn=ResetDuringCallback;ApplyShot(shot);assert(!Find(2,0xAFE));Update();
	assert(!(truck.front.m_flags&1));
	QueueCrash(&death.ref,1,20);assert(!s_crashCount);
	puts("bumper production harness PASS");
}
#endif

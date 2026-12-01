#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdarg>
#include <vector>
#include <limits>
#include "../dynamics/HavokBody.h"
#include "../dynamics/MotorcycleStance.h"
struct hkMatrix3x4;
namespace FlightQuery { struct Params {
		bool strictRecovery = false, parkedRighting = false;
		const hkMatrix3x4* rotation = nullptr;
		unsigned excludeRefID[20] = {};
}; }
using UInt32=unsigned;
using UInt8=unsigned char;
constexpr unsigned kFormType_TESObjectREFR=1;
constexpr float kGameUnitsPerHavok=7, kHavokPerGameVel=1.0f/70;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
struct NiMatrix33 { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; };
struct hkVector4 { float x=0,y=0,z=0,w=0; hkVector4()=default; hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
struct hkMatrix3x4 { float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}}; };
struct hkQuaternion {
	float x=0,y=0,z=0,w=1;
	hkQuaternion()=default;
	hkQuaternion(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}
	void operator=(const hkMatrix3x4& m) {
		float row[9]; for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)row[i*3+j]=m.cr[j][i];
        auto q=HavokBody::RotationFromMatrix(row);
        x=q.x;y=q.y;z=q.z;w=q.w;
	}
};
struct Collision { void CollisionObjTransformToTargetNode(){} } collision;
struct NiFixedString { const char* name; static NiFixedString Intern(const char* s){return {s};} };
struct NiAVObject {
	unsigned m_flags=14;
	struct Transform {NiMatrix33 rotate;NiVector3 translate;float scale=1;} m_transformWorld;
	Collision* m_collisionObject=&collision;
	NiAVObject* stand[2]={};
	NiMatrix33& WorldRotate(){return m_transformWorld.rotate;}
	NiVector3& WorldTranslate(){return m_transformWorld.translate;}
	NiAVObject* GetObjectByName(NiFixedString* key){return stand[strstr(key->name,"Down") ? 1:0];}
	void SetHidden(bool hide){m_flags=(m_flags&~1u)|unsigned(hide);}
} root,up,down;
class TESObjectREFR {
public:
	unsigned refID=1,typeID=1;void* parentCell=this;
	NiVector3 position,rotation;
	bool deleted=false,disabled=false;
	bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
	NiAVObject* GetRefNiNode(){return &root;}
} vehicle;
struct TESForm {bool IsActor(){return false;}};
struct PlayerCharacter : TESObjectREFR {
	static PlayerCharacter* GetSingleton() { return nullptr; }
};
struct hkpRigidBody {
	void* pWorld=this;
	struct Motion {
		hkVector4 linVelocity, angVelocity;
		struct State {
			struct Transform {
				hkMatrix3x4 rotation;
				hkVector4 translation;
			} transform;
		} motionState;
	} motion;
} body,replacement;
bool replaced=false,replacedDuringSet=false,deletedDuringSet=false,groundHit=true,clear=true;
float groundPitch=0,groundRoll=0;
unsigned writes = 0, casts = 0, probes = 0, resets = 0, excludedRider = 0;
constexpr unsigned kRider = 7;
struct bhkRigidBody {
	void SetPositionAndRotation(hkVector4* p,hkQuaternion* q){
		++writes;body.motion.motionState.transform.translation=*p;
		root.WorldTranslate()={p->x*7,p->y*7,p->z*7};
		float m[9];HavokBody::MatrixFromRotation({q->x,q->y,q->z,q->w},m);
		memcpy(root.WorldRotate().cr,m,sizeof(m));
		if(deletedDuringSet)vehicle.deleted=true;
		if(replacedDuringSet)replaced=true;
	}
} wrapper;
UInt8* HkResolveBody(TESObjectREFR* v,UInt8** w,NiAVObject** r){
	if(!v || v->deleted)return nullptr;
	*w=(UInt8*)&wrapper;*r=&root;return (UInt8*)(replaced ? &replacement:&body);
}
TESObjectREFR* LookupForm(unsigned id){return id==1 ? &vehicle:nullptr;}
NiVector3 SceneWorldAngles(const NiMatrix33& m){return {0,0,atan2f(m.cr[1][0],m.cr[0][0])};}
void UpdateSceneObject(UInt8*){}
void ResetParkedPoseChannels(TESObjectREFR*){++resets;}
unsigned VehicleFilterInfo(TESObjectREFR*,unsigned layer){assert(layer==37);return 37;}
bool ProbeGround(float x,float y,float,unsigned,float* z,int* material,TESForm** base,
	TESObjectREFR*,TESObjectREFR*,void*,void*,NiVector3* normal){
	++probes;*z=x*tanf(groundPitch)-y*tanf(groundRoll);*material=0;*base=nullptr;
	*normal={0,0,1};return groundHit;
}
void Log(const char*,...){}
struct Session {bool passiveMotion=false;} session,*s_cur=&session;
bool s_driving=true,s_airborne=false,s_rollover=false,s_impactBailoutPending=false,s_balanceBailoutPending=false;
unsigned s_vehRefID=1,s_mountPhase=2;
HavokBody::PhysicalRolloverState s_hkRollover;
namespace Drivables { UInt32 BuiltinVehicleLow(UInt32 id){return id;} }
unsigned profileID = MotorcycleStance::kProfile;
namespace Drivables::OneBody {
	bool IsHull(unsigned id){return id==1;}
	unsigned ProfileFormForRef(TESObjectREFR*) { return profileID; }
	float Health(unsigned){return 1000;}
}
namespace FlightQuery {
	bool Execute(TESObjectREFR*,const FlightShell::CastRequest& r,FlightShell::CastResult& out,const Params& p){
		++casts;
		assert(p.rotation && p.strictRecovery && p.parkedRighting && p.excludeRefID[0] == 1);
		excludedRider = p.excludeRefID[2];
		assert(r.kind==FlightShell::kCastOverlapVerify && r.shape==FlightShell::kShapeExactLive && !r.useLiveOrientation);
		out={};out.valid=true;out.startOverlap=!clear;return true;
	}
}
struct NVSESerializationInterface {
	std::vector<unsigned char> bytes;unsigned cursor=0;
	bool OpenRecord(unsigned,unsigned){return true;}
	void WriteRecord32(unsigned v){WriteRecordData(&v,4);}
	void WriteRecordData(const void* p,unsigned size){auto b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+size);}
	unsigned ReadRecord32(){unsigned v=0;ReadRecordData(&v,4);return v;}
	unsigned ReadRecordData(void* p,unsigned size){if(cursor+size>bytes.size())return 0;memcpy(p,bytes.data()+cursor,size);cursor+=size;return size;}
	bool ResolveRefID(unsigned saved,unsigned* id){*id=saved;return saved==1;}
};
float tyreDrop[2]={};
float TyreDropWorld(TESObjectREFR*,unsigned t){return tyreDrop[t];}
float hullRest = 0;
unsigned hullReads = 0;
float HullRestWorld(TESObjectREFR*)
{
	++hullReads;
	return hullRest;
}
#define MOTORCYCLE_PARKING_TEST
#include "../drivables/MotorcycleParking.cpp"

void ResetFixture(){
	Drivables::MotorcycleParking::Reset();vehicle=TESObjectREFR();root=NiAVObject();up=NiAVObject();down=NiAVObject();
	root.stand[0]=&up;root.stand[1]=&down;down.m_flags|=1;
	body=hkpRigidBody();body.motion.motionState.transform.translation.z=-4.2f/7;
	root.WorldTranslate().z=vehicle.position.z=-4.2f;
	s_mountPhase=2;s_driving=true;s_vehRefID=1;session={};s_airborne=s_rollover=false;
	s_hkRollover={};s_impactBailoutPending=s_balanceBailoutPending=false;
	replaced=replacedDuringSet=deletedDuringSet=false;groundHit=clear=true;groundPitch=groundRoll=0;writes=casts=probes=resets=0;
	tyreDrop[0] = tyreDrop[1] = 0;
	hullRest = 0;
	hullReads = 0;
}
//the body sits this far under its level stance
void SinkFixture(float under)
{
	ResetFixture();
	body.motion.motionState.transform.translation.z = (-4.2f - under) / 7;
	root.WorldTranslate().z = vehicle.position.z = -4.2f - under;
}
int main(){
	using namespace Drivables::MotorcycleParking;
	ResetFixture();
	for(unsigned i=0;i<20;++i){
		assert(Park(&vehicle));assert(Find(1));assert(root.WorldRotate().cr[2][1]<-.17f);
		assert(up.m_flags&1);assert(!(down.m_flags&1));
		unsigned before=writes;assert(!Park(&vehicle));assert(writes==before);
		NVSESerializationInterface ser;Save(&ser);Reset();Load(&ser,1,ser.bytes.size());assert(Find(1));
		NiAVObject newDown;root.stand[1]=&newDown;Present(&vehicle);assert(!(newDown.m_flags&1));
		assert(excludedRider == 0);
		assert(Mount(&vehicle, kRider));
		assert(excludedRider == kRider);
		assert(!Find(1));
		assert(fabsf(vehicle.position.z + 4.2f) < .01f);
		assert(fabsf(root.WorldRotate().cr[2][1])<.001f);assert(!(up.m_flags&1));assert(newDown.m_flags&1);
		root.stand[1]=&down;
	}
	for(float pitch:{-.12f,0.f,.12f})for(float roll:{-.12f,0.f,.12f}){
			ResetFixture();
			groundPitch = pitch;
			groundRoll = roll;
			if (!Park(&vehicle)) {
				fprintf(stderr, "failed slope %g %g probes %u casts %u writes %u\n", pitch, roll, probes, casts, writes);
				return 1;
			}
			assert(Mount(&vehicle, kRider));
			assert(fabsf(root.WorldRotate().cr[2][0] - sinf(pitch)) < .002f);
	}
    for(float heading:{-3.f,-1.5f,0.f,1.5f,3.f}){
        ResetFixture();hkMatrix3x4 m;
        assert(MotorcycleStance::Rotation(heading,0,0,false,m.cr));
        for(unsigned a=0;a<3;++a)for(unsigned c=0;c<3;++c)root.WorldRotate().cr[a][c]=m.cr[c][a];
		assert(Park(&vehicle));
		assert(Mount(&vehicle, kRider));
		for (unsigned a = 0; a < 3; ++a)
			for (unsigned c = 0; c < 3; ++c)
				assert(fabsf(root.WorldRotate().cr[a][c] - m.cr[c][a]) < .001f);
	}
	ResetFixture();groundPitch=.3f;assert(!Park(&vehicle)&&!writes);
	ResetFixture();groundHit=false;assert(!Park(&vehicle)&&!writes);
	ResetFixture();clear=false;assert(!Park(&vehicle)&&!writes);
	ResetFixture();body.motion.linVelocity.x=.3f;assert(!Park(&vehicle)&&!probes);
	ResetFixture();body.motion.angVelocity.x=1;assert(!Park(&vehicle)&&!probes);
	ResetFixture();s_mountPhase=0;assert(!Park(&vehicle)&&!probes);
	ResetFixture();session.passiveMotion=true;assert(!Park(&vehicle)&&!probes);
	ResetFixture();s_hkRollover.active=true;assert(!Park(&vehicle)&&!probes);
	ResetFixture();s_airborne=true;assert(!Park(&vehicle)&&!probes);
	ResetFixture();
	assert(Park(&vehicle));
	clear = false;
	unsigned before = writes;
	assert(!Mount(&vehicle, kRider) && writes == before && Find(1));
	ResetFixture();
	assert(Park(&vehicle));
	vehicle.position.x += 10;
	before = writes;
	assert(Mount(&vehicle, kRider) && !Find(1) && writes == before);
	ResetFixture();replacedDuringSet=true;assert(!Park(&vehicle)&&!Find(1));
	ResetFixture();deletedDuringSet=true;assert(!Park(&vehicle)&&!Find(1));
	ResetFixture();assert(Park(&vehicle));NVSESerializationInterface ser;Save(&ser);Reset();
	Load(&ser,1,ser.bytes.size()-1);assert(!Find(1));ser.cursor=0;Load(&ser,2,ser.bytes.size());assert(!Find(1));
	ser.cursor=0;float invalid=std::numeric_limits<float>::quiet_NaN();
	memcpy(ser.bytes.data()+8,&invalid,4);Load(&ser,1,ser.bytes.size());assert(!Find(1));
	ResetFixture();assert(Park(&vehicle));NVSESerializationInterface remote;Save(&remote);Reset();
	float remotePosition=10000;memcpy(remote.bytes.data()+8,&remotePosition,4);
	Load(&remote,1,remote.bytes.size());assert(!Find(1));
	ResetFixture();assert(Park(&vehicle));float levelZ=vehicle.position.z;assert(!Settle(&vehicle)||fabsf(vehicle.position.z-levelZ)<.01f);
	tyreDrop[0]=tyreDrop[1]=10;before=writes;assert(Settle(&vehicle)&&writes==before+1);
	assert(fabsf(vehicle.position.z-(levelZ-10))<.3f);assert(fabsf(Find(1)->parked.position[2]-vehicle.position.z)<.001f);
	assert(fabsf(root.WorldRotate().cr[2][1]+sinf(MotorcycleStance::kLean))<.02f);
	tyreDrop[0]=10;tyreDrop[1]=0;assert(Settle(&vehicle));assert(vehicle.position.z>levelZ-10&&vehicle.position.z<levelZ-2);assert(root.WorldRotate().cr[2][0]<-.03f);assert(fabsf(root.WorldRotate().cr[2][1]+sinf(MotorcycleStance::kLean))<.02f);
	tyreDrop[0]=tyreDrop[1]=0;assert(Settle(&vehicle));assert(fabsf(vehicle.position.z-levelZ)<.01f);
	tyreDrop[0] = tyreDrop[1] = 10;
	assert(Settle(&vehicle));
	assert(Mount(&vehicle, kRider) && !Find(1));
	assert(fabsf(vehicle.position.z + 4.2f) < .01f);
	ResetFixture();tyreDrop[0]=tyreDrop[1]=10;assert(Park(&vehicle));assert(fabsf(vehicle.position.z-(levelZ-10))<.3f);
	assert(Mount(&vehicle, kRider));
	assert(fabsf(vehicle.position.z + 4.2f) < .01f);
	ResetFixture();assert(!Settle(&vehicle));
	for (unsigned profile : {MotorcycleStance::kShurikenProfile, MotorcycleStance::kScramblerProfile}) {
		profileID = profile;
		ResetFixture();
		root.WorldTranslate().z = vehicle.position.z = 0;
		body.motion.motionState.transform.translation.z = 0;
		assert(Park(&vehicle));
		assert(up.m_flags & 1);
		assert(!(down.m_flags & 1));
		assert(std::fabs(vehicle.position.z) < .01f);
		tyreDrop[0] = tyreDrop[1] = 5;
		assert(Settle(&vehicle));
		assert(std::fabs(vehicle.position.z + 5) < .01f);
		assert(Mount(&vehicle, kRider));
		assert(std::fabs(vehicle.position.z) < .01f);
		ResetFixture();
		replacedDuringSet = true;
		assert(!Park(&vehicle) && !Find(1));
	}
	profileID = MotorcycleStance::kProfile;
	ResetFixture();
	assert(Park(&vehicle) && !hullReads);
	SinkFixture(16);
	assert(!Park(&vehicle) && !writes && hullReads == 1);
	SinkFixture(16);
	hullRest = 13;
	assert(Park(&vehicle));
	assert(fabsf(vehicle.position.z + 4.2f) < .3f);
	SinkFixture(16);
	hullRest = 11;
	assert(!Park(&vehicle) && !writes);
	SinkFixture(-16);
	hullRest = 13;
	assert(!Park(&vehicle) && !writes && !hullReads);
	{
		using namespace MotorcycleStance;
		assert(WithinRest(12, 0) && !WithinRest(12.1f, 0) && WithinRest(-12, 30) && !WithinRest(-12.1f, 30));
		assert(WithinRest(20.1f, 20.79f) && WithinRest(24.7f, 20.79f) && !WithinRest(24.9f, 20.79f));
		assert(!WithinRest(std::numeric_limits<float>::quiet_NaN(), 20) && WithinRest(12, std::numeric_limits<float>::quiet_NaN()));
	}
	ResetFixture();
	assert(Standing(&vehicle) && !writes);
	SinkFixture(4);
	assert(Standing(&vehicle));
	SinkFixture(6);
	assert(!Standing(&vehicle));
	SinkFixture(-6);
	assert(!Standing(&vehicle));
	ResetFixture();
	body.motion.angVelocity.x = .2f;
	assert(!Standing(&vehicle));
	ResetFixture();
	body.motion.linVelocity.x = .2f;
	assert(!Standing(&vehicle));
	ResetFixture();
	root.WorldRotate().cr[2][2] = .9f;
	assert(!Standing(&vehicle));
	ResetFixture();
	groundHit = false;
	assert(!Standing(&vehicle));
	ResetFixture();
	vehicle.parentCell = nullptr;
	assert(!Standing(&vehicle));
	assert(MotorcycleStance::OnGround(5) && MotorcycleStance::OnGround(-5) && !MotorcycleStance::OnGround(5.1f)
		&& !MotorcycleStance::OnGround(std::numeric_limits<float>::quiet_NaN()));
	profileID = 0x1234;
	ResetFixture();
	assert(!Standing(&vehicle));
	assert(!Park(&vehicle) && !writes && !probes);
	puts("motorcycle parking: native pose handoff, support, obstruction, repeated mount, save/load, stand replacement passed");
}

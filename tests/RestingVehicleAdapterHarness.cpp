#include "../dynamics/RestingSuspension.h"
#include "../dynamics/SuspensionContactShadow.h"
#include "../dynamics/TyrePatch.h"
#include "../dynamics/DynamicsCore.h"
#include "../drivables/RestingVehicle.h"
#include "../drivables/VehicleBailout.h"
#include "../dynamics/ParkedTyre.h"
#include "../dynamics/TyreDeformation.h"
#include "../dynamics/FlatTyre.h"
#include <cassert>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <xmmintrin.h>

namespace Fixture
{
	using UInt8 = unsigned char;
	using UInt32 = unsigned;
	struct NiVector3 { float x = 0, y = 0, z = 0; NiVector3() = default;
		NiVector3(float a, float b, float c) : x(a), y(b), z(c) {} };
	struct NiMatrix33 { float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}}; };
	struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale = 1; };
	struct NiAVObject
	{
		NiTransform m_transformWorld, m_transformLocal;
		NiAVObject* m_parent = nullptr;
		NiAVObject* wheels[6] = {}, *lean = nullptr, *chassis = nullptr;
		float rest = 0, drop = 0;
		bool metadata = true;
		NiVector3& LocalTranslate() { return m_transformLocal.translate; }
		NiMatrix33& WorldRotate() { return m_transformWorld.rotate; }
	};
	struct TESObjectREFR
	{
		UInt32 refID = 7;
		void* parentCell = this;
		NiVector3 position, rotation;
		NiAVObject* root = nullptr;
	};
	struct PlayerCharacter { static PlayerCharacter* GetSingleton() { return nullptr; } };
	struct hkVector4 { float x,y,z,w; hkVector4(float a=0,float b=0,float c=0,float d=0) : x(a),y(b),z(c),w(d) {} };
	using hkQuaternion = hkVector4;
	struct hkpMotion { enum { kMotionType_Dynamic=1,kMotionType_Sphere=2,kMotionType_Box=3,kMotionType_KeyframedRigid=4 }; int type = 4;
		float bodyMassInv = 0; hkVector4 linVelocity, angVelocity;
		struct { struct { hkVector4 centerOfMass1; } sweptTransform; } motionState;
		float inverseInertia = 1/600.f;
		hkpMotion* savedMotion = nullptr;
		bool checkBraking = false;
		unsigned brakingCalls = 0;
		double Energy() const {
			const auto& v=linVelocity;const auto& a=angVelocity;
			return (double(v.x)*v.x+double(v.y)*v.y+double(v.z)*v.z)/bodyMassInv
				+(double(a.x)*a.x+double(a.y)*a.y+double(a.z)*a.z)/inverseInertia;
		}
		void GetProjectedPointVelocity(hkVector4* p,hkVector4* n,float* speed,float* inv) {
			const auto& center=motionState.sweptTransform.centerOfMass1;
			__m128 r=_mm_sub_ps(_mm_loadu_ps(&p->x),_mm_loadu_ps(&center.x));
			__m128 normal=_mm_loadu_ps(&n->x);
			__m128 first=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xC9),_mm_shuffle_ps(r,r,0xD2));
			__m128 second=_mm_mul_ps(_mm_shuffle_ps(normal,normal,0xD2),_mm_shuffle_ps(r,r,0xC9));
			//ida: sphere 0xD1E5EF subtracts first-second; box 0xD1EBEF subtracts second-first
			__m128 lever=type==kMotionType_Sphere?_mm_sub_ps(first,second):_mm_sub_ps(second,first);
			float angular[4],linear[4],squared[4];
			_mm_storeu_ps(angular,_mm_mul_ps(_mm_loadu_ps(&angVelocity.x),lever));
			_mm_storeu_ps(linear,_mm_mul_ps(_mm_loadu_ps(&linVelocity.x),normal));
			_mm_storeu_ps(squared,_mm_mul_ps(lever,lever));
			*speed=(angular[2]+(angular[1]+angular[0]))+(linear[2]+(linear[1]+linear[0]));
			*inv=bodyMassInv+(squared[2]+(squared[1]+squared[0]))*inverseInertia;
		}
		void ApplyPointImpulse(hkVector4* j,hkVector4* p) {
			double before=checkBraking?Energy():0;
			linVelocity.x+=j->x*bodyMassInv;linVelocity.y+=j->y*bodyMassInv;linVelocity.z+=j->z*bodyMassInv;
			const auto& center=motionState.sweptTransform.centerOfMass1;
			__m128 r=_mm_sub_ps(_mm_loadu_ps(&p->x),_mm_loadu_ps(&center.x));
			__m128 impulse=_mm_loadu_ps(&j->x);
			__m128 first=_mm_mul_ps(_mm_shuffle_ps(impulse,impulse,0xC9),_mm_shuffle_ps(r,r,0xD2));
			__m128 second=_mm_mul_ps(_mm_shuffle_ps(impulse,impulse,0xD2),_mm_shuffle_ps(r,r,0xC9));
			//both native point-impulse implementations use second-first, unlike sphere velocity
			__m128 torque=_mm_mul_ps(_mm_sub_ps(second,first),_mm_set1_ps(inverseInertia));
			_mm_storeu_ps(&angVelocity.x,_mm_add_ps(_mm_loadu_ps(&angVelocity.x),torque));
			if(checkBraking){++brakingCalls;assert(Energy()<=before*(1+1e-6)+1e-8);}
		}
	};
	struct hkpRigidBody { hkpMotion motion; void* pWorld=this; };
	static hkpRigidBody rigid;
	static hkVector4 centerOfMass;
	static int bodyWrites, locationWrites, angleWrites, updates, physicalQueries, visualQueries;
	static int failVisualAt;
	static bool missPhysical;
	static float slopeX, slopeY, terrainZ, visualBump;
	static constexpr UInt32 kAddr_SetLocationOnReference = 0x575830;
	static constexpr UInt32 kAddr_SetAngleOnReference = 0x575700;
	static constexpr UInt32 kAddr_MatrixMultiply = 0x43F8D0;
	static constexpr float kGameUnitsPerHavok = 7;
	struct bhkRigidBody
	{
		hkVector4 position; hkQuaternion rotation;
		void GetCenterOfMassLoc(hkVector4* p) { *p = centerOfMass; }
		void SetPositionAndRotation(hkVector4* p, hkQuaternion* q) { position = *p; rotation = *q; bodyWrites++; }
	};
	static bhkRigidBody wrapper;
	static UInt8* HkResolveBody(TESObjectREFR* v, UInt8** w, NiAVObject** r)
	{ *w = (UInt8*)&wrapper; *r = v->root; return (UInt8*)&rigid; }
	static UInt8* GetVehicleNode(TESObjectREFR* v) { return v ? (UInt8*)v->root : nullptr; }
	static const char* kWheelNames6[] = {"FL","FR","RL","RR","R2L","R2R"};
	static UInt8* FindWheelNode(UInt8* r, const char* name)
	{
		auto root = (NiAVObject*)r;
		if (!std::strcmp(name, "##DrvLean")) return (UInt8*)root->lean;
		if (!std::strcmp(name, "Bip01")) return (UInt8*)root->chassis;
		for (int i = 0; i < 6; i++) if (!std::strcmp(name, kWheelNames6[i])) return (UInt8*)root->wheels[i];
		return nullptr;
	}
	static NiAVObject spareLean;
	static UInt8* SpliceNode(UInt8* r, const char*, const char*)
	{
		auto root = (NiAVObject*)r;
		assert(root->chassis && root->chassis->m_parent==root);
		spareLean=NiAVObject(); root->lean=&spareLean;
		spareLean.m_parent=root; root->chassis->m_parent=&spareLean;
		return (UInt8*)root->lean;
	}
	static UInt32 VehicleFilterInfo(TESObjectREFR*, int layer) { return layer; }
	static void Log(const char*, ...) {}
	static NiVector3 Transform(const NiTransform& t, const NiVector3& p)
	{
		auto q = SuspensionContactShadow::TransformPoint({t.translate.x,t.translate.y,t.translate.z},
			&t.rotate.cr[0][0], t.scale, {p.x,p.y,p.z});
		return {q.x,q.y,q.z};
	}
	static void Multiply(const NiMatrix33& a, const NiMatrix33& b, NiMatrix33& out)
	{
		NiMatrix33 next;
		for (int r=0;r<3;r++) for(int c=0;c<3;c++) {
			next.cr[r][c]=0;
			for(int k=0;k<3;k++) next.cr[r][c]+=a.cr[r][k]*b.cr[k][c];
		}
		out = next;
	}
	template<class T> T ThisCall(UInt32 a, NiTransform* in, NiTransform* out)
	{
		assert(a == 0x4B4880);
		for(int r=0;r<3;r++) for(int c=0;c<3;c++) out->rotate.cr[r][c]=in->rotate.cr[c][r];
		out->scale = 1 / in->scale;
		out->translate = Transform(*out, {-in->translate.x,-in->translate.y,-in->translate.z});
	}
	template<class T> T ThisCall(UInt32 a, NiMatrix33* left, NiMatrix33* out, NiMatrix33* right)
	{ assert(a == kAddr_MatrixMultiply); Multiply(*left,*right,*out); }
	template<class T> T ThisCall(UInt32 a, TESObjectREFR* v, NiVector3* p)
	{ assert(a == kAddr_SetLocationOnReference); v->position=*p; locationWrites++; return 1; }
	template<class T> T ThisCall(UInt32 a, TESObjectREFR* v, float x, float y, float z)
	{ assert(a == kAddr_SetAngleOnReference); v->rotation={x,y,z}; angleWrites++; return 1; }
	static void UpdateOne(NiAVObject& n)
	{
		if (!n.m_parent) { n.m_transformWorld=n.m_transformLocal; return; }
		n.m_transformWorld.translate=Transform(n.m_parent->m_transformWorld,n.LocalTranslate());
		Multiply(n.m_parent->WorldRotate(),n.m_transformLocal.rotate,n.WorldRotate());
		n.m_transformWorld.scale=n.m_parent->m_transformWorld.scale*n.m_transformLocal.scale;
	}
	static NiVector3 WorldDeltaToLocal(NiAVObject* parent, const NiVector3& v)
	{
		const auto& m = parent->WorldRotate();
		float scale = parent->m_transformWorld.scale;
		return {(m.cr[0][0]*v.x+m.cr[1][0]*v.y+m.cr[2][0]*v.z)/scale,
			(m.cr[0][1]*v.x+m.cr[1][1]*v.y+m.cr[2][1]*v.z)/scale,
			(m.cr[0][2]*v.x+m.cr[1][2]*v.y+m.cr[2][2]*v.z)/scale};
	}
	static void UpdateSceneObject(UInt8* r)
	{
		updates++;
		auto root = (NiAVObject*)r; UpdateOne(*root);
		if (root->lean) UpdateOne(*root->lean);
		if (root->chassis) UpdateOne(*root->chassis);
		for (auto wheel : root->wheels) if (wheel) UpdateOne(*wheel);
	}
	static bool ProbeGround(float x,float y,float,UInt32,float* out,int* material,void*,TESObjectREFR*,PlayerCharacter*,
		UInt32* = nullptr,UInt8** = nullptr,NiVector3* normal=nullptr)
	{ physicalQueries++; *out=terrainZ+slopeX*x+slopeY*y;
		if(material)*material=0;
		if(normal){float length=sqrtf(slopeX*slopeX+slopeY*slopeY+1);*normal={-slopeX/length,-slopeY/length,1/length};}
		return !missPhysical; }
	static bool ProbeVisualWheelSupport(float x,float y,float,UInt32,float* out,TESObjectREFR*,PlayerCharacter*,void*)
	{ visualQueries++; *out=terrainZ+slopeX*x+slopeY*y+(x<0 && y<0 ? visualBump : 0);
		return !failVisualAt || visualQueries!=failVisualAt; }
	namespace GroundFixture {
	static bool ProbeParkedSupport(float x,float y,float z,UInt32 filter,float* out,
		TESObjectREFR* vehicle,bool wheelClearance=false)
	{
		return wheelClearance ? ProbeVisualWheelSupport(x,y,z,filter,out,vehicle,nullptr,nullptr)
			: ProbeGround(x,y,z,filter,out,nullptr,nullptr,vehicle,nullptr);
	}
	}
	//matches the existing xnvse-derived adapter; checked against the engine's Rx(-x)Ry(-y)Rz(-z)
	static NiVector3 SceneWorldAngles(const NiMatrix33& m)
	{ return {std::atan2(m.cr[1][2],m.cr[2][2]),std::asin(-m.cr[0][2]),std::atan2(m.cr[0][1],m.cr[0][0])}; }
	static std::vector<UInt8> bytes;
	static size_t readAt;
	struct NVSESerializationInterface
	{
		bool OpenRecord(UInt32,UInt32) const { bytes.clear(); return true; }
		void WriteRecordData(const void* p,UInt32 n) const
		{ auto b=(const UInt8*)p; bytes.insert(bytes.end(),b,b+n); }
		void WriteRecord32(UInt32 n) const { WriteRecordData(&n,4); }
		UInt32 ReadRecordData(void* p,UInt32 n) const
		{ if(readAt+n>bytes.size()) return 0; memcpy(p,bytes.data()+readAt,n); readAt+=n; return n; }
		UInt32 ReadRecord32() const { UInt32 n=0; ReadRecordData(&n,4); return n; }
		bool ResolveRefID(UInt32 old,UInt32* id) const { *id=old; return true; }
	};
	namespace Drivables
	{
		using GroundFixture::ProbeParkedSupport;
		struct Config
		{
			bool oneBody = true, havokDrive = true, hoverBike = false, livingMount = false,
				 deckPropulsion = false, tandemRear = false, authority = false, trailer = false;
			float restLenF=30,restLenR=30,wheelRadF=28,wheelRadR=28,
				wheelUpF=-14,wheelUpR=-14,
				wheelHalfWidthF=8,wheelHalfWidthR=8,wheelTravelUpF=14,wheelTravelUpR=14,
				wheelTravelDownF=14,wheelTravelDownR=14,travelF=14,travelR=14,
				dynamicsFrontDistance=80,dynamicsRearDistance=80,dynamicsHalfTrack=40,
				suspensionHalfTrackF=40,suspensionHalfTrackR=40,probeRearX=-60,probeRear2X=-100,
				rideFrequencyHz=1.8f,rideDampingRatio=.3f,hkLeverScale=1,
				hkPitchTrim=0,hkTravelGain=1,hkPatchFraction=.3f,mass=1200,hkSuspCapG=4,
				wheelPresentationCap=12;
			float gripHard=1,gripMetal=1,gripWood=1,gripSoft=1;
			float flatClearanceShare = .5f, hullClearance = 0;
			UInt32 hkPatchSamples=3;
		};
		static Config s_cfg;
		static UInt8 SurfaceClass(int) { return 0; }
		namespace WheelSurfaceRuntime {
			static float Friction(const Config& c, UInt8) { return c.gripSoft; }
		}
		static bool UsesWheelWidthGuard(const Config& c) { return c.wheelHalfWidthF>0 && c.wheelHalfWidthR>0; }
		static bool UsesSuspensionContactAuthority(const Config& c) { return c.authority; }
		static float FlatStanceLimit(const Config& c) { return FlatTyre::StanceLimit(c.flatClearanceShare, c.hullClearance); }
		static Config* ProfileForForm(UInt32) { return &s_cfg; }
		namespace OneBody { static UInt32 ProfileFormForHull(UInt32 id) { return id; } }
		static std::map<UInt32,UInt32> s_tyreStateMap;
		static std::map<UInt32,float> s_tyreVisualBase;
		namespace PuncturedTyre
		{
			static bool WheelRest(NiAVObject* w,float& rest) { rest=w->rest; return w->metadata; }
			static float CurrentDrop(NiAVObject* w) { return w->drop; }
			static float SupportRadius(NiAVObject* w,float r,float) { return r-w->drop; }
		}
		struct Session
		{
			bool restingWheelPose=false,restingSeedPending=false;
			bool passiveMotion=false;
			UInt32 vehRefID=0;
			float restingLeanX=0,restingLeanY=0,wheelClearanceLift=0;
			float restingWheelTravel[6]={},restingWheelLength[6]={},restingHeaveRest=0;
		};
		static Session session, *s_cur=&session;
		using VehicleSessionState = Session;
		static Session* SessionForVehicle(UInt32 id) { return session.vehRefID == id ? &session : nullptr; }
		static bool s_hkMountVisualActive,s_hkMountAlignValid,s_hkWheelBaselinePending,s_hkWheelParkValid;
		static bool s_fPhHit[4],s_tandemPhHit[4];
		static float s_hkLenPark[4],s_fSpringLen[4],s_fLastLen[4],s_fLastEff[4],s_hkWheelPark[4],s_fWheelXl[4],
			s_tandemWheelXl[4],s_tandemGndZ[4],s_tyreDeflate[6],s_hkRigDrop,s_rigDropAuto,s_hkLeanTrim;
		static float s_fAnchorF=58,s_fAnchorR=58;
		static float s_hkImpScale=2, impulseZ, impulseX, impulseY;
		static bool simulateSuspension=false;
		static void HkApplySuspensionImpulse(UInt8*,float z,float x,float y) {
			impulseZ=z; impulseX=x; impulseY=y;
			if(simulateSuspension){rigid.motion.linVelocity.z+=z*rigid.motion.bodyMassInv;
				rigid.motion.angVelocity.x+=x*rigid.motion.inverseInertia;rigid.motion.angVelocity.y+=y*rigid.motion.inverseInertia;}
		}
		static float Remap(float v,float lo,float hi,float a,float b)
		{ return a+(b-a)*DrivingDynamics::Clamp((v-lo)/(hi-lo),0,1); }
		struct GroundProbePolicy { bool parkedSupport = false; float axleZ = 0; };
		namespace SceneQueries {
			struct Context {};
			struct GroundRequest {
				NiVector3 position; UInt32 filterInfo; TESObjectREFR* ignoreA;
				PlayerCharacter* ignoreB; const GroundProbePolicy* policy;
			};
			struct GroundOutputs {
				float* height; int* material = nullptr; void* baseForm = nullptr;
				void* ownerRefID = nullptr; void* body = nullptr;
				NiVector3* normal = nullptr; void* trace = nullptr;
			};
			static Context CurrentSceneQueryContext() { return {}; }
			static bool ProbeGroundSelected(Context, const GroundRequest& r, const GroundOutputs& out) {
				assert(!r.ignoreB && !out.baseForm && !out.ownerRefID && !out.body && !out.trace);
				if (r.policy) {
					assert(r.policy->parkedSupport && !out.material && !out.normal);
					assert(r.policy->axleZ == FLT_MAX || r.policy->axleZ == r.position.z);
					return GroundFixture::ProbeParkedSupport(r.position.x, r.position.y, r.position.z,
						r.filterInfo, out.height, r.ignoreA, r.policy->axleZ != FLT_MAX);
				}
				return ProbeGround(r.position.x, r.position.y, r.position.z, r.filterInfo,
					out.height, out.material, nullptr, r.ignoreA, r.ignoreB, nullptr, nullptr, out.normal);
			}
		}
		using SceneQueries::CurrentSceneQueryContext;
		namespace RestingVehicle {
			unsigned TyreMask(unsigned id);
			bool CurrentLift(unsigned id, float& lift);
			void InvalidateTyreVisual(unsigned id);
			SceneQueries::Context QueryContext();
			struct MountPose {
				NiAVObject* root = nullptr; unsigned count = 0; float travel[6] = {};
				float leanX = 0, leanY = 0, leanZ = 0, lift = 0;
			};
			using BumpedSupport = ::Drivables::RestingVehicle::BumpedSupport;
			using SettleResult = ::Drivables::RestingVehicle::SettleResult;
			bool SettleParked(TESObjectREFR*,const Config&,SettleResult* = nullptr,bool = false);
		}
#include <RestingVehicleImplementation.inc>
	}
	struct Vehicle
	{
		NiAVObject root,wheels[6],parent,lean,chassis;
		TESObjectREFR ref;
		hkpMotion saved;
		Vehicle(bool tandem=false)
		{
			using namespace Drivables;
			s_cfg=Config(); s_cfg.tandemRear=tandem; session=Session();
			if (tandem) s_cfg.wheelTravelDownF=s_cfg.wheelTravelDownR=-1;
			RestingVehicle::Reset(); s_tyreStateMap.clear(); s_tyreVisualBase.clear();
			centerOfMass={}; rigid=hkpRigidBody(); saved.bodyMassInv=1/1200.f; rigid.motion.savedMotion=&saved;
			ref.root=&root; root.LocalTranslate().z=3;
			root.chassis=&chassis; chassis.m_parent=&root;
			for(int w=0;w<(tandem?6:4);w++) {
				root.wheels[w]=&wheels[w]; wheels[w].m_parent=&chassis;
				wheels[w].LocalTranslate()={w<2?80.f:tandem?(w<4?-60.f:-100.f):-80.f,(w&1)?-40.f:40.f,28};
				wheels[w].rest=28;
			}
			slopeX=slopeY=terrainZ=visualBump=0; missPhysical=false; failVisualAt=0;
			UpdateSceneObject((UInt8*)&root); ref.position=root.m_transformWorld.translate;
			bodyWrites=locationWrites=angleWrites=updates=physicalQueries=visualQueries=0;
			for(int w=0;w<4;w++) s_fPhHit[w]=s_tandemPhHit[w]=true;
			for(float& f:s_tyreDeflate) f=0;
		}
		bool Settle(bool recovery=false) { return Drivables::RestingVehicle::SettleParked(&ref,Drivables::s_cfg,nullptr,recovery); }
	};
	static bool Near(float a,float b) { return std::fabs(a-b)<.002f; }
	static void CheckPublished(const Vehicle& v)
	{
		assert(Near(v.ref.position.z,v.root.m_transformWorld.translate.z));
		assert(Near(v.ref.position.z,wrapper.position.z*kGameUnitsPerHavok));
		float m[9];
		HavokBody::MatrixFromRotation({wrapper.rotation.x,wrapper.rotation.y,wrapper.rotation.z,wrapper.rotation.w},m);
		for(int i=0;i<9;i++) assert(Near(m[i],(&v.root.m_transformWorld.rotate.cr[0][0])[i]));
		//IDA 0xA59540 rebuilds ref orientation in this order, not quaternion or actor heading order
		float x=v.ref.rotation.x,y=v.ref.rotation.y,z=v.ref.rotation.z;
		NiMatrix33 rx={{{1,0,0},{0,std::cos(x),std::sin(x)},{0,-std::sin(x),std::cos(x)}}};
		NiMatrix33 ry={{{std::cos(y),0,-std::sin(y)},{0,1,0},{std::sin(y),0,std::cos(y)}}};
		NiMatrix33 rz={{{std::cos(z),std::sin(z),0},{-std::sin(z),std::cos(z),0},{0,0,1}}};
		NiMatrix33 xy, xyz; Multiply(rx,ry,xy); Multiply(xy,rz,xyz);
		for(int i=0;i<9;i++) assert(Near((&xyz.cr[0][0])[i],(&v.root.m_transformWorld.rotate.cr[0][0])[i]));
	}
}

int main()
{
	using namespace Fixture;
	using namespace Fixture::Drivables;
	for(int type:{hkpMotion::kMotionType_Sphere,hkpMotion::kMotionType_Box}) {
		hkpMotion native;native.type=type;native.bodyMassInv=1/1200.f;native.angVelocity={0,0,1,0};
		native.motionState.sweptTransform.centerOfMass1={9000,16000,-20,0};
		hkVector4 point(9010,16000,-20,0),axis(0,1,0,0);float speed,inverse;
		native.GetProjectedPointVelocity(&point,&axis,&speed,&inverse);
		assert(speed==(type==hkpMotion::kMotionType_Sphere?-10:10));
		assert(Near(inverse,1/1200.f+100/600.f));
		native.ApplyPointImpulse(&axis,&point);assert(native.angVelocity.z>1);
	}
	std::puts("native SSE contracts preserve the sphere velocity sign defect and positive impulse torque");
	for(bool tandem:{false,true}) {
		Vehicle v(tandem);
		assert(v.Settle() && Near(v.ref.position.z,0)); CheckPublished(v);
		for(int w=0;w<(tandem?6:4);w++) assert(Near(v.wheels[w].LocalTranslate().z,29));
		assert(visualQueries>=(tandem?6:4)*6);
		float travel[6]={}; for(int w=0;w<(tandem?6:4);w++) travel[w]=v.wheels[w].LocalTranslate().z;
		for(int i=0;i<100;i++) {
			assert(RestingVehicle::CaptureParked(&v.ref));
			assert(v.Settle()); CheckPublished(v);
			assert(RestingVehicle::CaptureMount(&v.ref));
			float ground[4]={}; RestingVehicle::SeedMount(&v.ref,ground,0,0);
			assert(!session.restingSeedPending && s_hkWheelParkValid && s_hkRigDrop==0);
			for(int w=0;w<4;w++) {
				float next=HavokBody::MountWheelTarget(s_hkWheelPark[w],s_hkLenPark[w],s_fSpringLen[w],1,false);
				assert(Near(next,s_fWheelXl[w]) && s_fLastEff[w]==s_fSpringLen[w]);
			}
			for(int w=0;w<(tandem?6:4);w++) assert(Near(travel[w],v.wheels[w].LocalTranslate().z));
		}
		std::printf("%d-wheel fresh spawn and 100 handoffs passed\n",tandem?6:4);
	}
	for(float heading:{0.f,1.f,2.f,4.f,6.f}) {
		Vehicle v;
		RestingSuspension::Pose p;
		float m[9]; assert(RestingSuspension::Matrix(heading,p,m));
		memcpy(&v.root.m_transformLocal.rotate,m,sizeof(m)); UpdateSceneObject((UInt8*)&v.root);
		slopeX=.08f; slopeY=-.05f;
		assert(v.Settle()); CheckPublished(v);
		for(auto w:v.root.wheels) if(w) {
			auto center=w->m_transformWorld.translate;
			const float* r=&w->WorldRotate().cr[0][0];
			for(int side=-1;side<=1;side++) {
				auto support=HavokBody::WheelCylinderSupportOffset(r[1],r[4],r[7],28,8,1,float(side));
				float floor=slopeX*(center.x+support.x)+slopeY*(center.y+support.y);
				assert(center.z+support.z-floor >= (side?1.f:0.f)-.011f);
			}
		}
	}
	std::puts("sloped final-xy contacts and engine Euler round-trip passed");
	Vehicle parented;
	parented.parent.m_transformWorld.translate={100,-20,4}; parented.parent.m_transformWorld.scale=2;
	parented.root.m_parent=&parented.parent; parented.root.m_transformLocal.scale=.5f;
	parented.root.LocalTranslate()={-50,10,-.5f}; UpdateSceneObject((UInt8*)&parented.root);
	assert(parented.Settle()); CheckPublished(parented);
	Vehicle flat;
	flat.wheels[0].drop=5; flat.wheels[0].LocalTranslate().z-=5; s_tyreStateMap[7]=1;
	UpdateSceneObject((UInt8*)&flat.root);
	assert(flat.Settle() && Near(flat.wheels[0].LocalTranslate().z,24) && Near(flat.ref.position.z,0));
	assert(RestingVehicle::CaptureMount(&flat.ref) && Near(session.restingWheelTravel[0],1));
	std::puts("parent conversion and cold puncture drop-once passed");
	Vehicle failure;
	failVisualAt=24;
	assert(!failure.Settle() && !bodyWrites && !locationWrites && !angleWrites && !updates);
	for(auto w:failure.root.wheels) if(w) assert(w->LocalTranslate().z==28);
	failVisualAt=0; missPhysical=true; assert(!failure.Settle() && !bodyWrites);
	missPhysical=false; rigid.motion.type=1; assert(!failure.Settle() && !bodyWrites);
	rigid.motion.type=4; failure.root.m_transformWorld.scale=2; assert(!failure.Settle());
	std::puts("last-query failure is transactional; missing contacts and ownership fail closed");
	Vehicle saved;
	saved.root.lean=&saved.lean; saved.lean.m_parent=&saved.root; saved.lean.LocalTranslate().z=2;
	for(auto w:saved.root.wheels) if(w) w->m_parent=&saved.lean;
	UpdateSceneObject((UInt8*)&saved.root);
	assert(saved.Settle()); Fixture::NVSESerializationInterface ser;
	RestingVehicle::Save(&ser); RestingVehicle::Reset(); readAt=0;
	RestingVehicle::Load(&ser,2,(UInt32)bytes.size());
	for(auto w:saved.root.wheels) if(w) w->LocalTranslate().z=w->rest;
	saved.lean.LocalTranslate().z=0; UpdateSceneObject((UInt8*)&saved.root);
	assert(saved.Settle() && Near(saved.wheels[0].LocalTranslate().z,27));
	assert(saved.lean.LocalTranslate().z==2 && RestingVehicle::CaptureMount(&saved.ref) && s_hkLeanTrim==2);
	terrainZ=1;
	assert(saved.Settle() && Near(saved.ref.position.z,1));
	RestingVehicle::s_poses[7].travel[0]=50;
	assert(saved.Settle() && Near(saved.wheels[0].LocalTranslate().z,27));
	RestingVehicle::Reset(); readAt=0; RestingVehicle::Load(&ser,1,3); assert(RestingVehicle::s_poses.empty());
	RestingVehicle::Forget(7);
	std::puts("reload, retained lean, terrain invalidation and saved travel limits passed");
	Vehicle lifted;
	lifted.root.lean=&lifted.lean; lifted.lean.m_parent=&lifted.root;
	for(auto w:lifted.root.wheels) if(w) w->m_parent=&lifted.lean;
	lifted.lean.LocalTranslate()={1,2,8}; UpdateSceneObject((UInt8*)&lifted.root);
	session.vehRefID=lifted.ref.refID; session.restingWheelPose=true; session.wheelClearanceLift=6;
	assert(RestingVehicle::CaptureParked(&lifted.ref));
	assert(RestingVehicle::s_poses[7].lift==6);
	RestingVehicle::Save(&ser); RestingVehicle::Reset(); readAt=0;
	RestingVehicle::Load(&ser,2,(UInt32)bytes.size());
	session.vehRefID=0;
	assert(RestingVehicle::CaptureMount(&lifted.ref));
	assert(s_hkLeanTrim==2 && session.restingLeanX==1 && session.restingLeanY==2
		&& session.wheelClearanceLift==6);
	for(int cycle=0;cycle<100;cycle++) {
		session.vehRefID=7; assert(RestingVehicle::CaptureParked(&lifted.ref)); session.vehRefID=0;
		assert(RestingVehicle::CaptureMount(&lifted.ref) && s_hkLeanTrim==2 && session.wheelClearanceLift==6);
	}
	bytes.resize(8 + offsetof(RestingVehicle::SavedPose,leanX)); readAt=0; RestingVehicle::Reset();
	RestingVehicle::Load(&ser,1,(UInt32)bytes.size());
	assert(RestingVehicle::s_poses.size()==1 && RestingVehicle::s_poses[7].lift==0);
	std::puts("v1 migration and v2 clearance lift preserve a hundred mount/exit cycles without accumulation");
	Vehicle rejected;
	s_cfg.wheelTravelUpF=0;
	s_cfg.wheelPresentationCap=0;
	RestingVehicle::SettleResult rejectedResult;
	assert(!RestingVehicle::SettleParked(&rejected.ref,s_cfg,&rejectedResult)
		&& rejectedResult==RestingVehicle::SettleResult::Unsupported && !bodyWrites);
	int checked=visualQueries;
	assert(!RestingVehicle::SettleParked(&rejected.ref,s_cfg,&rejectedResult)
		&& rejectedResult==RestingVehicle::SettleResult::Unchanged && visualQueries==checked && !bodyWrites);
	s_cfg.wheelTravelUpF=14;
	assert(RestingVehicle::SettleParked(&rejected.ref,s_cfg,&rejectedResult)
		&& rejectedResult==RestingVehicle::SettleResult::Settled && RestingVehicle::s_unsupported.empty());
	std::puts("unchanged failed poses skip solving and publication; changed travel limits rearm the solve");
	for(bool tandem:{false,true}) for(float height:{15.19f,-20.17f,64.f,-64.f}) {
		Vehicle recovery(tandem);
		recovery.root.LocalTranslate().z=height; UpdateSceneObject((UInt8*)&recovery.root);
		recovery.ref.position=recovery.root.m_transformWorld.translate;
		bodyWrites=locationWrites=angleWrites=updates=0;
		assert(!RestingVehicle::SettleParked(&recovery.ref,s_cfg,&rejectedResult)
			&& rejectedResult==RestingVehicle::SettleResult::Unsupported);
		assert(!RestingVehicle::SettleParked(&recovery.ref,s_cfg,&rejectedResult)
			&& rejectedResult==RestingVehicle::SettleResult::Unchanged);
		assert(!bodyWrites && !locationWrites && !angleWrites && !updates);
		assert(recovery.Settle(true)); CheckPublished(recovery);
		assert(Near(recovery.ref.position.z,0) && bodyWrites==1 && locationWrites==1 && angleWrites==1);
		assert(RestingVehicle::CaptureMount(&recovery.ref));
	}
	std::puts("logged -15.19/+20.17 corrections and four/six-wheel spawns recover atomically within 64 units");
	for(float height:{64.01f,-64.01f}) {
		Vehicle excessive;
		excessive.root.LocalTranslate().z=height; UpdateSceneObject((UInt8*)&excessive.root);
		excessive.ref.position=excessive.root.m_transformWorld.translate;
		bodyWrites=locationWrites=angleWrites=updates=0;
		assert(!RestingVehicle::SettleParked(&excessive.ref,s_cfg,&rejectedResult,true)
			&& rejectedResult==RestingVehicle::SettleResult::Unsupported);
		assert(!RestingVehicle::SettleParked(&excessive.ref,s_cfg,&rejectedResult,true)
			&& rejectedResult==RestingVehicle::SettleResult::Unchanged);
		assert(!bodyWrites && !locationWrites && !angleWrites && !updates);
		terrainZ=height>0 ? 40.f : -40.f;
		assert(excessive.Settle(true)); CheckPublished(excessive);
		assert(Near(excessive.ref.position.z,terrainZ));
	}
	Vehicle recoveryFailure;
	recoveryFailure.root.LocalTranslate().z=-20.17f; UpdateSceneObject((UInt8*)&recoveryFailure.root);
	recoveryFailure.ref.position=recoveryFailure.root.m_transformWorld.translate;
	bodyWrites=locationWrites=angleWrites=updates=0; failVisualAt=24;
	assert(!recoveryFailure.Settle(true) && !bodyWrites && !locationWrites && !updates);
	assert(recoveryFailure.ref.position.z==-20.17f && RestingVehicle::s_unsupported.empty());
	failVisualAt=0; missPhysical=true;
	assert(!recoveryFailure.Settle(true) && !bodyWrites && RestingVehicle::s_unsupported.empty());
	missPhysical=false;
	assert(recoveryFailure.Settle(true)); CheckPublished(recoveryFailure);
	std::puts("out-of-range recovery is cached; changed support rearms it; missing/final-query failure never publishes");
	auto checkClearance = [](const Vehicle& v) {
		for (auto wheel : v.root.wheels) if (wheel) {
			const auto& centre=wheel->m_transformWorld.translate;
			const float* m=&wheel->WorldRotate().cr[0][0];
			for (int side=-1;side<=1;side++) {
				auto offset=HavokBody::WheelCylinderSupportOffset(m[1],m[4],m[7],28-wheel->drop,8,1,float(side));
				float x=centre.x+offset.x,y=centre.y+offset.y;
				float floor=terrainZ+slopeX*x+slopeY*y+(x<0 && y<0 ? visualBump : 0);
				assert(centre.z+offset.z-floor >= (side?1.f:0.f)-.011f);
			}
		}
	};
	for (bool tandem : {false,true}) {
		Vehicle capped(tandem);
		s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=8;
		visualBump=8.11f;
		assert(capped.Settle()); CheckPublished(capped); checkClearance(capped);
		assert(Near(capped.ref.position.z,0) && Near(RestingVehicle::s_poses[7].lift,1.11f));
		assert(Near(capped.wheels[3].LocalTranslate().z-capped.wheels[3].rest,8));
		assert(s_cfg.wheelTravelUpF==8 && s_cfg.wheelTravelUpR==8);
		assert(capped.root.lean && capped.root.lean->m_parent==&capped.root);
		for (int cycle=0;cycle<100;cycle++) {
			assert(RestingVehicle::CaptureMount(&capped.ref) && Near(session.wheelClearanceLift,1.11f));
			assert(Near(s_hkLeanTrim,0) && Near(session.restingLeanX,0) && Near(session.restingLeanY,0));
			session.vehRefID=7;
			assert(RestingVehicle::CaptureParked(&capped.ref));
			assert(capped.Settle()); CheckPublished(capped); checkClearance(capped);
		}
		RestingVehicle::Save(&ser); RestingVehicle::Reset(); session=Session(); readAt=0;
		RestingVehicle::Load(&ser,2,(UInt32)bytes.size());
		capped.root.lean->LocalTranslate()={};
		for (auto wheel:capped.root.wheels) if(wheel) wheel->LocalTranslate().z=wheel->rest;
		UpdateSceneObject((UInt8*)&capped.root);
		assert(capped.Settle() && Near(RestingVehicle::s_poses[7].lift,1.11f));
		CheckPublished(capped); checkClearance(capped);
	}
	std::puts("9.11 travel request keeps the 8-unit limit, uses 1.11 common lift and survives save/load plus 100 handoffs");
	Vehicle coldLift;
	s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=8; visualBump=8.11f;
	coldLift.wheels[3].drop=5; coldLift.wheels[3].LocalTranslate().z-=5;
	s_tyreStateMap[7]=8; UpdateSceneObject((UInt8*)&coldLift.root);
	assert(coldLift.Settle() && Near(RestingVehicle::s_poses[7].lift,1.11f));
	assert(Near(coldLift.wheels[3].LocalTranslate().z,31)); checkClearance(coldLift);
	for(float heading:{0.f,1.f,2.f,4.f,6.f}) {
		Vehicle changingSlope;
		s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=8; visualBump=8.11f;
		assert(changingSlope.Settle());
		assert(RestingVehicle::CaptureMount(&changingSlope.ref)); session.vehRefID=7;
		slopeX=.08f; slopeY=-.05f;
		RestingSuspension::Pose oldSlope;
		float oldMatrix[9]; assert(RestingSuspension::Matrix(heading,oldSlope,oldMatrix));
		memcpy(&changingSlope.root.m_transformLocal.rotate,oldMatrix,sizeof(oldMatrix));
		UpdateSceneObject((UInt8*)&changingSlope.root);
		assert(changingSlope.Settle()); CheckPublished(changingSlope); checkClearance(changingSlope);
		session=Session();
		assert(RestingVehicle::CaptureMount(&changingSlope.ref));
		assert(Near(s_hkLeanTrim,0) && Near(session.restingLeanX,0) && Near(session.restingLeanY,0));
	}
	std::puts("cold puncture is applied once; changing slopes carry lift in world-up without changing the seat baseline");
	Vehicle finalLiftFailure;
	s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=8; visualBump=8.11f; failVisualAt=36;
	assert(!finalLiftFailure.Settle() && !bodyWrites && !locationWrites && !angleWrites && !updates);
	assert(!finalLiftFailure.root.lean && RestingVehicle::s_unsupported.empty());
	for (auto wheel:finalLiftFailure.root.wheels) if(wheel) assert(wheel->LocalTranslate().z==28);
	failVisualAt=0; assert(finalLiftFailure.Settle());
	Vehicle liftLimit;
	s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=8; visualBump=8.11f;
	s_cfg.wheelPresentationCap=.5f;
	assert(!RestingVehicle::SettleParked(&liftLimit.ref,s_cfg,&rejectedResult)
		&& rejectedResult==RestingVehicle::SettleResult::Unsupported && !bodyWrites && !liftLimit.root.lean);
	assert(!RestingVehicle::SettleParked(&liftLimit.ref,s_cfg,&rejectedResult)
		&& rejectedResult==RestingVehicle::SettleResult::Unchanged);
	s_cfg.wheelPresentationCap=2;
	assert(liftLimit.Settle()); checkClearance(liftLimit);
	Vehicle hardLimit;
	s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=8; visualBump=21.11f;
	s_cfg.wheelPresentationCap=100;
	assert(!hardLimit.Settle() && !bodyWrites && !hardLimit.root.lean);
	std::puts("last lifted-wheel query is atomic; profile lift caps and the shared 12-unit hard cap fail closed");
	Vehicle slopeLift;
	slopeLift.root.lean=&slopeLift.lean; slopeLift.lean.m_parent=&slopeLift.root;
	for(auto w:slopeLift.root.wheels) if(w) w->m_parent=&slopeLift.lean;
	RestingSuspension::Pose tilt; tilt.forwardZ=.2f; tilt.leftZ=-.15f;
	float tilted[9]; assert(RestingSuspension::Matrix(1.7f,tilt,tilted));
	std::memcpy(&slopeLift.root.m_transformLocal.rotate,tilted,sizeof(tilted));
	UpdateSceneObject((UInt8*)&slopeLift.root);
	NiVector3 localLift=WorldDeltaToLocal(&slopeLift.root,{0,0,6});
	slopeLift.lean.LocalTranslate()={1+localLift.x,2+localLift.y,3+localLift.z};
	UpdateSceneObject((UInt8*)&slopeLift.root);
	session.vehRefID=7; session.restingWheelPose=true; session.wheelClearanceLift=6;
	assert(RestingVehicle::CaptureParked(&slopeLift.ref)); session.vehRefID=0;
	assert(RestingVehicle::CaptureMount(&slopeLift.ref));
	assert(Near(s_hkLeanTrim,3) && Near(session.restingLeanX,1) && Near(session.restingLeanY,2));
	std::puts("sloped world-up clearance decomposes into the unchanged local seat baseline");
	Vehicle missing;
	assert(RestingVehicle::CaptureMount(&missing.ref)); s_fPhHit[3]=false;
	float g[4]={}; RestingVehicle::SeedMount(&missing.ref,g,0,0); assert(session.restingSeedPending);
	s_fPhHit[3]=true; RestingVehicle::SeedMount(&missing.ref,g,0,0); assert(!session.restingSeedPending);
	std::puts("mount history waits for complete contacts passed");
	Config legacy; legacy.wheelTravelDownF=legacy.wheelTravelDownR=-1;
	assert(RestingVehicle::Eligible(legacy) && RestingVehicle::Droop(legacy,0)==14);
	legacy.wheelUpF=10; assert(RestingVehicle::Droop(legacy,0)==0);
	legacy.wheelTravelDownF=3; assert(RestingVehicle::Droop(legacy,0)==3);
	legacy.hoverBike=true; assert(!RestingVehicle::Eligible(legacy));
	std::puts("legacy floors and explicit droop override passed; non-road vehicles excluded");
	Vehicle bumped;
	assert(bumped.Settle());
	rigid.motion.type=1; rigid.motion.bodyMassInv=1/1200.f;
	RestingVehicle::BumpedSupport support;
	assert(RestingVehicle::SupportBumped(&bumped.ref,s_cfg,support,1/75.f));
	assert(support.applied && support.valid==15);
	float expected=HavokBody::SuspensionImpulse(1200*9.81f/4,1/75.f,300,2.2f)*2*4;
	assert(std::fabs(impulseZ-expected)<.01f && std::fabs(impulseX)<.01f && std::fabs(impulseY)<.01f);
	float before=bumped.root.LocalTranslate().z;
	assert(RestingVehicle::SupportBumped(&bumped.ref,s_cfg,support,1/75.f));
	assert(bumped.root.LocalTranslate().z==before);
	support.quiet=.49f;support.body=0;
	assert(RestingVehicle::SupportBumped(&bumped.ref,s_cfg,support,1/75.f));
	assert(support.quiet<.02f);
	missPhysical=true; impulseZ=-1;
	assert(RestingVehicle::SupportBumped(&bumped.ref,s_cfg,support,1/75.f) && support.valid==0 && impulseZ==0);
	missPhysical=false; rigid.motion.type=4; impulseZ=-1;
	assert(!RestingVehicle::SupportBumped(&bumped.ref,s_cfg,support,1/75.f) && impulseZ==-1);
	rigid.motion.type=1;
	bumped.root.LocalTranslate()={123,456,7}; UpdateSceneObject((UInt8*)&bumped.root);
	wrapper.position={99,99,99}; bodyWrites=0;
	assert(RestingVehicle::RetainBumpedPose(&bumped.ref,s_cfg));
	assert(bumped.ref.position.x==123 && bumped.ref.position.z==7 && bodyWrites==0);
	assert(!RestingVehicle::SupportBumped(&bumped.ref,s_cfg,support,.2f));
	std::puts("bumped gravity balance, first-sample damping, no-contact/ownership and root/body separation passed");
	for(int type:{hkpMotion::kMotionType_Sphere,hkpMotion::kMotionType_Box}) for(float initial:{.2f,2.f,10.f}) {
		Vehicle skid;assert(skid.Settle());rigid.motion.type=type;rigid.motion.bodyMassInv=1/1200.f;
		rigid.motion.checkBraking=true;
		float units=HavokBody::kVelScale*70*s_hkImpScale;
		rigid.motion.linVelocity={initial*units,0,0,0};
		RestingVehicle::BumpedSupport state;simulateSuspension=true;
		int writes=locationWrites+angleWrites+bodyWrites;
		float elapsed=0;
		while(elapsed<8 && state.quiet<ParkedTyre::kRestSeconds){
			assert(RestingVehicle::SupportBumped(&skid.ref,s_cfg,state,1/75.f));
			rigid.motion.linVelocity.z-=9.81f*units/75;
			elapsed+=1/75.f;
		}
		simulateSuspension=false;
		assert(state.quiet==ParkedTyre::kRestSeconds && state.speed<.1f);
		assert(locationWrites+angleWrites+bodyWrites==writes);
		assert(elapsed<initial/2+1.5f);
		printf("bumped motion %d stop %.1f m/s in %.2fs with gravity, no pose writes\n",type,initial,elapsed);
	}
	Vehicle slide;assert(slide.Settle());rigid.motion.type=1;rigid.motion.bodyMassInv=1/1200.f;
	rigid.motion.linVelocity={20,10,0,0};rigid.motion.angVelocity={0,0,.4f,0};
	RestingVehicle::BumpedSupport skidState;
	auto energy=[](){const auto& m=rigid.motion;const auto& v=m.linVelocity;const auto& a=m.angVelocity;
		return (v.x*v.x+v.y*v.y+v.z*v.z)/m.bodyMassInv+(a.x*a.x+a.y*a.y+a.z*a.z)/m.inverseInertia;};
	for(unsigned i=0;i<300;++i){float before=energy();
		assert(RestingVehicle::SupportBumped(&slide.ref,s_cfg,skidState,1/75.f));assert(energy()<=before+.01f);}
	assert(skidState.speed<.1f && skidState.angularSpeed<.08f);
	int oldWrites=locationWrites+angleWrites+bodyWrites;
	missPhysical=true;rigid.motion.linVelocity={20,10,5,0};rigid.motion.angVelocity={.1f,.2f,.3f,0};
	float airborneEnergy=energy();
	assert(RestingVehicle::SupportBumped(&slide.ref,s_cfg,skidState,1/75.f));
	assert(skidState.brakeImpulse==0 && skidState.quiet==0 && energy()==airborneEnergy);
	assert(locationWrites+angleWrites+bodyWrites==oldWrites);
	missPhysical=false;slopeX=.1f;slopeY=.05f;rigid.motion.angVelocity={};
	rigid.motion.linVelocity={20,10,5,0};auto velocity=rigid.motion.linVelocity;
	assert(RestingVehicle::SupportBumped(&slide.ref,s_cfg,skidState,1/75.f));
	auto afterVelocity=rigid.motion.linVelocity;
	assert(fabsf(-(afterVelocity.x-velocity.x)*slopeX-(afterVelocity.y-velocity.y)*slopeY+(afterVelocity.z-velocity.z))<.001f);
	s_cfg.gripSoft=0;velocity=rigid.motion.linVelocity;
	assert(RestingVehicle::SupportBumped(&slide.ref,s_cfg,skidState,1/75.f));
	assert(skidState.brakeImpulse==0 && rigid.motion.linVelocity.x==velocity.x);
	std::puts("bumped tyre energy, spin, airborne, slope tangent, grip and pose preservation passed");
	for(int type:{hkpMotion::kMotionType_Sphere,hkpMotion::kMotionType_Box})
	for(float heading:{0.f,1.3f}) for(float spin:{-15.108f,-.2f,.2f,15.108f}) {
		Vehicle skid;assert(skid.Settle());
		float baseX=heading==0?0:66000,baseY=heading==0?0:117000;
		skid.root.LocalTranslate()={baseX,baseY,0};
		RestingSuspension::Pose pose;float matrix[9];
		assert(RestingSuspension::Matrix(heading,pose,matrix));
		std::memcpy(&skid.root.m_transformLocal.rotate,matrix,sizeof(matrix));
		UpdateSceneObject((UInt8*)&skid.root);
		rigid.motion.type=type;rigid.motion.bodyMassInv=1/1300.f;
		rigid.motion.inverseInertia=1/120000.f;rigid.motion.checkBraking=true;
		rigid.motion.motionState.sweptTransform.centerOfMass1={baseX/7,baseY/7,0,0};
		float units=HavokBody::kVelScale*70*s_hkImpScale;
		rigid.motion.linVelocity={.674f*units*std::cos(heading),.674f*units*std::sin(heading),0,0};
		rigid.motion.angVelocity={0,0,spin,0};
		RestingVehicle::BumpedSupport state;unsigned frames=0;
		int writes=locationWrites+angleWrites+bodyWrites;
		while(frames<2250 && state.quiet<ParkedTyre::kRestSeconds) {
			assert(RestingVehicle::SupportBumped(&skid.ref,s_cfg,state,1/75.f));++frames;
		}
		assert(rigid.motion.brakingCalls>0 && state.quiet==ParkedTyre::kRestSeconds);
		assert(state.speed<.1f && state.angularSpeed<.08f);
		assert(locationWrites+angleWrites+bodyWrites==writes);
		printf("bumped motion %d heading %.1f spin %.3f settles in %.2fs; every wheel impulse loses energy\n",
			type,heading,spin,frames/75.f);
		missPhysical=true;rigid.motion.linVelocity={20,10,5,0};rigid.motion.angVelocity={.1f,.2f,spin,0};
		double energy=rigid.motion.Energy();unsigned calls=rigid.motion.brakingCalls;
		assert(RestingVehicle::SupportBumped(&skid.ref,s_cfg,state,1/75.f));
		assert(state.brakeImpulse==0 && state.quiet==0 && rigid.motion.Energy()==energy && rigid.motion.brakingCalls==calls);
		missPhysical=false;
	}
}

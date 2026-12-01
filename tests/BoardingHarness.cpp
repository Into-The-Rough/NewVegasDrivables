#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include "../drivables/Config.h"
#include "../dynamics/CarTransitionPlayback.h"

namespace CarAnim {
	struct Rider { bool active=false,mount=true; float sample=0; };
	bool SeatTransferPending(const Rider& r,void*) {
		return r.active && !CarTransitionPlayback::SeatTransferReached(r.sample,r.mount);
	}
}

//engine doubles follow the ida-proven matrix product, inverse and downward publication
struct NiVector3
{
	float x = 0, y = 0, z = 0;
	NiVector3 PS() const { return *this; }
};

struct NiMatrix33
{
	float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
	NiMatrix33() = default;
	NiMatrix33(float a,float b,float c,float d,float e,float f,float g,float h,float i)
		: cr{{a,b,c},{d,e,f},{g,h,i}} {}
	NiVector3 MultiplyVector(NiVector3 p) const
	{
		return {cr[0][0]*p.x+cr[0][1]*p.y+cr[0][2]*p.z,
			cr[1][0]*p.x+cr[1][1]*p.y+cr[1][2]*p.z,
			cr[2][0]*p.x+cr[2][1]*p.y+cr[2][2]*p.z};
	}
	void MultiplyMatrices(const NiMatrix33& rhs)
	{
		NiMatrix33 out;
		for(int r=0;r<3;r++) for(int c=0;c<3;c++) {
			out.cr[r][c]=0;
			for(int k=0;k<3;k++) out.cr[r][c]+=cr[r][k]*rhs.cr[k][c];
		}
		*this=out;
	}
};

struct NiTransform
{
	NiMatrix33 rotate;
	NiVector3 translate;
	float scale = 1;
	NiTransform() = default;
	NiTransform(const NiTransform& rhs) { *this=rhs; }
	void operator=(const NiTransform& rhs) { rotate=rhs.rotate; translate=rhs.translate; }
	void GetInverse(NiTransform& out) const
	{
		for(int r=0;r<3;r++) for(int c=0;c<3;c++) out.rotate.cr[r][c]=rotate.cr[c][r];
		out.scale=1/scale;
		auto t=out.rotate.MultiplyVector(translate);
		out.translate={-t.x*out.scale,-t.y*out.scale,-t.z*out.scale};
	}
};

template<class T> T ThisCall(unsigned address, const NiTransform* parent, NiTransform* out, const NiTransform* local)
{
	assert(address==0x62C250);
	NiTransform product;
	product.rotate=parent->rotate;
	product.rotate.MultiplyMatrices(local->rotate);
	product.scale=parent->scale*local->scale;
	auto p=parent->rotate.MultiplyVector(local->translate);
	product.translate={parent->translate.x+p.x*parent->scale,
		parent->translate.y+p.y*parent->scale,parent->translate.z+p.z*parent->scale};
	std::memcpy(out,&product,sizeof(product));
	return out;
}

struct NiFixedString
{
	const char* text;
	static NiFixedString Intern(const char* s) { return {s}; }
};

struct NiAVObject
{
	static constexpr unsigned kNiFlag_SaveExternalGeomData = 0x200;
	unsigned m_flags = 0;
	const char* name = "";
	NiAVObject* m_parent = nullptr;
	void* m_collisionObject = nullptr;
	NiTransform m_transformLocal, m_transformWorld;
	std::vector<NiAVObject*> children;
	float rest = 0, drop = 0;
	NiAVObject* GetObjectByName(NiFixedString* key)
	{
		if(!std::strcmp(name,key->text)) return this;
		for(auto child:children) if(auto found=child->GetObjectByName(key)) return found;
		return nullptr;
	}
	NiMatrix33& WorldRotate() { return m_transformWorld.rotate; }
	NiMatrix33& LocalRotate() { return m_transformLocal.rotate; }
	NiVector3& LocalTranslate() { return m_transformLocal.translate; }
	NiVector3& WorldTranslate() { return m_transformWorld.translate; }
};

constexpr unsigned kFormType_TESObjectREFR = 1;
struct TESForm { UInt32 refID = 0; unsigned typeID = kFormType_TESObjectREFR; };
struct TESObjectREFR : TESForm
{
	TESForm* baseForm = nullptr;
	void* parentCell = (void*)1;
	NiAVObject* root = nullptr;
	NiAVObject* GetRefNiNode() const { return root; }
	bool GetDisabled() const { return false; }
	bool IsDeleted() const { return false; }
	bool IsDestroyed() const { return false; }
};

namespace Drivables
{
	static TESObjectREFR* vehicle;
	static Config config;
	struct VehicleSessionState {
		bool airborne = false, seatedRiderActive = false;
		struct { bool rollover = false; } rolloverPose;
		struct {bool enteringCar=false,exitingCar=false;} transition; CarAnim::Rider carAnim;
		struct { float speed = 0; } planarMotion;
		unsigned mountPhase = 0;
		UInt32 mountVehID = 0;
	};
	static VehicleSessionState bank;
	static VehicleSessionState s_playerSession;
	static bool driving=false,bumped=false;
	static bool coasting=false;
	struct BankScope { BankScope(VehicleSessionState*) {} };
	void* CurrentDriverActor() { return nullptr; }
	TESForm* LookupForm(UInt32 id) { return vehicle && vehicle->refID==id ? vehicle : nullptr; }
	UInt8* GetVehicleNode(TESObjectREFR* ref) { return (UInt8*)ref->root; }
	Config* ProfileForVehicle(TESObjectREFR*) { return &config; }
	VehicleSessionState* SessionForVehicle(UInt32) { return driving ? &bank : nullptr; }
	bool IsUnoccupiedCoasting(UInt32) { return coasting; }
	namespace OneBody { bool IsHull(UInt32) { return true; } bool IsBumped(UInt32) { return bumped; } }
	namespace PuncturedTyre {
		bool WheelRest(NiAVObject* w,float& z) { z=w->rest; return true; }
		float CurrentDrop(NiAVObject* w) { return w->drop; }
	}
	namespace RestingVehicle { float Droop(const Config& c,int w) {
		float down=w<2 ? c.wheelTravelDownF : c.wheelTravelDownR;
		return down>=0 ? down : 8;
	} }
	void Log(const char*,...) {}
	void SyncSeatedRiderNode(TESObjectREFR*) {}
	NiVector3 WorldDeltaToLocal(NiAVObject* parent,const NiVector3& d)
	{
		NiTransform inverse;
		parent->m_transformWorld.GetInverse(inverse);
		auto p=inverse.rotate.MultiplyVector(d);
		return {p.x*inverse.scale,p.y*inverse.scale,p.z*inverse.scale};
	}
	void UpdateSceneObject(UInt8* raw)
	{
		auto n=(NiAVObject*)raw;
		if(n->m_parent) ThisCall<NiTransform*>(0x62C250,&n->m_parent->m_transformWorld,&n->m_transformWorld,&n->m_transformLocal);
		else std::memcpy(&n->m_transformWorld,&n->m_transformLocal,sizeof(NiTransform));
		for(auto child:n->children) UpdateSceneObject((UInt8*)child);
	}
}

#define BOARDING_TEST
#include "../drivables/Boarding.cpp"

static void Near(const NiTransform& a,const NiTransform& b,float tolerance=0.001f)
{
	for(int r=0;r<3;r++) for(int c=0;c<3;c++) assert(std::fabs(a.rotate.cr[r][c]-b.rotate.cr[r][c])<tolerance);
	assert(std::fabs(a.translate.x-b.translate.x)<tolerance);
	assert(std::fabs(a.translate.y-b.translate.y)<tolerance);
	assert(std::fabs(a.translate.z-b.translate.z)<tolerance);
	assert(std::fabs(a.scale-b.scale)<tolerance);
}

int main()
{
	using namespace Drivables;
	BoardingRock::State enter,leave,truck;
	BoardingRock::SeatChange(enter,1200,30,40,100,50,false);
	BoardingRock::SeatChange(leave,1200,30,40,100,50,true);
	BoardingRock::SeatChange(truck,6000,30,40,100,50,false);
	BoardingRock::Update(enter,.15f,1.8f);
	BoardingRock::Update(leave,.15f,1.8f);
	BoardingRock::Update(truck,.15f,1.8f);
	assert(enter.heave.position<0 && enter.roll.position<0 && enter.pitch.position>0);
	assert(std::fabs(leave.heave.position+enter.heave.position)<1e-6f);
	assert(std::fabs(truck.heave.position)<std::fabs(enter.heave.position));
	BoardingRock::State fine,coarse;
	BoardingRock::SeatChange(fine,1200,0,40,100,50,false); coarse=fine;
	for(int i=0;i<30;i++) BoardingRock::Update(fine,1/120.f,1.8f);
	BoardingRock::Update(coarse,.25f,1.8f);
	assert(std::fabs(fine.roll.position-coarse.roll.position)<1e-6f);
	for(int i=0;i<120;i++) BoardingRock::Update(fine,1/120.f,1.8f);
	BoardingRock::Update(coarse,1,1.8f);
	assert(std::fabs(fine.heave.position-coarse.heave.position)<.00001f);
	assert(std::fabs(fine.roll.position-coarse.roll.position)<.00001f);
	assert(fine.repeatAfter==0 && fine.repeatHeave==0 && coarse.repeatAfter==0);
	BoardingRock::Update(fine,4,1.8f); assert(fine.remaining==0 && fine.roll.position==0);
	assert(BoardingRock::TravelAllowed(8,7.9f,8,8,0,.1f));
	assert(!BoardingRock::TravelAllowed(8,8.1f,8,8,0,.1f));
	assert(BoardingRock::TravelAllowed(-8,-7.9f,8,8,0,.1f));
	assert(!BoardingRock::TravelAllowed(-8,-8.1f,8,8,0,.1f));
	assert(!BoardingRock::TravelAllowed(8.2f,8.1f,8,8,0,.1f));
	assert(!BoardingRock::TravelAllowed(0,0,8,8,0,std::numeric_limits<float>::quiet_NaN()));

	NiAVObject root,lean,chassis,parent[6],wheel[6],seat;
	auto attach=[](NiAVObject& child,NiAVObject& p,const char* name) { child.name=name; child.m_parent=&p; p.children.push_back(&child); };
	attach(lean,root,"##DrvLean"); attach(chassis,lean,"Bip01"); attach(seat,chassis,"RotControl");
	const char* names[]={"WheelFL","WheelFR","WheelRL","WheelRR","WheelR2L","WheelR2R"};
	for(int i=0;i<6;i++) { attach(parent[i],chassis,"suspension"); attach(wheel[i],parent[i],names[i]);
		parent[i].LocalTranslate()={i<2?100.f:i<4?-90.f:-120.f,(i&1)?-50.f:50.f,-20}; }
	chassis.LocalTranslate()={3,-2,10}; seat.LocalTranslate()={30,40,20};
	TESForm base; base.refID=2;
	TESObjectREFR ref; ref.refID=1; ref.baseForm=&base; ref.root=&root; vehicle=&ref;
	config.oneBody=1; config.nodeWheels=1; config.mass=1200; config.rideFrequencyHz=1.8f;
	config.wheelHalfWidthF=config.wheelHalfWidthR=5;
	config.wheelRadF=config.wheelRadR=20;
	config.dynamicsFrontDistance=100; config.dynamicsRearDistance=90; config.dynamicsHalfTrack=50;
	config.wheelTravelUpF=config.wheelTravelUpR=8;
	unsigned applied=0;
	for(float scale:{0.8f,1.f,1.2f}) for(float yaw:{0.f,.6f,2.f}) for(bool tandem:{false,true}) {
		Boarding::Reset(); config.tandemRear=tandem;
		root.m_transformLocal.scale=scale;
		root.LocalRotate()=NiMatrix33(std::cos(yaw),-std::sin(yaw),0,std::sin(yaw),std::cos(yaw),0,0,0,1);
		root.LocalTranslate()={10400,12500,1500};
		UpdateSceneObject((UInt8*)&root);
		NiTransform local[6],world[6],neutral,seatWorld;
		std::memcpy(&neutral,&lean.m_transformLocal,sizeof(neutral));
		std::memcpy(&seatWorld,&seat.m_transformWorld,sizeof(seatWorld));
		for(int i=0;i<6;i++) { std::memcpy(&local[i],&wheel[i].m_transformLocal,sizeof(NiTransform));
			std::memcpy(&world[i],&wheel[i].m_transformWorld,sizeof(NiTransform)); }
		Boarding::SeatChange(&ref,{30,40,20},false);
		for(int frame=0;frame<400;frame++) {
			Boarding::Restore(); Boarding::Update(1/120.f); Boarding::Present();
			if(Boarding::s_entries[0].applied) applied++;
			if(frame==15) assert(seat.WorldTranslate().z<seatWorld.translate.z-.01f);
			for(int i=0;i<(tandem?6:4);i++) Near(wheel[i].m_transformWorld,world[i],.005f);
			NiTransform once; std::memcpy(&once,&lean.m_transformLocal,sizeof(once));
			Boarding::Present(); Near(once,lean.m_transformLocal);
			Boarding::Restore(); Near(lean.m_transformLocal,neutral);
			for(int i=0;i<6;i++) Near(wheel[i].m_transformLocal,local[i]);
		}
		Near(seat.m_transformWorld,seatWorld,.005f);
		assert(Boarding::s_entries[0].refID==0);
	}
	assert(applied>1000);
	Boarding::SeatChange(&ref,{30,40,20},true); Boarding::Update(.15f); Boarding::Present();
	assert(Boarding::s_entries[0].applied);
	Boarding::Reset(); auto clean=lean.m_transformLocal; Boarding::Present(); Near(clean,lean.m_transformLocal);
	wheel[0].LocalTranslate().z=7.99f; UpdateSceneObject((UInt8*)&root);
	Boarding::SeatChange(&ref,{30,40,20},false); Boarding::Update(.15f); Boarding::Present();
	assert(Boarding::s_entries[0].applied);
	assert(wheel[0].LocalTranslate().z < 7.99f);
	Boarding::Reset(); wheel[0].LocalTranslate().z=0; UpdateSceneObject((UInt8*)&root);
	wheel[0].m_flags=NiAVObject::kNiFlag_SaveExternalGeomData;
	Boarding::SeatChange(&ref,{30,40,20},false); Boarding::Update(.15f); Boarding::Present();
	assert(!Boarding::s_entries[0].applied); Boarding::Reset(); wheel[0].m_flags=0;
	Boarding::SeatChange(&ref,{30,40,20},false); Boarding::Update(.15f); Boarding::Present();
	assert(Boarding::s_entries[0].applied);
	lean.LocalTranslate().z=12;
	Boarding::Restore(); assert(lean.LocalTranslate().z==12);
	Boarding::Reset();
	lean.LocalTranslate().z=0; UpdateSceneObject((UInt8*)&root);
	Boarding::SeatChange(&ref,{30,40,20},false); Boarding::Update(.15f);
	driving=true; bank.airborne=true; Boarding::Present(); assert(!Boarding::s_entries[0].applied);
	bank.airborne=false; bank.planarMotion.speed=200; Boarding::Present(); assert(!Boarding::s_entries[0].applied);
	bank.planarMotion.speed = 0;
	bank.rolloverPose.rollover = true;
	Boarding::Present();
	assert(!Boarding::s_entries[0].applied);
	driving=false; coasting=true; Boarding::Present(); assert(!Boarding::s_entries[0].applied);
	coasting=false; bumped=true; Boarding::Present(); assert(!Boarding::s_entries[0].applied);
	bumped=false; Boarding::Present(); assert(Boarding::s_entries[0].applied);
	NiAVObject replacement; replacement.name="##DrvLean";
	root.children[0]=&replacement;
	Boarding::Restore(); assert(replacement.LocalTranslate().z==0);
	root.children[0]=&lean; Boarding::Reset();
	for(bool golf:{false,true}) for(bool companion:{false,true}) for(bool leaving:{false,true}) for(bool animated:{false,true}) {
		Boarding::Reset();
		NiTransform identity;
		std::memcpy(&lean.m_transformLocal,&identity,sizeof(identity));
		std::memcpy(&chassis.m_transformLocal,&identity,sizeof(identity));
		root.m_transformLocal.scale=1;
		root.LocalRotate()=NiMatrix33();
		config.tandemRear=false;
		config.mass=golf ? 350 : 1200;
		config.rideFrequencyHz=golf ? 2 : 1.5f;
		config.dynamicsFrontDistance=golf ? 87.977f : 100;
		config.dynamicsRearDistance=golf ? 68.239f : 90;
		config.dynamicsHalfTrack=golf ? 37.716f : 50;
		config.wheelTravelUpF=config.wheelTravelUpR=golf ? 3 : 8;
		config.wheelTravelDownF=config.wheelTravelDownR=golf ? 23.937f : 6;
		const float buggyTravel[]={-3.69f,5.64f,2.04f,-5.03f};
		for(int i=0;i<4;i++) {
			std::memcpy(&wheel[i].m_transformLocal,&identity,sizeof(identity));
			parent[i].LocalTranslate()={i<2?config.dynamicsFrontDistance:-config.dynamicsRearDistance,
				(i&1)?-config.dynamicsHalfTrack:config.dynamicsHalfTrack,-20};
			wheel[i].rest=golf && i>=2 ? 14.063f : 0;
			wheel[i].LocalTranslate().z=wheel[i].rest+(golf ? 3 : buggyTravel[i]);
		}
		UpdateSceneObject((UInt8*)&root);
		NiTransform world[4];
		for(int i=0;i<4;i++) std::memcpy(&world[i],&wheel[i].m_transformWorld,sizeof(NiTransform));
		float neutralZ=lean.WorldTranslate().z;
		driving=animated || !leaving; bank={}; bank.mountPhase=1;
		bank.transition.enteringCar=animated && !leaving;
		bank.transition.exitingCar=animated && leaving;
		bank.carAnim={animated,!leaving,0};
		s_playerSession.mountPhase=leaving?2:1; s_playerSession.mountVehID=ref.refID;
		Boarding::SeatChange(&ref,golf ? NiVector3{-63,19,7} : NiVector3{},leaving);
		if(companion) Boarding::SeatChange(&ref,golf ? NiVector3{-63,-19,7} : NiVector3{-60,0,48},leaving);
		for(int i=0;i<(animated?108:0);i++) {
			Boarding::Update(1/120.f); Boarding::Present();
			assert(!Boarding::s_entries[0].applied);
			assert(Boarding::s_entries[0].spring.heave.position==0);
			assert(Boarding::s_entries[0].spring.remaining==BoardingRock::kDuration);
		}
		bank.carAnim.sample=leaving?.9f:1.65f;
		float peak=0,secondPeak=0,previous=0,step=0;
		for(int i=0;i<400;i++) {
			Boarding::Restore(); Boarding::Update(1/120.f); Boarding::Present();
			if(i==0) assert(Boarding::s_entries[0].applied && bank.mountPhase==1);
			if(i==108) { bank.mountPhase=0; s_playerSession.mountPhase=0; bank.carAnim.active=false; }
			float z=lean.WorldTranslate().z-neutralZ;
			peak=std::fmax(peak,std::fabs(z));
			if(i>=90 && i<180) secondPeak=std::fmax(secondPeak,std::fabs(z));
			step=std::fmax(step,std::fabs(z-previous)); previous=z;
			if(golf) assert(z>=-.005f);
			for(int w=0;w<4;w++) {
				Near(wheel[w].m_transformWorld,world[w],.005f);
				float travel=wheel[w].LocalTranslate().z-wheel[w].rest;
				assert(travel<=config.wheelTravelUpF+.005f);
				assert(travel>=-config.wheelTravelDownF-.005f);
			}
			assert(Boarding::s_entries[0].peakTravel<=BoardingRock::kTravel);
		}
		assert(peak>1.8f && peak<=BoardingRock::kTravel+.005f);
		assert(secondPeak>1.8f);
		assert(step<.75f);
		assert(Boarding::s_entries[0].refID==0);
		assert(std::fabs(previous)<.005f);
		std::printf("%s %s companion %d animated %d: peak %.3f, second %.3f, largest frame step %.3f\n",
			golf?"golf":"buggy",leaving?"exit":"enter",companion,animated,peak,secondPeak,step);
	}
	Boarding::Reset(); bank={}; driving=false;
	NiAVObject doorL,doorR,doorRL,doorRR;
	attach(doorL,chassis,"DoorFL"); attach(doorR,chassis,"DoorFR");
	attach(doorRL,chassis,"DoorRL"); attach(doorRR,chassis,"DoorRR");
	Boarding::DoorPose(&ref,0,3); assert(Boarding::s_entries[0].refID==0);
	Boarding::DoorPose(&ref,.8f,1); Boarding::DoorPose(&ref,.1f,1);
	assert(Boarding::s_entries[0].refID==0);
	Boarding::DoorPose(&ref,.01f,1);
	assert(Boarding::s_entries[0].doorRemaining>0 && Boarding::s_entries[0].spring.remaining==0);
	assert(Boarding::s_entries[0].doorRoll.velocity<0);
	Boarding::Update(.05f); Boarding::Present(); assert(Boarding::s_entries[0].applied);
	float remaining=Boarding::s_entries[0].doorRemaining;
	Boarding::DoorPose(&ref,0,1); assert(Boarding::s_entries[0].doorRemaining==remaining);
	Boarding::Restore(); Boarding::Update(1); assert(Boarding::s_entries[0].refID==0);
	Boarding::DoorPose(&ref,.8f,3); Boarding::DoorPose(&ref,0,3);
	assert(Boarding::s_entries[0].doorHeave.velocity<0 && Boarding::s_entries[0].doorRoll.velocity==0);
	Boarding::Reset(); Boarding::DoorPose(&ref,.8f,3); Boarding::Reset();
	Boarding::DoorPose(&ref,0,3); assert(Boarding::s_entries[0].refID==0);
	for(unsigned mask:{1u,3u,4u,8u,12u,15u}) {
		Boarding::Reset(); config.mass=1850; config.dynamicsHalfTrack=65.596f;
		config.wheelTravelUpF=config.wheelTravelUpR=18;
		config.wheelTravelDownF=config.wheelTravelDownR=18;
		for(int w=0;w<4;w++) {
			parent[w].LocalTranslate()={w<2?125.879f:-125.879f,(w&1)?-65.596f:65.596f,-20};
			wheel[w].LocalTranslate().z=wheel[w].rest;
		}
		UpdateSceneObject((UInt8*)&root);
		float baseline=lean.WorldTranslate().z,peak=0;
		NiTransform world[4];for(int w=0;w<4;w++) world[w]=wheel[w].m_transformWorld;
		Boarding::DoorPose(&ref,.8f,mask);Boarding::DoorPose(&ref,0,mask);
		for(int i=0;i<132;i++) {
			Boarding::Restore();Boarding::Update(1/120.f);Boarding::Present();
			peak=std::fmax(peak,std::fabs(lean.WorldTranslate().z-baseline));
			for(int w=0;w<4;w++) Near(world[w],wheel[w].m_transformWorld,.005f);
			assert(Boarding::s_entries[0].peakTravel<=BoardingRock::kTravel);
		}
		assert(peak>1.3f && peak<BoardingRock::kTravel);
		assert(Boarding::s_entries[0].refID==0);
		std::printf("corvega door mask %u: peak body heave %.3f\n",mask,peak);
	}
	//doors posed one at a time in a frame keep their own swings, each slams as it shuts
	Boarding::Reset();
	Boarding::DoorPose(&ref, .8f, 1);
	Boarding::DoorPose(&ref, .8f, 2);
	Boarding::DoorPose(&ref, .01f, 1);
	Boarding::DoorPose(&ref, .5f, 2);
	assert(Boarding::s_entries[0].doorRemaining > 0 && Boarding::s_entries[0].doorRoll.velocity < 0);
	float leftRoll = Boarding::s_entries[0].doorRoll.velocity, leftHeave = Boarding::s_entries[0].doorHeave.velocity;
	assert(Boarding::s_doors[0].refID == ref.refID && Boarding::s_doors[0].closure.opened == 2);
	Boarding::DoorPose(&ref, .01f, 2);
	assert(Boarding::s_entries[0].doorRoll.velocity > leftRoll && Boarding::s_entries[0].doorHeave.velocity < leftHeave);
	assert(Boarding::s_doors[0].refID == 0);
	//a door the ride lost mid swing never slams and never holds the record open
	Boarding::Reset();
	Boarding::DoorPose(&ref, .8f, 4);
	Boarding::DoorPose(&ref, .8f, 8, 15 & ~4u);
	assert(Boarding::s_doors[0].closure.opened == 8);
	Boarding::DoorPose(&ref, .01f, 8, 15 & ~4u);
	assert(Boarding::s_entries[0].doorRoll.velocity > 0 && Boarding::s_doors[0].refID == 0);
	float rearRoll = Boarding::s_entries[0].doorRoll.velocity;
	Boarding::DoorPose(&ref, .01f, 4, 15 & ~4u);
	assert(Boarding::s_entries[0].doorRoll.velocity == rearRoll);
	Boarding::Reset();
	doorR.name="missing";
	Boarding::DoorPose(&ref,.8f,2); Boarding::DoorPose(&ref,0,2);
	assert(Boarding::s_entries[0].refID==0);
	std::puts("door slam: visible close only, one event, side response, missing doors and reset passed");
	std::printf("boarding: %u poses preserve wheel world transforms; pulses, limits, restore, save reset and frame-rate checks passed\n",applied);
}

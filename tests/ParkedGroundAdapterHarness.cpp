#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using UInt8 = unsigned char;
using UInt32 = unsigned;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESForm { UInt32 refID = 0; };
struct TESObjectREFR
{
	UInt32 refID = 0;
	TESForm* baseForm = nullptr;
	bool actor = false;
	bool IsActor() const { return actor; }
};
struct hkpMotion { enum { kMotionType_FixedRigid = 5 }; UInt8 type = 5; };
struct hkpWorldObject { UInt8 collisionType = 1; };
struct hkpRigidBody : hkpWorldObject { hkpMotion motion; };
struct DatumRayTrace
{
	float top = 0, bottom = 0, ground = 0;
	NiVector3 normal;
	UInt32 ownerRef = 0, ownerBase = 0;
	UInt8* body = nullptr;
	int casts = 0, pierces = 0;
};
static bool IsHull(UInt32 id) { return id == 20; }
static void* ProfileForForm(UInt32 id) { static int profile; return id == 30 ? &profile : nullptr; }
static UInt32 WalkerProbeFilter() { return 37; }
struct Hit
{
	float height;
	TESObjectREFR* owner;
	hkpRigidBody* body;
	NiVector3 normal = {0,0,1};
};
static std::vector<Hit> hits;
static unsigned cursor;
static bool lastSkipDriveBody;
static bool badFraction;
static bool ProbeRay(float, float, float top, float, float, float bottom, UInt32 filter,
	float* fraction, UInt32* actor, TESObjectREFR** owner, void*, UInt8** body,
	NiVector3* normal, bool skipDriveBody)
{
	assert(filter == 37 && top > bottom);
	lastSkipDriveBody = skipDriveBody;
	if (cursor >= hits.size()) return false;
	const Hit& hit = hits[cursor++];
	assert(hit.height <= top && hit.height >= bottom);
	*fraction = badFraction ? std::numeric_limits<float>::quiet_NaN()
		: (top-hit.height)/(top-bottom);
	*actor = hit.owner && hit.owner->actor ? hit.owner->refID : 0;
	*owner = hit.owner;
	*body = (UInt8*)hit.body;
	*normal = hit.normal;
	return true;
}
#include <ParkedGroundImplementation.inc>

int main()
{
	hkpRigidBody fixed, parked, dynamic, phantom;
	parked.motion.type=4; dynamic.motion.type=1; phantom.collisionType=2;
	TESForm vehicleBase{30};
	TESObjectREFR self{10}, neighbour{20}, unregisteredVehicle{21,&vehicleBase}, actor{22,nullptr,true};
	float ground=-999;
	DatumRayTrace trace;
	for(auto obstacle:{&neighbour,&unregisteredVehicle,&actor}) {
		//registered vehicle geometry remains an obstruction even if its body reports fixed
		hits={{4808,&self,&parked},{4693,obstacle,&fixed},{4347,nullptr,&fixed}}; cursor=0;
		assert(RayGroundZ(0,0,4380,&self,&ground,512,(UInt8*)&parked,&trace,true));
		assert(std::fabs(ground-4347)<.001f && trace.casts==3 && trace.pierces==2);
		assert(!lastSkipDriveBody && trace.ownerRef==0 && trace.body==(UInt8*)&fixed);
	}
	for(auto obstruction:{&parked,&dynamic,&phantom,(hkpRigidBody*)nullptr}) {
		hits={{4693,nullptr,obstruction},{4347,nullptr,&fixed}}; cursor=0;
		assert(RayGroundZ(0,0,4380,&self,&ground,512,nullptr,&trace,true));
		assert(std::fabs(ground-4347)<.001f && trace.pierces==1);
	}
	for(NiVector3 normal:{NiVector3{0,0,-1},NiVector3{0,0,0},NiVector3{1,0,.1f}}) {
		hits={{4693,nullptr,&fixed,normal},{4347,nullptr,&fixed}}; cursor=0;
		assert(RayGroundZ(0,0,4380,&self,&ground,512,nullptr,&trace,true));
		assert(std::fabs(ground-4347)<.001f && trace.pierces==1);
	}
	//the aircraft observation path can still see a supporting vehicle
	hits={{4693,&neighbour,&parked}}; cursor=0;
	assert(RayGroundZ(0,0,4380,&self,&ground,512,nullptr,&trace));
	assert(lastSkipDriveBody && std::fabs(ground-4693)<.001f && trace.pierces==0);
	hits.clear();
	for(int i=0;i<6;i++) hits.push_back({4800.f-i*10,&neighbour,&parked});
	cursor=0; ground=-999;
	assert(!RayGroundZ(0,0,4380,&self,&ground,512,nullptr,&trace,true));
	assert(cursor==5 && trace.casts==5 && trace.pierces==5 && ground==-999);
	hits={{4347,nullptr,&fixed}}; cursor=0; badFraction=true;
	assert(!RayGroundZ(0,0,4380,&self,&ground,512,nullptr,&trace,true) && ground==-999);
	badFraction=false; cursor=0;
	assert(!RayGroundZ(0,0,std::numeric_limits<float>::quiet_NaN(),&self,&ground,512,nullptr,&trace,true));
	assert(cursor==0 && ground==-999);
	std::puts("parked rays pierce vehicles/actors/movable bodies, retain fixed ground, bound retries and preserve gear queries");
}

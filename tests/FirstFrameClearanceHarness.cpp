#include <cassert>
#include <cstdio>

struct NiAVObject {};
static bool nativeBody, truck;
static int rigQueries;
static bool HkActive() { return nativeBody; }
namespace PuncturedTyre {
	static bool FindTruckRig(NiAVObject*) { rigQueries++; return truck; }
}
static float BaseLift(bool widthGuardProfile, bool retained, bool live, bool truckRig)
{
	nativeBody = live;
	truck = truckRig;
	rigQueries = 0;
	struct { bool restingWheelPose; } motion{retained};
	struct { float visualGroundLift; } history{36.6f};
	NiAVObject object;
	NiAVObject* root=&object;
#include <FirstFrameClearanceImplementation.inc>
	return history.visualGroundLift;
}
int main()
{
	assert(BaseLift(true,true,false,false)==0 && rigQueries==0);
	assert(BaseLift(true,true,true,false)==0 && rigQueries==0);
	assert(BaseLift(true,false,true,false)==0 && rigQueries==0);
	assert(BaseLift(true,false,false,true)==0 && rigQueries==1);
	assert(BaseLift(false,true,true,true)==36.6f && rigQueries==0);
	assert(BaseLift(true,false,false,false)==36.6f && rigQueries==1);
	std::puts("retained poses block the 36.6-unit legacy Base lift before native wake; legacy profiles and lazy rig queries remain unchanged");
}

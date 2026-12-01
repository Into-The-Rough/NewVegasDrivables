#pragma once

#include "RideBoardingPolicy.h"

class TESObjectREFR;
class Actor;

namespace Drivables::RideBoarding
{
	//where a driver joining this ride stands, invalid when the ride has no mount point
	RideBoardingPolicy::Spot DriverSpot(TESObjectREFR* vehicle, Actor* driver);
	//engine-moves the driver to the ride's stand, false leaves him where he is
	bool PlaceDriver(Actor* driver, TESObjectREFR* vehicle);
	//a driver with no 3d is engine-moved to the stand, or onto the vehicle without one
	void MoveLateDriver(Actor* driver, TESObjectREFR* vehicle);
}

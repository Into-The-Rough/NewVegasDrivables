#pragma once
#include "src/LaneRoad.h"

namespace Drivables {
	//a ride on the road its binder drives it along: a patrol road either way, or a trip's road
	struct RoadBinding {
		const Lanes::Road* road = nullptr;
		const char* name = "";
		UInt8 direction = 0;
		//what its binder knew the ride by as its frame began and the call that tells what it knows it by now, a frame goes on while the two agree
		UInt32 serial = 0;
		UInt32 (*serialNow)(UInt32 vehicle) = nullptr;
		//the share of its road's own pace limits it keeps to, 0 on a road ridden by its cruise alone
		float limits = 0;

		bool Current(UInt32 vehicle) const { return serialNow && serialNow(vehicle) == serial; }
	};
}

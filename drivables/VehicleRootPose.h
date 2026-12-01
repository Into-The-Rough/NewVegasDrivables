#pragma once
#include "internal/base_defs.h"

class Actor;

namespace Drivables
{
	void SyncVehicleNode(Actor* vehicle, float yaw);

	namespace VehicleRootPose
	{
		UInt8* Stage(Actor* vehicle, float yaw);
	}
}

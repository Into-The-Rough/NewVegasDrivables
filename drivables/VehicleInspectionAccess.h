#pragma once
#include "Config.h"

namespace Drivables::VehicleInspectionAccess
{
	struct ActorRide
	{
		UInt32 vehicleID = 0;
		bool livingMount = false;
	};
	struct Motion
	{
		bool scalarSpeed = false;
		float speed = 0, vx = 0, vy = 0;
		bool engineRunning = false;
	};
	struct MountStatus
	{
		bool staminaInitialized = false;
		float stamina = 0;
		bool panicking = false;
	};
	ActorRide ActorRideFor(UInt32 actorID);
	UInt32 DriverForVehicle(UInt32 vehicleID);
	//every vehicle a ride session drives now, the player's included
	UInt32 DrivenVehicles(UInt32* vehicles, UInt32 capacity);
	bool ReadMotion(UInt32 vehicleID, Motion& motion);
	MountStatus MountStatusFor(UInt32 vehicleID);
}

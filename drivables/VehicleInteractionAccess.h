#pragma once
#include "Config.h"

struct NiVector3;

namespace Drivables
{
	UInt32 DrivablesFrame();
	bool CameraAimRay(NiVector3& origin, NiVector3& direction);
	bool IsUnoccupiedCoasting(UInt32 vehicleID);
	float UnoccupiedCoastSpeed(UInt32 vehicleID);
}

namespace Drivables::VehicleInteractionAccess
{
	bool NpcDrivesVehicle(UInt32 vehicleID);
	//the player put its driver at the controls
	bool Lent(UInt32 vehicleID);
	bool LentAt(unsigned slot);
	UInt32 ActiveRiderAt(unsigned slot);
	UInt32 RiderAt(unsigned slot);
	UInt32 VehicleAt(unsigned slot);
	bool PlayerRideBlocksPrompt();
	void QueueProximityRob(unsigned slot, UInt32 riderID);
}

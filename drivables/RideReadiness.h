#pragma once
#include "Config.h"

class TESObjectREFR;

namespace Drivables
{
	bool AiVehicleAlive(TESObjectREFR* vehicle);
	bool AiVehicleReady(TESObjectREFR* vehicle);
	//what a ride that is not ready is waiting on, for the log
	const char* AiVehicleUnready(TESObjectREFR* vehicle);
	bool AiDriverReady(UInt32 driverID);
	bool VehicleCanDrive(TESObjectREFR* vehicle, const Config* profile);
	const char* RideRefusal(TESObjectREFR* vehicle);
}

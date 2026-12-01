#pragma once

#include "Config.h"

namespace Drivables::VehicleRadio
{
	void BeginDrive(UInt32 vehicleRefID, bool capable, bool deadDash);
	void EndDrive();
	void Reset();
	void DisarmInput();
	const char* UpdateInput(float dt, bool toggleHeld, bool nextHeld, bool allowInput);
	void UpdateInactive(float dt);
}

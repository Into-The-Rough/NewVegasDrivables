#pragma once
#include "DriveActions.h"

namespace Drivables
{
	float ShapePadAxis(float raw);
	bool KeyHeld(UInt32 scanCode);
	namespace PlayerDriveInput
	{
		DriveActions Sample(const Config& config, bool driving, float speed);
		void HoldTestDrive(float targetMps, UInt32 frames);
	}
}

#pragma once
#include "Config.h"

namespace Drivables
{
	enum DriveInputSource : UInt8 {
		kInputNone,
		kInputKeyboard,
		kInputController,
		kInputMixed
	};
	struct DriveActions {
		float throttle = 0;
		float brake = 0;
		float reverse = 0;
		float steer = 0;
		//m/s an ai speed governor holds the ride to, zero leaves throttle and brake in charge
		float pace = 0;
		float handbrake = 0;
		float padRawThrottle = 0;
		float padRawBrake = 0;
		float padRawSteer = 0;
		float padThrottle = 0;
		float padBrake = 0;
		float padSteer = 0;
		bool analogueSteer = false;
		bool boost = false;
		bool jump = false;
		//out of gear, the throttle revs the engine free of the wheels
		bool neutral = false;
		DriveInputSource source = kInputNone;
	};

}

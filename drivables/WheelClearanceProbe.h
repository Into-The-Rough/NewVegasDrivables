#pragma once
#include "SceneQueries.h"

namespace Drivables
{
	enum WheelClearanceSample
	{
		kWheelSampleCentre,
		kWheelSampleLongitudinal,
		kWheelSampleLeft,
		kWheelSampleRight
	};

	struct WheelClearanceProbe
	{
		bool valid = false;
		bool derived = false;
		int sample = -1;
		float clearance = 3.4e38f;
		float centerX = 0, centerY = 0, centerZ = 0;
		float supportX = 0, supportY = 0, supportZ = 0;
		float groundZ = 0;
		float safety = 0;
		GroundContactTrace ground;
	};

}

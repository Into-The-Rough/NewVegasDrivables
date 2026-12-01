#pragma once
#include "Config.h"
#include <cstddef>

namespace Drivables
{
	bool ResolveSupportHull(UInt32 id, const DrivingDynamics::SupportPoint*& points,
		size_t& count);
}

#pragma once
#include <cstdint>

namespace Drivables {
	struct DriveActions;

	struct RoadControlFilter {
		void* context = nullptr;
		//the person it holds the ride for, 0 for nobody
		uint32_t (*apply)(void*, DriveActions&) = nullptr;

		uint32_t Apply(DriveActions& actions) const
		{
			return apply ? apply(context, actions) : 0;
		}
	};
}

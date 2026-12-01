#pragma once
#include <cstdint>

class NiNode;

namespace Drivables::WheelClearance {
	struct Scene;
}

namespace Drivables::BicycleRoads {
	constexpr uint32_t kCapacity = 32;

	struct Candidates {
		uint32_t ids[kCapacity] = {}, count = 0;
		bool limited = false;
	};

	NiNode* Resolve(uint32_t id);
	Candidates Nearby(const WheelClearance::Scene& scene);
}

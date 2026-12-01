#pragma once
#include <cstdint>

namespace Drivables {
	struct Config;
}

namespace Drivables::TrafficYield {
	struct Decision { bool reassess = false, frustrated = false; };

	Decision Update(uint32_t vehicle, uint32_t blocker, bool queueFront, bool blocked,
		float speed, const Config& config, float dt, uint32_t binding = 0);
	void Tick(float dt);
	void Reset();
}

#pragma once
#include <cstdint>

namespace Drivables::MotorcycleTumbleTrace {
	void Observe(float dt, bool nearGround, bool clearAir, uint32_t event);
	void Update(float dt);
}

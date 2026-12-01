#pragma once
#include <cstdint>

namespace VehicleAudio {
	struct SessionInput;
}

namespace Drivables::NpcEngineAudio {
	void Update(uint32_t& token, uint32_t vehicleID, const char* profile, bool exhaust,
		const VehicleAudio::SessionInput& input);
	void Pause(uint32_t vehicleID, float dt);
	void Stop(uint32_t& token);
	void Reset();
}

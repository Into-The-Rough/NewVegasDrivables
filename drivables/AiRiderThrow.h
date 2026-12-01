#pragma once
#include <cstdint>

namespace Drivables::AiRiderThrow {
	//an ai rider coming off its bike, noted in its bank's frame with the bike's position and planar velocity
	void Queue(uint32_t vehicle, uint32_t rider, float x, float y, float z, float vx, float vy, const char* why);
	//after every ai bank has run its frame, each noted rider is thrown clear and watched to remount
	void Flush();
}

#include "dynamics/HorseHitDirection.h"
#include <cassert>
#include <limits>

int main()
{
	using namespace HorseHitDirection;
	assert(Select(0, -1, 2, false) == kFrontLeft);
	assert(Select(0, 1, 2, false) == kFrontRight);
	assert(Select(0, -2, 0, false) == kLeft);
	assert(Select(0, 2, 0, false) == kRight);
	assert(Select(0, -1, -2, false) == kBackLeft);
	assert(Select(0, 1, -2, false) == kBackRight);
	assert(Select(1.57079632679f, 2, 1, false) == kFrontLeft);
	assert(Select(1.57079632679f, 2, -1, false) == kFrontRight);
	assert(Select(0, 0, 0, false) == kFrontLeft);
	assert(Select(0, 0, 0, true) == kFrontRight);
	assert(Select(std::numeric_limits<float>::quiet_NaN(), 1, 1, true)
		== kFrontRight);
	return 0;
}

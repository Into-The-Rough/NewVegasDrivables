#include "../drivables/WeaponCadence.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>
int main()
{
	for (int hz : {30, 60, 144}) {
		float timer = 0; unsigned count = 0;
		for (int i = 0; i < hz * 10; ++i) count += WeaponCadence::Advance(timer, 1.0f/hz, .02f, true);
		std::printf("%d Hz: %u rounds in ten seconds\n", hz, count);
		assert(count >= 500 && count <= 501);
		assert(WeaponCadence::Advance(timer, .1f, .02f, false) == 0 && timer == 0);
		assert(WeaponCadence::Advance(timer, 20, .02f, true) <= 5);
		assert(WeaponCadence::Advance(timer, std::numeric_limits<float>::quiet_NaN(), .02f, true) == 0);
	}
}

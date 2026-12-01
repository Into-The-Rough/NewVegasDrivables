#include "../dynamics/MotorcycleAirControl.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace MotorcycleAirControl;

int main()
{
	float left[3] = { 0, 1, 0 }, angular[3] = { .3f, 0, -.2f }, result[3];
	assert(Command(1, 0) == 1 && Command(0, 1) == -1 && Command(1, 1) == 0);
	assert(Shift(left, angular, 1, .02f, result) && result[1] > 0);
	assert(result[0] == angular[0] && result[2] == angular[2]);
	assert(Shift(left, angular, -1, .02f, result) && result[1] < 0);
	assert(!Shift(left, angular, 0, .02f, result));
	assert(!Shift(left, angular, 1, 0, result));
	assert(!Shift(left, angular, 1, -1, result));
	float nan = std::numeric_limits<float>::quiet_NaN();
	assert(!Shift(left, angular, nan, .02f, result));
	assert(!Shift(left, angular, 1, nan, result));
	assert(Command(nan, 1) == 0);
	angular[1] = 3;
	assert(!Shift(left, angular, 1, .02f, result));
	assert(Shift(left, angular, -1, .02f, result) && result[1] > 2.9f && result[1] < 3);
	angular[1] = 0;
	assert(Shift(left, angular, 1, 1, result) && result[1] <= kPitchAcceleration * .05f);
	left[1] = .8f; left[2] = .6f;
	assert(Shift(left, angular, 1, .02f, result));
	assert(result[0] == angular[0]);
	assert(std::fabs(-.6f*(result[1]-angular[1]) + .8f*(result[2]-angular[2])) < 1e-6f);
	left[1] = nan; assert(!Shift(left, angular, 1, .02f, result));
	left[1] = 0; left[2] = 0; assert(!Shift(left, angular, 1, .02f, result));
	left[1] = 1;
	for (int hz : {30, 60, 144}) {
		angular[1] = 0;
		float angle = 0;
		for (int n = 0; n < hz; ++n) {
			if (Shift(left, angular, 1, 1.0f/hz, result)) angular[1] = result[1];
			angle += angular[1]/hz;
			assert(angular[1] <= kPitchRateLimit + 1e-6f);
		}
		assert(std::fabs(angular[1]-kPitchRateLimit) < 1e-5f);
		assert(angle > .90f && angle < .94f);
		//the logged nose-down takeoff was roughly 26 degrees/second
		angular[1] = .4538f;
		for (int n = 0; n < hz/5; ++n)
			if (Shift(left, angular, -1, 1.0f/hz, result)) angular[1] = result[1];
		assert(std::fabs(angular[1]) < .06f);
		std::printf("%d Hz: bounded pitch %.3f rad, takeoff rate countered to %.4f rad/s\n", hz, angle, angular[1]);
	}
	puts("motorcycle air pitch: direction, axes, limits, invalid inputs and takeoff correction passed");
}

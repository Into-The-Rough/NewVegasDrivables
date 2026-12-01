#include "../camera/HopperRideHeight.h"

#include <cmath>
#include <cstdio>
#include <limits>

using namespace Drivables;

static int failures = 0;

static void Check(bool value, const char* name)
{
	if (!value) {
		std::printf("FAIL: %s\n", name);
		failures++;
	}
}

int main()
{
	HopperRideHeight::State ride;
	Check(HopperRideHeight::Advance(ride, 1000, 1.0f / 60) == 0 && ride.valid,
		"first sample seeds the average");
	float worst = 0, boomLow = 1e9f, boomHigh = -1e9f;
	for (int frame = 0; frame < 600; frame++) {
		float t = frame / 60.0f;
		float hull = 1000 + 45.0f * std::fabs(std::sin(3.14159265f * 2.0f * t));
		float offset = HopperRideHeight::Advance(ride, hull, 1.0f / 60);
		if (std::fabs(offset) > worst) worst = std::fabs(offset);
		if (frame > 240) {
			float boom = hull - offset;
			if (boom < boomLow) boomLow = boom;
			if (boom > boomHigh) boomHigh = boom;
		}
	}
	Check(boomHigh - boomLow < 12.0f, "two bounces a second leave the boom within a few units");
	Check(worst <= HopperRideHeight::kMaximumOffset, "offset stays bounded");
	HopperRideHeight::State climb;
	HopperRideHeight::Advance(climb, 0, 1.0f / 60);
	float offset = 0;
	for (int frame = 0; frame < 180; frame++)
		offset = HopperRideHeight::Advance(climb, 100, 1.0f / 60);
	Check(std::fabs(offset) < 1.0f, "a step in ground height is caught up within three seconds");
	HopperRideHeight::State overshoot;
	HopperRideHeight::Advance(overshoot, 0, 1.0f / 60);
	float lowest = 1;
	for (int frame = 0; frame < 300; frame++)
		lowest = std::fmin(lowest, HopperRideHeight::Advance(overshoot, 100, 1.0f / 60));
	Check(lowest > -0.5f, "critical damping never overshoots the hull");
	Check(HopperRideHeight::Advance(climb, 5000, 1.0f / 60) == 0 && climb.z == 5000,
		"a teleport snaps the average");
	Check(HopperRideHeight::Advance(climb, std::numeric_limits<float>::quiet_NaN(), 1.0f / 60) == 0
		&& !climb.valid, "invalid height resets");
	HopperRideHeight::Advance(climb, 10, 1.0f / 60);
	Check(HopperRideHeight::Advance(climb, 20, std::numeric_limits<float>::quiet_NaN()) == 10,
		"invalid delta holds the average");
	std::printf("hopper ride height %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}

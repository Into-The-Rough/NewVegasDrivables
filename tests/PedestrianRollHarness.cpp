#include "dynamics/PedestrianRoll.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace Drivables::PedestrianBonnet;

int main()
{
	assert(!Find(0x000BBF));
	assert(!Find(0x000AE3));
	unsigned cases = 0;
	for (const auto& p : kProfiles) {
		assert(Find(p.profileLow) == &p);
		Point hit {p.contactMinX + 2, 0, 22};
		assert(FrontContact(p, hit));
		assert(!FrontContact(p, {p.contactMinX - 2, 0, 22}));
		assert(!FrontContact(p, {hit.x, p.contactMaxY + 2, 22}));
		assert(!FrontContact(p, {hit.x, 0, p.surfaceZ + 40}));
		assert(!FrontContact(p, {hit.x, 0, std::numeric_limits<float>::quiet_NaN()}));
		for (float speed : {70.0f, 300.0f, 700.0f, 1600.0f})
			for (float height : {0.0f, p.surfaceZ - 20, p.surfaceZ + 20})
				for (float rise : {-100.0f, 0.0f, 500.0f}) {
					float gap = p.surfaceZ + 12 - height;
					float low = LiftSpeed(gap, speed, rise, 0);
					float high = LiftSpeed(gap, speed, rise, 1);
					assert(low >= 0 && high >= low && high <= 220 && high <= speed * 0.25f);
					if (gap <= 0 || rise >= 500 || speed <= 70) assert(high == 0);
					++cases;
				}
	}
	assert(LiftSpeed(30, -700, 0, 0.5f) == 0);
	assert(LiftSpeed(30, 700, 0, 0) < LiftSpeed(30, 700, 0, 1));
	float nan = std::numeric_limits<float>::quiet_NaN();
	assert(LiftSpeed(nan, 700, 0, 0) == 0);
	assert(LiftSpeed(30, nan, 0, 0) == 0);
	assert(LiftSpeed(30, 700, nan, 0) == 0);
	printf("PASS %u bonnet impulse bounds: real profiles, contact eligibility, existing clearance/momentum and variation\n", cases);
}

#include "../dynamics/MotorcycleRiderRelease.h"
#include <cassert>
#include <initializer_list>
#include <limits>
#include <cstdio>

static void FlipTests()
{
	using MotorcycleRiderRelease::GroundedFall;
	for (float fps : {30.0f, 60.0f, 144.0f}) {
		for (float rate : {-720.0f, 720.0f}) {
			float dt = 1 / fps;
			bool released = false;
			for (float t = 0; t < 0.5f; t += dt) {
				float up = std::cos(t * rate * 0.0174532925f);
				assert(!GroundedFall(true, false, true, true, up, dt));
				assert(!GroundedFall(true, false, false, false, up, dt));
				if (!released && GroundedFall(true, false, true, false, up, dt)) {
					assert(t < 0.2f);
					released = true;
				}
			}
			assert(released);
			assert(!GroundedFall(true, true, true, false, 1, dt));
			assert(GroundedFall(true, false, true, false, -0.9f, dt));
			assert(!GroundedFall(false, false, true, false, -0.9f, dt));
		}
	}
	assert(!GroundedFall(true, false, true, false, 0.17f, 0.016f));
	assert(!GroundedFall(true, false, true, false, 0, 0.016f));
	assert(!GroundedFall(true, true, true, false, 0.99f, 0.016f));
	puts("PASS ground flips: contact loss, fast forward/backward tumbles, airborne flips, upright landings, inverted landing and steep supported slopes");
}

int main()
{
	FlipTests();
	using MotorcycleRiderRelease::GroundedFall;
	for (float fps : {30.0f, 60.0f, 144.0f}) {
		float dt = 1.0f / fps;
		assert(GroundedFall(true, true, true, false, 0.39f, dt));
		assert(GroundedFall(true, true, true, false, 0.11f, dt));
		assert(!GroundedFall(true, true, true, false, 0.87f, dt));
		assert(!GroundedFall(true, true, true, false, 0.5f, dt));
		assert(GroundedFall(true, false, true, false, -0.9f, dt));
		assert(!GroundedFall(true, true, true, true, -0.9f, dt));
		assert(!GroundedFall(true, true, false, false, 0.39f, dt));
		assert(!GroundedFall(false, true, true, false, 0.39f, dt));
	}
	assert(!GroundedFall(true, true, true, false, std::numeric_limits<float>::quiet_NaN(), 0.016f));
	assert(!GroundedFall(true, true, true, false, -2.0f, 0.016f));
	assert(!GroundedFall(true, true, true, false, 0.39f, 0.2f));
	assert(!GroundedFall(true, true, true, false, 0.39f, 0));
	using MotorcycleRiderRelease::SlowSideFall;
	for (float fps : {20.0f, 30.0f, 60.0f, 144.0f}) {
		for (float side : {-0.895f, 0.895f}) {
			float time = 0, elapsed = 0, dt = 1 / fps;
			bool released = false;
			while (!released && elapsed < 1) {
				released = SlowSideFall(time, true, true, true, false, 0.438f, side, 0.1f, dt);
				elapsed += dt;
				if (elapsed < 0.499f) assert(!released);
			}
			assert(released && elapsed >= 0.499f && elapsed <= 0.501f + dt);
		}
	}
	float time = 0;
	for (int i = 0; i < 1000; ++i) {
		assert(!SlowSideFall(time, true, true, true, false, 0.438f, 0.895f, 8, 0.016f));
		assert(!SlowSideFall(time, true, true, true, false, 0.342f, 0, 0, 0.016f));
		assert(!SlowSideFall(time, true, true, true, false, 0.643f, 0.766f, 0, 0.016f));
		assert(!SlowSideFall(time, true, true, true, true, 0.438f, 0.895f, 0, 0.016f));
	}
	for (int exclusion = 0; exclusion < 10; ++exclusion) {
		time = 0.49f;
		float nan = std::numeric_limits<float>::quiet_NaN();
		assert(!SlowSideFall(time, exclusion != 0, exclusion != 1, exclusion != 2, exclusion == 3,
			exclusion == 4 ? nan : 0.438f, exclusion == 5 ? nan : 0.895f,
			exclusion == 6 ? nan : 0.1f, exclusion == 7 ? nan : exclusion == 8 ? 0
				: exclusion == 9                                               ? 0.2f
																			   : 0.016f));
		assert(time == 0);
		assert(!SlowSideFall(time, true, true, true, false, 0.438f, 0.895f, 0, 0.016f));
	}
	puts("PASS stationary side fall: recorded slope pose, both sides, dwell, banking, climbs, air and eligibility resets");
	puts("PASS motorcycle grounded release: logged attitudes, airborne, unsupported, other vehicles, invalid input, 30/60/144 fps");
}

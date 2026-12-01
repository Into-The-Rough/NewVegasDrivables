#include "../drivables/TankTurretPolicy.h"
#include <cassert>
#include <cstdio>

int main()
{
	using namespace Drivables::TankTurretPolicy;
	for (float maxDegrees : {50.0f, 120.0f})
	for (float fps : {30.0f, 60.0f, 120.0f}) {
		float dt = 1 / fps, rate = 24 * kDeg, limit = maxDegrees * kDeg;
		for (int side : {-1, 1}) {
			float yaw = 0;
			for (int i = 0; i < int(10 * fps); ++i)
				yaw = Traverse(yaw, side * 170 * kDeg, maxDegrees, rate, dt);
			assert(std::fabs(yaw - side * limit) < 1e-6f);
			bool crossedFront = false;
			for (int i = 0; i < int(10 * fps); ++i) {
				float before = yaw;
				yaw = Traverse(yaw, -side * 170 * kDeg, maxDegrees, rate, dt);
				assert(std::fabs(yaw) <= limit + 1e-6f);
				assert(std::fabs(yaw - before) <= rate * dt + 1e-6f);
				if (std::fabs(yaw) < rate * dt) crossedFront = true;
			}
			assert(crossedFront && std::fabs(yaw + side * limit) < 1e-6f);
		}
		for (int current = -179; current <= 179; current += 7)
			for (int target = -179; target <= 179; target += 11) {
				float c = current * kDeg, t = target * kDeg;
				float original = Wrap(Slew(0, Wrap(t - c), rate, dt) + c);
				assert(Traverse(c, t, 180, rate, dt) == original);
			}
	}
	assert(Traverse(0, 3, 0, 1, 1) == 0);
	assert(Traverse(0, 3, 50, 1, 100) == 50 * kDeg);
	assert(Traverse(100 * kDeg, 120 * kDeg, 50, 1, 0) == 50 * kDeg);
	puts("tank traverse: stops, front crossing, reload clamp and unlimited parity passed");
}

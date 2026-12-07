#include "../dynamics/RoadHandling.h"
#include "../dynamics/TravelStopCore.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

int main()
{
	using namespace RoadHandling;
	using namespace DrivingDynamics;
	float up[3] = {0, 0, 1}, left[3] = {0, 1, 0};
	float angular[3] = {1, 2, 0.8f}, balanced[3], arcade[3];
	auto b = Resolve(kHandlingBalanced, 1), a = Resolve(kHandlingArcade, 1);
	auto sim = Resolve(kHandlingSim, 1);
	assert(Damp(b, up, left, up, angular, 1, false, 0.016f, balanced));
	assert(Damp(a, up, left, up, angular, 1, false, 0.016f, arcade));
	assert(arcade[0] == balanced[0] && balanced[0] < angular[0]);
	assert(arcade[1] == balanced[1] && balanced[1] < angular[1]);
	assert(balanced[2] == angular[2] && arcade[2] == angular[2]);
	assert(!Damp(sim, up, left, up, angular, 1, false, 0.016f, balanced));
	assert(!Damp(b, up, left, up, angular, 0, false, 0.016f, balanced));
	assert(!Damp(b, up, left, up, angular, 1, false, 0, balanced));
	float toppled[3] = {1, 0, 0}, tumbling[3] = {5, 0, 0};
	assert(!Damp(b, up, left, toppled, angular, 1, false, 0.016f, balanced));
	assert(!Damp(b, up, left, up, tumbling, 1, false, 0.016f, balanced));
	assert(Damp(b, up, left, up, angular, 1, true, 0.016f, balanced));
	assert(balanced[0] == angular[0] && balanced[2] == angular[2]);
	assert(balanced[1] > 0 && balanced[1] < angular[1]);
	float gentle[3] = {0.1f, 0.1f, 2};
	assert(!Damp(b, up, left, up, gentle, 1, false, 0.016f, balanced));
	assert(Damping(b, 0.28f) > 0.84f && Damping(a, 0.28f) == Damping(b, 0.28f));
	assert(Damping(b, 0.95f) == 0.95f && Damping(sim, 0.28f) == 0.28f);
	for (float z : {-1.0f, 0.0f, 0.89f, 0.90f}) {
		auto steep = Resolve(kHandlingBalanced, z);
		assert(Damping(steep, 0.28f) == 0.28f);
		assert(StopApproach(steep, -120, 10) == -120);
		assert(!Damp(steep, up, left, up, angular, 1, false, 0.016f, balanced));
	}
	for (int fps : {30, 60, 144}) {
		float dt = 1.0f / fps, rate = 2, angle = 0;
		for (int frame = 0; frame < fps; ++frame) {
			float spin[3] = {0, rate, 0};
			if (Damp(b, up, left, up, spin, 1, false, dt, balanced)) rate = balanced[1];
			angle += rate * dt;
		}
		assert(angle < 0.70f && rate < 0.37f);
		std::printf("%d fps: isolated 2 rad/s bump adds %.1f degrees in one second\n", fps, angle * 57.29578f);
		//prediction can request far more lift than recovery alone; cap their sum
		float requested = TravelStopCore::RecoveringApproach(-2, dt, 10) - 2 / dt;
		assert(StopApproach(b, requested, 10) >= -3.00001f);
		assert(StopApproach(a, requested, 10) >= -1.50001f);
		assert(StopApproach(sim, requested, 10) == requested);
		assert(StopApproach(b, 20, 10) == 20);
		float impulse = 0;
		assert(TravelStopCore::Step(30, StopApproach(b, 0, 10), 0.01f, impulse) == 3000);
	}
	//a banked road preserves yaw about its own normal, not world z
	float c = std::cos(0.2f), s = std::sin(0.2f);
	float bankUp[3] = {0, -s, c}, bankLeft[3] = {0, c, s};
	float bankAngular[3] = {angular[0], c * angular[1] - s * angular[2], s * angular[1] + c * angular[2]};
	assert(Damp(b, up, left, up, angular, 1, false, 0.016f, balanced));
	assert(Damp(b, bankUp, bankLeft, bankUp, bankAngular, 1, false, 0.016f, arcade));
	assert(std::fabs(arcade[0] - balanced[0]) < 0.00001f);
	assert(std::fabs(arcade[1] - (c * balanced[1] - s * balanced[2])) < 0.00001f);
	assert(std::fabs(arcade[2] - (s * balanced[1] + c * balanced[2])) < 0.00001f);
	float compression[4] = {-1.2f, 0, -38.7f, 0};
	float travel[4] = {10, 10, 7.5f, 7.5f}, supports[4] = {1, 0, 1, 0};
	assert(NearbySupport(true, compression, travel, supports) == 1);
	assert(NearbySupport(false, compression, travel, supports) == 0);
	float motoUp[3] = {0, 0, 1}, motoLeft[3] = {0, 1, 0};
	for (int fps : {30, 60, 144}) {
		float rate = 2.02f, pitch = -0.40f, dt = 1.0f / fps;
		for (int frame = 0; frame < fps / 4; ++frame) {
			float bodyUp[3] = {-std::sin(pitch), 0, std::cos(pitch)}, spin[3] = {0, rate, 0};
			assert(Damp(Resolve(kHandlingBalanced, 1, true), motoUp, motoLeft, bodyUp, spin,
				NearbySupport(true, compression, travel, supports), true, dt, balanced));
			rate = balanced[1];
			pitch -= rate * dt;
		}
		assert(pitch > -0.65f && rate < 0.55f);
		std::printf("%d fps: isolated single-tyre pitch kick, %.1f degrees, %.2f rad/s after 0.25s\n", fps, pitch * 57.29578f, rate);
	}
	assert(Damping(Resolve(kHandlingBalanced, 1, true), 0.65f) > 0.84f);
	assert(Resolve(kHandlingBalanced, 0.9f, true).blend > 0.8f);
	assert(Resolve(kHandlingSim, 1, true).blend == 0);
	angular[0] = std::numeric_limits<float>::quiet_NaN();
	assert(!Damp(b, up, left, up, angular, 1, false, 0.016f, balanced));
	std::puts("PASS: preset ordering, terrain frame, yaw, motorcycle roll, free motion, hard contacts and Sim parity");
}

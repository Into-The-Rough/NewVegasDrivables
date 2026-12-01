#include "dynamics/MotorcycleRoadRecovery.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main()
{
	using namespace MotorcycleRoadRecovery;
	float up[3] = {0, 0, 1}, left[3] = {0, 1, 0};
	for (int fps : {30, 60, 144}) {
		float angle[2] = {};
		int index = 0;
		for (auto preset : {DrivingDynamics::kHandlingBalanced, DrivingDynamics::kHandlingArcade}) {
			State state;
			float dt = 1.f / fps;
			for (int f = 0; f < fps / 4; ++f) Advance(state, true, true, up, preset, dt);
			float angular[3] = {1, -2.65f, .7f}, result[3];
			for (int f = 0; f < fps / 2; ++f) {
				Advance(state, true, false, nullptr, preset, dt);
				if (Correct(state, preset, up, left, angular, dt, result)) {
					assert(result[2] == angular[2]);
					assert(SupportFrameCore::Dot(result, result) <= SupportFrameCore::Dot(angular, angular));
					for (int i = 0; i < 3; ++i) angular[i] = result[i];
				}
				angle[index] += std::fabs(angular[1]) * dt;
			}
			assert(state.remaining == 0 && std::fabs(angular[1]) < .55f);
			assert(angle[index] < .5f);
			++index;
		}
		assert(angle[1] < angle[0]);
		std::printf("%d fps: half-second pitch travel balanced %.3f arcade %.3f rad (unassisted 1.325)\n", fps, angle[0], angle[1]);
	}
	for (int fps : {30, 60, 144}) {
		float dt = 1.f / fps;
		for (auto preset : {DrivingDynamics::kHandlingBalanced, DrivingDynamics::kHandlingArcade}) {
			State state;
			for (int frame = 0; frame < fps / 2; ++frame)
				Advance(state, true, frame % 3 != 0, up, preset, dt);
			assert(state.remaining > 0);
			float pitch = 0, rate = -6.02f;
			for (int frame = 0; frame < fps / 2; ++frame) {
				Advance(state, true, false, nullptr, preset, dt);
				float bodyUp[3] = {-std::sin(pitch), 0, std::cos(pitch)};
				float angular[3] = {0, rate, .4f}, result[3];
				if (Correct(state, preset, bodyUp, left, angular, dt, result)) {
					assert(result[2] == .4f && std::fabs(result[1]) <= std::fabs(rate));
					rate = result[1];
				}
				pitch += rate * dt;
			}
			assert(std::fabs(pitch) < .75f && std::fabs(rate) < .6f);
			std::printf("sharp kick %d fps preset %u: %.3f rad, %.3f rad/s\n", fps, preset, pitch, rate);
		}
		State state;
		for (int f = 0; f < fps / 4; ++f) Advance(state, true, true, up, DrivingDynamics::kHandlingBalanced, dt);
		float tipped[3] = {.6f, 0, .8f}, angular[3] = {0, 6.02f, 0}, result[3];
		assert(!Correct(state, DrivingDynamics::kHandlingBalanced, tipped, left, angular, dt, result));
		assert(!state.catching);
		angular[1] = 9;
		assert(!Correct(state, DrivingDynamics::kHandlingBalanced, up, left, angular, dt, result));
	}
	for (float speed : {-5.f, -1.f, 0.f, .2f, 5.f})
		for (float allowed : {-2.f, 0.f, 1.f, 8.f})
			for (float change : {-10.f, -1.f, -.01f, 0.f, 3.f}) {
				float scale = ContactScale(1, speed, allowed, change);
				float floor = allowed > 0 ? -allowed : 0;
				if (speed < floor) floor = speed;
				assert(scale >= 0 && scale <= 1);
				assert(speed + change * scale >= floor - .00001f);
			}
	State state;
	assert(!Advance(state, true, true, up, DrivingDynamics::kHandlingBalanced, .016f));
	assert(!Advance(state, true, false, nullptr, DrivingDynamics::kHandlingBalanced, .016f));
	std::puts("PASS: no one-frame arming; contact correction never worsens the nonpenetration bound");
}

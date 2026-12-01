#include "../dynamics/HoverBikeHandling.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace HoverBikeHandling;

static float Accelerate(float hz, float seconds, float ratio = 1)
{
	float speed = 0;
	for (int frame = 0; frame < int(hz * seconds); ++frame)
		speed = AdvanceSpeed(speed, 24 * ratio, 7.5f, ratio, 1 / hz);
	return speed;
}

int main()
{
	assert(Acceleration(0, 7.5f) == 13 && Acceleration(10, 7.5f) == 13);
	assert(Acceleration(24, 7.5f) == 7.5f && Acceleration(40, 7.5f) == 7.5f);
	assert(Acceleration(18, 15) == 15);
	assert(Acceleration(0, 0) == 0 && Acceleration(0, -1) == 0);
	for (float hz : {30.f, 60.f, 75.f, 144.f}) {
		float speed = Accelerate(hz, 1);
		assert(speed >= 12 && speed < 13.01f);
		assert(std::fabs(speed - Accelerate(60, 1)) < .0001f);
		for (float ratio : {1.f, 1.2105263f, 1.5f}) {
			float advanced = Accelerate(hz, 2, ratio);
			assert(std::fabs(advanced - Accelerate(60, 2, ratio)) < .0002f);
			assert(advanced <= 24 * ratio);
			float stopped = advanced;
			for (int frame = 0; frame < int(hz * 3); ++frame)
				stopped = AdvanceSpeed(stopped, 0, 15, 1, 1 / hz);
			assert(stopped == 0);
		}
		std::printf("PASS %.0f Hz 1-second recovery %.6f m/s\n", hz, speed);
	}
	for (float speed : {0.f, 9.8f, 10.f, 12.f, 23.9f, 24.f, 35.f}) {
		for (float dt : {.006f, .05f, .15f, .8f}) {
			float whole = speed + SpeedGain(speed, 7.5f, 1.2f, dt);
			float split = speed;
			for (int i = 0; i < 20; ++i) split += SpeedGain(split, 7.5f, 1.2f, dt / 20);
			assert(std::fabs(whole - split) < .0001f);
			assert(std::fabs(StepAcceleration(speed, 7.5f, 1.2f, dt) * dt - (whole - speed)) < .00001f);
		}
	}
	assert(AdvanceSpeed(11.9f, 12, 7.5f, 1, 1) == 12);
	assert(AdvanceSpeed(-11.9f, -12, 7.5f, 1, 1) == -12);
	assert(AdvanceSpeed(1, -5, 7.5f, 1, .1f) == .25f);
	assert(AdvanceSpeed(0, 24, 0, 1, .1f) == 0);
	assert(SpeedGain(0, 7.5f, 1, 0) == 0);
	assert(StepAcceleration(0, 7.5f, 1, std::numeric_limits<float>::quiet_NaN()) == 0);
	assert(SpeedGain(std::numeric_limits<float>::infinity(), 7.5f, 1, .1f) == 0);
	assert(BoostGain(9) == 2.5f && BoostGain(0) == 1);
	puts("PASS acceleration taper, profile rate, boost once, exact split-step prediction, target caps, braking and invalid inputs");
}

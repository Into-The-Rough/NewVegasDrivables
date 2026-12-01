#include "../drivables/LivingMount.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main()
{
	const float cycle = LivingMount::kSprintHoofCycleSeconds;
	const float shift = cycle * 0.875f;
	const float expected[4] = { cycle - shift + 0.00001f, cycle - shift + 0.066667f,
		cycle - shift + 0.266667f, cycle - shift + 0.366667f };
	for (unsigned hz : { 30u, 60u, 144u }) {
		for (float rate : { 0.7f, 1.0f, 1.8f }) {
			LivingMount::FastHoofState state;
			double time = 0, duration = cycle * 10.0 / rate;
			unsigned events = 0;
			while (time < duration - 0.0000001) {
				float dt = (float)std::fmin(1.0 / hz, duration - time);
				unsigned count = LivingMount::StepFastHooves(state, LivingMount::kFastBackwardGroup,
					rate, true, dt, shift);
				time += dt;
				while (count--) {
					double due = ((events / 4) * cycle + expected[events % 4]) / rate;
					assert(time + 0.0001 >= due && time - due < 1.0 / hz + 0.0001);
					++events;
				}
			}
			assert(events == 40);
		}
	}
	std::puts("hoof phase: shifted contacts retain cadence and non-unit timing at 30/60/144 Hz");
}

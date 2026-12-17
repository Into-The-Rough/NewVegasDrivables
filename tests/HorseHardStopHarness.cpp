#include "drivables/HorseHardStop.h"
#include <cassert>
#include <initializer_list>

int main()
{
	for (float hz : {30.f, 60.f, 144.f}) {
		const float dt = 1.f / hz;
		HorseHardStop::State stop;
		for (unsigned i = 0; i < hz * .19f; ++i)
			assert(!stop.Step(true, 410, 400, .45f, 0, dt));
		assert(!stop.Step(true, 390, 400, 0, 0, dt) && !stop.pose);
		assert(!stop.Step(true, 380, 400, 1, 0, dt));
		stop.Step(true, 700, 400, 0, 0, dt);
		assert(!stop.Step(true, 410, 400, .45f, 0, dt));
		for (unsigned i = 0; i < hz * .3f; ++i)
			assert(stop.Step(true, 380, 400, 1, -.8f, dt));
		assert(stop.pose > .94f);
		for (unsigned i = 0; i < hz * 1.6f; ++i)
			assert(stop.Step(true, 0, 400, 1, -.8f, dt));
		assert(stop.pose == 0);
		assert(!stop.Step(true, 0, 400, 1, 0, dt));
		assert(!stop.Step(true, -20, 400, 1, 0, dt));
		stop.Step(true, 400, 400, 0, 0, dt);
		assert(stop.Step(true, 650, 400, 1, 0, dt));
		assert(!stop.Step(false, 640, 400, 1, 0, dt) && !stop.pose);
	}
}

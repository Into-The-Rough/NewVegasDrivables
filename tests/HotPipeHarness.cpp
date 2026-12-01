#include "dynamics/HotPipePolicy.h"
#include <cassert>
#include <cstdio>

using namespace Drivables::HotPipePolicy;

static float Run(float heat, float demand, float speed, float seconds)
{
	for (float t = 0; t < seconds; t += 1.0f / 60) heat = Step(heat, demand, 25.0f, speed, 1.0f / 60);
	return heat;
}

int main()
{
	assert(Demand(false, 1, 1) == 0);
	assert(Demand(true, 0, 0) > 0 && Demand(true, 0, 0) < 0.1f);
	assert(Demand(true, 1, 1) > 0.99f);
	assert(Demand(true, 1, 1) > Demand(true, 0.3f, 1) && Demand(true, 0.3f, 1) > Demand(true, 0.3f, 0.3f));
	float idle = Run(0, Demand(true, 0, 0), 0, 600);
	assert(idle < kGlowStart);
	float hard = Run(0, Demand(true, 1, 1), 15, 40);
	assert(hard > kGlowStart && hard <= kHeatCap);
	float stillCool = Run(hard, 0, 0, 60), movingCool = Run(hard, 0, 20, 60);
	assert(movingCool < stillCool && stillCool < hard);
	assert(Run(hard, 0, 0, 400) < kTickStart);
	float rgb[3];
	Colour(0.1f, 0, rgb);
	assert(rgb[0] == 0 && rgb[1] == 0);
	Colour(1.0f, 0, rgb);
	assert(rgb[0] > 0.7f && rgb[1] < rgb[0] * 0.3f && rgb[2] == 0);
	Colour(0.5f, 0, rgb);
	float mid = rgb[0];
	Colour(0.8f, 0, rgb);
	assert(rgb[0] > mid);
	assert(Ticking(0.5f, false) && !Ticking(0.5f, true) && !Ticking(0.05f, false));
	assert(TickInterval(1.0f, 0.5f) < TickInterval(0.5f, 0.5f) && TickInterval(0.5f, 0.5f) < TickInterval(0.12f, 0.5f));
	assert(TickInterval(0.6f, 0) < TickInterval(0.6f, 1));
	assert(TickVolume(1) > TickVolume(0.2f) && TickVolume(0) > 0);
	printf("PASS hot pipe policy: idle %.2f hard %.2f cooled still %.2f moving %.2f\n", idle, hard, stillCool, movingCool);
	return 0;
}

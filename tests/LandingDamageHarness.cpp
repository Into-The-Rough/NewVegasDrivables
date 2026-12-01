#include "../dynamics/DynamicsCore.h"
#include "../drivables/Config.h"

#include <cstdio>

using namespace DrivingDynamics;
using namespace Drivables;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	float timer = 0;
	float peak = 0;
	for (int ramp = 0; ramp < 20; ramp++) {
		timer = AdvanceContinuousFallTimer(timer, 3.0f, true, 0.15f);
		for (int frame = 0; frame < 45; frame++) {
			timer = AdvanceContinuousFallTimer(timer,
				-6.0f, true, 1.0f / 60.0f);
			if (timer > peak) peak = timer;
		}
		timer = AdvanceContinuousFallTimer(timer, -6.0f, false, 0.10f);
	}
	Check(timer == 0 && peak < 0.76f,
		"repeated ordinary ramps cannot accumulate fatal fall time");

	float longFall = 0;
	for (int frame = 0; frame < 220; frame++)
		longFall = AdvanceContinuousFallTimer(longFall,
			-12.0f, true, 1.0f / 60.0f);
	Check(longFall > 3.5f,
		"one uninterrupted long fall still reaches the fatal threshold");

	Config road;
	Config hopper;
	hopper.hopper = 1;
	Check(AllowsFatalFallDamage(road),
		"ordinary vehicles retain genuine long-fall damage");
	Check(!AllowsFatalFallDamage(hopper),
		"hopper and pogo landings cannot invoke the fatal fall sentinel");

	std::printf("landing damage %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}

#include "../dynamics/FormationFollow.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main()
{
	using namespace FormationFollow;
	constexpr float frame = 0.1f;
	Tuning tuning;
	Feelers clear;
	Target moving = { 0, 0, 0, 350, true };
	State settled;
	Command paced = Step(settled, 0, 0, 0, 5, 5, moving, clear, tuning, frame);
	assert(paced.throttle == 0 && paced.brake == 0);

	Target far = { 0, 1400, 0, 350, true };
	State catching;
	Command catchup = Step(catching, 0, 0, 0, 5, 9, far, clear, tuning, frame);
	assert(catchup.throttle > 0.9f && std::fabs(catchup.steer) < 0.01f);

	Target stopped = { 0, 20, 0, 0, true };
	State arriving;
	Command stop = Step(arriving, 0, 0, 0, 5, 0.55f, stopped, clear, tuning, frame);
	assert(stop.throttle == 0 && stop.brake > 0.9f);

	Feelers blocked = { 0.1f, 0.1f, 0.1f, true };
	State avoiding;
	Command avoid = Step(avoiding, 0, 0, 0, 0, 9, far, blocked, tuning, frame);
	assert(avoid.brake == tuning.avoidBrake && avoid.throttle == tuning.throttleFloor);

	State wedged;
	for (int recovery = 0; recovery < 8; recovery++) {
		for (int i = 0; i < 24 && wedged.phase == kFollowing; i++)
			Step(wedged, 0, 0, 0, 0, 9, far, clear, tuning, frame);
		assert(wedged.phase == kReversing);
		Command reverse = Step(wedged, 0, 0, 0, 0, 9, far, clear, tuning, frame);
		assert(reverse.reverse > 0 && std::fabs(reverse.steer) >= 0.15f);
		while (wedged.phase == kReversing)
			Step(wedged, 0, 0, 0, 0, 9, far, clear, tuning, frame);
	}
	assert(wedged.recoveries == 8 && wedged.phase == kFollowing);

	State mounting;
	for (int i = 0; i < 150; ++i) {
		Command held = Step(mounting, 0, 0, 0, 0, 9, far, clear, tuning, frame, true);
		assert(held.throttle == 0 && held.reverse == 0);
		assert(mounting.phase == kFollowing && mounting.recoveries == 0);
	}
	Command released = Step(mounting, 0, 0, 0, 0, 9, far, clear, tuning, frame);
	assert(released.throttle > 0 && released.reverse == 0);
	assert(mounting.phase == kFollowing && mounting.stuckTime < tuning.stuckTime);
	wedged.phase = kReversing;
	Step(wedged, 0, 0, 0, 0, 9, far, clear, tuning, frame, true);
	assert(wedged.phase == kFollowing && wedged.recoveries == 0 && wedged.reverseTime == 0);

	Target missing;
	State blind;
	Command hold = Step(blind, 0, 0, 0, 4, 9, missing, clear, tuning, frame);
	assert(hold.brake == 1 && hold.throttle == 0);
	std::puts("PASS formation following, persistent recovery and mounted action holds");
}

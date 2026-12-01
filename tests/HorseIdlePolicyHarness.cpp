#include "../drivables/HorseIdlePolicy.h"

#include <cassert>
#include <cmath>

int main()
{
	using namespace HorseIdlePolicy;
	for (std::uint32_t cycle = 0; cycle < 128; ++cycle) {
		float first = Delay(0x12003456, cycle, true);
		float later = Delay(0x12003456, cycle, false);
		assert(first >= 2.0f && first <= 5.0f);
		assert(later >= 5.0f && later <= 12.0f);
	}

	bool seen[kClipCount] = {};
	std::uint8_t previous = kNoClip;
	for (std::uint32_t cycle = 0; cycle < 512; ++cycle) {
		std::uint8_t selected = Select(0x12003456, cycle, previous);
		assert(selected < kClipCount);
		assert(selected != previous);
		seen[selected] = true;
		previous = selected;
	}
	for (bool value : seen) assert(value);

	assert(!HasMovementIntent(0));
	assert(HasMovementIntent(1));
	assert(HasMovementIntent(0x20));
	assert(!HasMovementIntent(0x100));
	assert(HasMovementIntent(0x1000));

	assert(!TransformMoved(1, 2, 3, 0, 1.1f, 2, 3, 0.001f));
	assert(TransformMoved(1, 2, 3, 0, 1.3f, 2, 3, 0));
	assert(!TransformMoved(1, 2, 3, 6.282f, 1, 2, 3, 0.001f));
	assert(TransformMoved(1, 2, 3, 0, 1, 2, 3, 0.01f));
	assert(TransformMoved(1, 2, 3, 0, NAN, 2, 3, 0));
	return 0;
}

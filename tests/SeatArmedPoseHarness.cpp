#include "drivables/SeatArmedPose.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Drivables::SeatArmedPose;

static void Parts()
{
	assert(!strcmp(Name(Part::Seat), "Seat") && !strcmp(Name(Part::Arms), "Arms"));
}

static void Wanting()
{
	for (bool gun : {false, true}) {
		//nothing is laid on a body its seat does not show
		Wanted hidden = Want(false, gun);
		assert(!hidden.seat && !hidden.arms);
		//a shown body is always held seated, its arms while the gun is away
		Wanted shown = Want(true, gun);
		assert(shown.seat && shown.arms == !gun);
	}
}

static void Constants()
{
	static_assert(kSeatPriority > 95 && kSeatPriority <= 127, "above every weapon clip, inside a signed char");
	static_assert(kEaseIn > 0 && kEaseOut > 0 && kReleaseEase > 0 && kPhaseSlack > 0, "every gun switch blends");
}

int main()
{
	Parts();
	Wanting();
	Constants();
	std::puts("seat part rules: parts, wanted parts, constants passed");
	return 0;
}

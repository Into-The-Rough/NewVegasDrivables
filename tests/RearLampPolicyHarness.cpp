#include "../drivables/RearLampPolicy.h"

#include <cstdio>

using namespace Drivables::RearLampPolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	Check(Select(0, 0, 1, true) == kOff, "forward idle leaves both lamps off");
	Check(Select(1, 0, 1, true) == kBrake, "service brake lights the red lamps");
	Check(Select(0, -1, 1, true) == kBrake,
		"reverse request while moving forward lights the brake lamps");
	Check(Select(0, -1, -1, true) == kReverse,
		"selected reverse lights only the reverse lamps");
	Check(Select(1, -1, -1, true) == (kBrake | kReverse),
		"braking in reverse lights both lamp sets");
	Check(Select(0, 1, -1, true) == (kBrake | kReverse),
		"forward request while still in reverse lights both sets");
	Check(Select(0, 0, -1, false) == kOff,
		"engine off extinguishes the reverse lamps");
	return failures ? 1 : 0;
}

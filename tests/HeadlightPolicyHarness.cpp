#include "../drivables/HeadlightPolicy.h"

#include <cstdio>
#include <limits>

using namespace Drivables::HeadlightPolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.001f)
{
	float delta = a - b;
	return (delta < 0 ? -delta : delta) <= tolerance;
}

int main()
{
	Check(!AllBroken(0, true) && AllBroken(1, true) && AllBroken(3, true),
		"a single lamp shuts off and cannot restart after its own damage bit is set");
	Check(!AllBroken(2, true), "an unused right-lamp damage bit cannot disable the single lamp");
	Check(!AllBroken(1, false) && !AllBroken(2, false) && AllBroken(3, false),
		"a car retains light until both lamps are broken");
	Check(IsDark(true, 12, 6.5f, 18), "interiors request headlights");
	Check(IsDark(false, 3, 6.5f, 18), "night requests headlights");
	Check(!IsDark(false, 12, 6.5f, 18), "daylight leaves headlights off");
	Check(!IsDark(false, 6.5f, 6.5f, 18), "sunrise end switches headlights off");
	Check(IsDark(false, 18, 6.5f, 18), "sunset begin switches headlights on");
	Check(IsDark(false, 27, 6.5f, 18), "hours wrap past midnight");
	Check(!IsDark(false, -12, 6.5f, 18), "negative hours wrap into daylight");
	Check(!IsDark(false, 12, -1, 30), "invalid climate boundaries use fallbacks");
	Check(!IsDark(false, std::numeric_limits<float>::infinity(), 6.5f, 18),
		"invalid time becomes midday");
	Check(Near(MountForward(120), 140), "headlight sits ahead of the bumper");
	Check(Near(MountForward(0), 120), "invalid front distance uses the fleet fallback");
	Check(Near(MountHeight(42), 67), "normal car headlight height follows cg");
	Check(Near(MountHeight(8), 55), "low vehicle headlight height is clamped");
	Check(Near(MountHeight(82), 95), "truck headlight height is clamped");
	Check(Near(BeamSwing(0), 0), "straight wheels throw the beam straight");
	Check(BeamSwing(20) > 0.1f && BeamSwing(20) < 0.13f,
		"the beam follows a third of the steering angle");
	Check(Near(BeamSwing(90), 0.24f), "full lock swing is clamped");
	Check(Near(BeamSwing(-90), -0.24f), "full lock swing clamps both ways");
	Check(Near(BeamSwing(std::numeric_limits<float>::quiet_NaN()), 0),
		"invalid steering throws the beam straight");
	Check(Near(BeamDistance(0.5f), 250), "the pool sits short of the obstacle");
	Check(Near(BeamDistance(-1), 530), "an open road takes the full throw");
	Check(Near(BeamDistance(0.05f), 120), "a close wall cannot pull the pool under the bumper");
	{
		const float six[] = {900, -1, 100, 400, 2500, 100, 1600};
		Check(NpcCasts(six, 7, 2) && NpcCasts(six, 7, 5) && NpcCasts(six, 7, 3) && NpcCasts(six, 7, 0),
			"the four nearest lit npc rides cast light");
		Check(!NpcCasts(six, 7, 6) && !NpcCasts(six, 7, 4), "lit npc rides beyond the nearest four only glow");
		Check(!NpcCasts(six, 7, 1), "an unlit npc ride casts nothing");
		Check(!NpcCasts(six, 7, 9), "a slot outside the list casts nothing");
		const float tied[] = {50, 50, 50, 50, 50};
		Check(NpcCasts(tied, 5, 3) && !NpcCasts(tied, 5, 4), "equal distances go to the lower slots");
	}
	return failures ? 1 : 0;
}

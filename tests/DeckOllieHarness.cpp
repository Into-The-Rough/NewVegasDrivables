#include "../dynamics/DeckOllie.h"
#include <cstdio>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckOllie;

static Pop Hold(State& s, float seconds, bool grounded = true)
{
	Pop pop;
	for (float t = 0; t < seconds; t += 1.0f / 60.0f) pop = Step(s, true, grounded, false, 1.0f / 60.0f);
	return pop;
}

int main()
{
	{
		State s;
		Pop pop = Step(s, false, true, false, 1.0f / 60.0f);
		Check(!pop.fire && !Winding(s), "an idle key does nothing");
		pop = Step(s, true, true, false, 1.0f / 60.0f);
		Check(!pop.fire && Winding(s), "the held key winds up without popping");
		pop = Step(s, false, true, false, 1.0f / 60.0f);
		Check(pop.fire && pop.scale > kTapPop - 0.001f && pop.scale < kTapPop + 0.05f && !pop.flip, "a tap pops low on the release");
		Check(!Winding(s) && s.charge == 0, "the pop spends the wind-up");
		pop = Step(s, false, true, false, 1.0f / 60.0f);
		Check(!pop.fire, "one release is one pop");
	}
	{
		State s;
		Hold(s, kChargeSeconds * 0.5f);
		Pop half = Step(s, false, true, false, 1.0f / 60.0f);
		Hold(s, 3.0f);
		Pop full = Step(s, false, true, true, 1.0f / 60.0f);
		Check(half.fire && half.scale > kTapPop + 0.2f && half.scale < kFullPop - 0.2f, "half a wind-up pops between the two");
		Check(full.fire && full.scale == kFullPop, "a long hold tops out at the full pop");
		Check(full.flip, "forward held at the release flips the board");
	}
	{
		State s;
		Hold(s, 0.3f);
		Pop pop = Step(s, true, false, false, 1.0f / 60.0f);
		Check(!pop.fire && !Winding(s), "losing the ground drops the wind-up");
		pop = Step(s, false, false, false, 1.0f / 60.0f);
		Check(!pop.fire, "a release in the air pops nothing");
		pop = Step(s, true, true, false, -1.0f);
		Check(!pop.fire && s.charge == 0 && Winding(s), "a bad frame time adds no charge");
	}
	Check(Scale(-1.0f) == kTapPop && Scale(5.0f) == kFullPop, "the scale stays between the tap and the full pop");
	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	std::puts("deck ollie passed");
	return 0;
}

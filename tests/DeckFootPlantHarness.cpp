#include "../dynamics/DeckFootPlant.h"
#include <cstdio>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckFootPlant;

int main()
{
	Check(Shift(0, 0) == 0, "a foot on the deck stays");
	Check(Shift(0.85f, 3.0f) == -0.85f && Shift(-1.1f, -3.0f) == 1.1f, "the ride stance's high and low foot both meet the deck");
	Check(Shift(kHold, 0) == -kHold && Shift(-kSunkHold, 0) == kSunkHold, "a foot within the hold is brought all the way");
	Check(Shift(kLoose, 0) == 0 && Shift(30.0f, 0) == 0, "a foot lifted on purpose keeps its clip");
	Check(Shift(-kSunkLoose, 0) == 0 && Shift(-14.0f, 0) == 0, "a foot stepping to the ground keeps its clip");
	Check(Shift(1.0f, kBeside) == 0 && Shift(1.0f, -17.0f) == 0, "a foot beside the board keeps its clip");
	Check(Shift(1.0f, kOnDeck) == -1.0f, "a foot at the deck's edge is still held");
	//no jump anywhere a foot can travel
	float most = 0;
	for (float across = -20.0f; across <= 20.0f; across += 0.5f) {
		float last = Shift(-15.0f, across);
		for (float excess = -15.0f; excess <= 40.0f; excess += 0.05f) {
			float next = Shift(excess, across);
			if (std::fabs(next - last) > most) most = std::fabs(next - last);
			last = next;
		}
	}
	Check(most < 0.2f, "the shift is continuous in height");
	most = 0;
	for (float excess = -8.0f; excess <= 8.0f; excess += 0.5f) {
		float last = Shift(excess, -20.0f);
		for (float across = -20.0f; across <= 20.0f; across += 0.05f) {
			float next = Shift(excess, across);
			if (std::fabs(next - last) > most) most = std::fabs(next - last);
			last = next;
		}
	}
	Check(most < 0.2f, "and across the deck");
	Check(Weight(NAN, 0) == 0 && Weight(0, NAN) == 0, "a bad pose plants nothing");
	Check(kHold >= 3.0f && kSunkHold >= 3.0f, "the hold covers the give of a steadied rider's tilt");
	std::printf("%d failures\n", s_failures);
	return s_failures ? 1 : 0;
}

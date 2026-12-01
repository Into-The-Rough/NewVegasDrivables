#include "../dynamics/TyrePatch.h"

#include <cstdio>

using namespace TyrePatch;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tol = 0.001f)
{
	float d = a - b;
	return (d < 0 ? -d : d) <= tol;
}

int main()
{
	{
		float o[kMaxSamples];
		Check(Offsets(0, 3, o) == 1 && Near(o[0], 0), "zero patch collapses to one centre sample");
		Check(Offsets(9.0f, 1, o) == 1 && Near(o[0], 0), "one sample is the centre");
		int n = Offsets(9.0f, 3, o);
		Check(n == 3 && Near(o[0], 0) && Near(o[1], 9.0f) && Near(o[2], -9.0f),
			"three samples straddle the centre at the half length");
		n = Offsets(10.0f, 5, o);
		Check(n == 5 && Near(o[1], 5.0f) && Near(o[2], -5.0f) && Near(o[3], 10.0f) && Near(o[4], -10.0f),
			"five samples are evenly spaced pairs");
		Check(Offsets(9.0f, 99, o) == kMaxSamples, "sample count is clamped");
	}

	Check(Near(HalfLength(27.0f, 0.35f), 9.45f), "patch scales with wheel radius");
	Check(Near(HalfLength(0, 0.35f), 0), "a zero radius has no patch");
	Check(Near(HalfLength(27.0f, 0), 0), "a zero fraction has no patch");

	{
		float h[3] = { 100.0f, 100.0f, 100.0f };
		bool k[3] = { true, true, true };
		Check(Near(Envelope(h, k, 3, -999.0f), 100.0f), "flat ground reads flat");
	}
	{
		//the centre ray drops into a crack the outer rays straddle
		float h[3] = { 60.0f, 100.0f, 100.0f };
		bool k[3] = { true, true, true };
		Check(Near(Envelope(h, k, 3, -999.0f), 100.0f), "narrow crack is bridged");
	}
	{
		//every sample is inside a wide hole, so the wheel goes in
		float h[3] = { 60.0f, 61.0f, 59.0f };
		bool k[3] = { true, true, true };
		Check(Near(Envelope(h, k, 3, -999.0f), 61.0f), "wide hole is entered");
	}
	{
		//a step met leading edge first, before the centre reaches it
		float h[3] = { 100.0f, 118.0f, 100.0f };
		bool k[3] = { true, true, true };
		Check(Near(Envelope(h, k, 3, -999.0f), 118.0f), "a step is seen by the leading edge first");
	}
	{
		float h[3] = { 0, 0, 0 };
		bool k[3] = { false, false, false };
		Check(Near(Envelope(h, k, 3, 77.0f), 77.0f), "a total miss keeps the fallback");
	}
	{
		float h[3] = { 0, 90.0f, 0 };
		bool k[3] = { false, true, false };
		bool any = false;
		int best = -1;
		Check(Near(Envelope(h, k, 3, 77.0f, &any, &best), 90.0f) && any && best == 1,
			"a partial miss reports the highest contact sample");
	}
	{
		float h[3] = { 90.0f, 88.0f, 87.0f };
		bool k[3] = { false, false, false };
		int best = 9;
		Check(Near(Envelope(h, k, 3, 77.0f, nullptr, &best), 77.0f) && best == -1,
			"a total miss reports no contact sample");
	}
	{
		//one ray is the old behaviour exactly, so the change is opt-in by patch size
		float h[1] = { 42.0f };
		bool k[1] = { true };
		Check(Near(Envelope(h, k, 1, -999.0f), 42.0f), "single sample matches the point probe");
	}

	Check(Near(StepMagnitude(105.0f, 100.0f), 5.0f), "step magnitude is unsigned, rising");
	Check(Near(StepMagnitude(95.0f, 100.0f), 5.0f), "step magnitude is unsigned, falling");
	Check(Near(HigherEdgeDirection(112.0f, true, 100.0f, true, 0.05f), 1.0f)
		&& Near(HigherEdgeDirection(100.0f, true, 112.0f, true, 0.05f), -1.0f),
		"higher patch edge selects rising and trailing terrain");
	Check(Near(HigherEdgeDirection(100.0f, true, 100.02f, true, 0.05f), 0)
		&& Near(HigherEdgeDirection(0, false, 0, false, 0.05f), 0),
		"flat and missing patch edges defer to travel direction");

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}

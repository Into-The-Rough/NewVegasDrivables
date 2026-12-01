#include "../drivables/RaceFlybyPolicy.h"

#include <cstdio>

using namespace Drivables::RaceFlyby;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static float Distance(const Vec& a, const Vec& b)
{
	return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

int main()
{
	//facing +y, a two-wide grid, the player third
	Vec grid[] = { { 0, 400, 0 }, { 150, 250, 0 }, { 0, 0, 10 }, { 150, -150, 0 } };
	Vec forward = { 0, 1, 0 };
	Shot first = Evaluate(grid, 4, 2, forward, 1, 0);
	Check(!first.done && first.weight == 1, "the shot cuts straight in");
	Check(first.position.y > 400 + kLeadIn - 1, "it opens ahead of the front car");
	Check(first.position.x > 150 + kSideClearance - 1, "it stays clear of the outside of the grid");

	Shot mid = Evaluate(grid, 4, 2, forward, 1, kSeconds * kSweepShare * 0.5f);
	Check(mid.position.y < first.position.y && mid.position.y > -150 - kTail, "the sweep travels down the grid");
	Check(mid.target.y > mid.position.y, "the sweep looks a little ahead");

	Shot left = Evaluate(grid, 4, 2, forward, -1, 0);
	Check(left.position.x < -kSideClearance + 1, "the side sign moves the lane to the other side");

	float jump = 0;
	Shot previous = first;
	for (float t = 0.01f; t < kSeconds; t += 0.01f) {
		Shot s = Evaluate(grid, 4, 2, forward, 1, t);
		float step = Distance(s.position, previous.position);
		if (step > jump) jump = step;
		previous = s;
	}
	Check(jump < 30, "no frame jumps the camera");

	Shot late = Evaluate(grid, 4, 2, forward, 1, kSeconds - 0.02f);
	Check(late.weight < 0.01f, "the weight is almost handed back by the end");
	Check(std::fabs(late.position.x) < 1 && late.position.y < 0 && late.position.z > 100, "it ends behind and above the player");
	Check(Evaluate(grid, 4, 2, forward, 1, kSeconds).done, "the shot ends on time");

	Shot solo = Evaluate(grid + 2, 1, 0, forward, 1, 1);
	Check(!solo.done && std::isfinite(solo.position.x), "a lone racer still gets a shot");
	Check(Evaluate(grid, 4, 4, forward, 1, 1).done, "a bad player index is refused");
	Check(Evaluate(grid, 4, 2, Vec{ 0, 0, 1 }, 1, 1).done, "a vertical forward is refused");

	printf("%s: %d failures\n", failures ? "FAILED" : "OK", failures);
	return failures ? 1 : 0;
}

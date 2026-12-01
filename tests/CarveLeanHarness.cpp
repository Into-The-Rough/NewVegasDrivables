#include "../dynamics/CarveLean.h"
#include <cstdio>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace CarveLean;

constexpr float kDegrees = 0.01745329f;

//a ride at speed whose travel line turns at rate, counter clockwise positive, the largest change of lean in one frame out
static float Circle(State& s, float speed, float rate, float seconds, float dt, float* most = nullptr)
{
	static float heading = 0;
	float lean = s.lean;
	for (float t = 0; t < seconds; t += dt) {
		heading += rate * dt;
		float next = Step(s, std::cos(heading) * speed, std::sin(heading) * speed, dt);
		if (most && std::fabs(next - lean) > *most) *most = std::fabs(next - lean);
		lean = next;
	}
	return lean;
}

int main()
{
	{
		State s;
		float lean = Circle(s, 5.0f, 0.5f, 3.0f, 1.0f / 60.0f);
		float expected = std::atan(5.0f * 0.5f / kGravity);
		Check(std::fabs(lean - expected) < 0.5f * kDegrees, "a steady left turn leans by its sideways acceleration");
		State r;
		lean = Circle(r, 5.0f, -0.5f, 3.0f, 1.0f / 60.0f);
		Check(std::fabs(lean + expected) < 0.5f * kDegrees, "a right turn leans the other way");
	}
	{
		State s;
		float most = 0;
		float lean = Circle(s, 5.0f, 0, 2.0f, 1.0f / 60.0f, &most);
		Check(lean == 0 && most == 0, "a straight line leans nothing");
		//the lean a hair of a turn asks, well under the half degree the lean once waited for
		lean = Circle(s, 5.0f, 0.01f, 3.0f, 1.0f / 60.0f, &most);
		float expected = std::atan(5.0f * 0.01f / kGravity);
		Check(lean > 0 && std::fabs(lean - expected) < 0.05f * kDegrees, "the faintest turn leans in proportion");
		Check(most < 0.02f * kDegrees, "and comes in with no step");
	}
	{
		//a wheel contact knocks the velocity sideways for one frame at 5 m/s
		State s;
		float dt = 1.0f / 75.0f, lean = 0, most = 0;
		for (int i = 0; i < 300; i++) {
			float side = i == 150 ? 0.2f : 0;
			float next = Step(s, 5.0f, side, dt);
			if (std::fabs(next - lean) > most) most = std::fabs(next - lean);
			lean = next;
		}
		Check(most < 0.2f * kDegrees, "a one frame kick moves the lean under a fifth of a degree a frame");
		Check(std::fabs(lean) < 0.05f * kDegrees, "and leaves none behind");
	}
	{
		State slow, fast;
		float a = Circle(slow, 6.0f, 0.8f, 0.5f, 1.0f / 30.0f);
		float b = Circle(fast, 6.0f, 0.8f, 0.5f, 1.0f / 144.0f);
		Check(std::fabs(a - b) < 1.0f * kDegrees, "30 and 144 frames a second lean alike half a second in");
		State turn;
		float most = 0;
		Circle(turn, 6.0f, 0, 1.0f, 1.0f / 75.0f);
		float lean = Circle(turn, 6.0f, 0.4f, 0.5f, 1.0f / 75.0f, &most);
		Check(lean > 0.6f * std::atan(6.0f * 0.4f / kGravity), "a turn begun has most of its lean half a second on");
		Check(most < 1.0f * kDegrees, "taken on under a degree a frame");
	}
	{
		State s;
		float lean = Circle(s, 12.0f, 3.0f, 3.0f, 1.0f / 60.0f);
		Check(std::fabs(lean - kMost) < 0.001f, "a hard turn stops at the most the spine leans");
		State crawl;
		lean = Circle(crawl, 0.4f, 3.0f, 3.0f, 1.0f / 60.0f);
		Check(lean == 0, "a crawl leans nothing");
		State held;
		Circle(held, 5.0f, 0.5f, 2.0f, 1.0f / 60.0f);
		float before = held.lean;
		Check(Step(held, 5.0f, 0, 0) == before && Step(held, NAN, 0, 0.016f) == before && Step(held, 5.0f, 0, 0.5f) == before,
			"a bad frame keeps the lean it had");
		float after = Step(held, 0, 5.0f, 1.0f / 60.0f);
		Check(std::fabs(after - before) < 0.5f * kDegrees, "and the first frame after it reads no turn from the gap");
	}
	std::printf("%d failures\n", s_failures);
	return s_failures ? 1 : 0;
}

#include "../dynamics/LoopJudge.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//a car pitched by angle about the world x axis, forward along +y when level
static void Pitched(float angle, float* m)
{
	float c = std::cos(angle), s = std::sin(angle);
	float values[9] = { 0, -1, 0, c, 0, -s, s, 0, c };
	for (int i = 0; i < 9; i++) m[i] = values[i];
}

struct Run
{
	unsigned loops = 0;
	LoopJudge::Result last;
};

//level run-in, a circle of the given radius in metres, level run-out, at 60 fps and 20 m/s
static Run RideLoop(float radius, float turn, const std::function<void(float, LoopJudge::Frame&)>& tweak)
{
	LoopJudge::State state;
	Run run;
	const float dt = 1.0f / 60.0f, speed = 20.0f, units = radius * 70.0f;
	float m[9];
	auto step = [&](float x, float y, float z, float angle, float progress) {
		Pitched(angle, m);
		LoopJudge::Frame f;
		f.riding = true;
		f.x = x; f.y = y; f.z = z;
		f.rotation = m;
		f.planarSpeed = speed * std::fabs(std::cos(angle));
		f.supported = true;
		f.dt = dt;
		tweak(progress, f);
		LoopJudge::Result result;
		if (LoopJudge::Advance(state, f, result)) {
			run.loops++;
			run.last = result;
		}
	};
	for (int i = 0; i < 60; i++) step(0, -2000.0f + i * 20.0f, 0, 0, -1);
	float rate = speed / radius;
	int frames = (int)(turn / (rate * dt));
	for (int i = 0; i <= frames; i++) {
		float angle = i * rate * dt;
		step(0, units * std::sin(angle), units * (1 - std::cos(angle)), angle, angle / turn);
	}
	float endY = units * std::sin(turn), endZ = units * (1 - std::cos(turn));
	float back = turn < 3.14159265f ? turn : 2 * 3.14159265f;
	for (int i = 0; i < 60; i++) step(0, endY + i * 20.0f, endZ, back, 2);
	return run;
}

int main()
{
	const float full = 2 * LoopJudge::kPi;
	auto none = [](float, LoopJudge::Frame&) {};
	{
		Run run = RideLoop(9, full, none);
		Check(run.loops == 1, "a loop ridden on the wheels counts once");
		Check(run.last.grade == LoopJudge::kClean, "with nothing touched and no gap it is clean");
		Check(run.last.height > 16.5f && run.last.height < 18.5f, "its height is about the loop's diameter");
		Check(std::fabs(run.last.pitch) > 5 && std::fabs(run.last.pitch) < full, "the car turned nose over tail between its level ends");
		Check(run.last.entrySpeed > 19.7f && run.last.topSpeed > 19, "speeds in and over the top");
	}
	{
		Run run = RideLoop(9, 2.0f, none);
		Check(run.loops == 0, "a climb that never goes over the top is no loop");
	}
	{
		Run run = RideLoop(9, full, [](float progress, LoopJudge::Frame& f) {
			if (progress > 0.3f && progress < 0.7f) f.supported = false;
		});
		Check(run.loops == 0, "flying through the top half is a jump, not a loop");
	}
	{
		Run run = RideLoop(9, full, [](float progress, LoopJudge::Frame& f) {
			if (progress > 0.46f && progress < 0.54f) f.supported = false;
		});
		Check(run.loops == 1 && run.last.grade == LoopJudge::kHungOn, "a short hop at the top still rides it");
	}
	{
		Run run = RideLoop(9, full, [](float progress, LoopJudge::Frame& f) {
			if (progress > 0.2f && progress < 0.21f) f.scraped = true;
		});
		Check(run.loops == 1 && run.last.grade == LoopJudge::kScraped, "a hull scrape on the way round is graded");
	}
	{
		Run run = RideLoop(9, full, [](float progress, LoopJudge::Frame& f) {
			if (progress > 0.6f && progress < 0.62f) f.crashed = true;
		});
		Check(run.loops == 0, "a crash on the way round cancels it");
	}
	{
		Run run = RideLoop(9, full, [](float progress, LoopJudge::Frame& f) {
			if (progress > 0.5f && progress < 0.55f) f.riding = false;
		});
		Check(run.loops == 0, "falling off on the way round cancels it");
	}
	char eyebrow[48], title[96], body[128];
	LoopJudge::Result r;
	r.height = 18; r.entrySpeed = 30; r.topSpeed = 15;
	LoopJudge::Describe(r, true, eyebrow, sizeof(eyebrow), title, sizeof(title), body, sizeof(body));
	std::printf("%s | %s | %s\n", eyebrow, title, body);
	Check(std::string(title) == "Loop the loop, 59 ft" && std::string(body) == "67 mph in, 34 over the top",
		"the card reads in the player's units");
	std::printf("%d failures\n", failures);
	return failures ? 1 : 0;
}

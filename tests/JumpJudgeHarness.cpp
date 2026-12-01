#include "../dynamics/JumpJudge.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace JumpJudge;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static void Multiply(const float* a, const float* b, float* out)
{
	float r[9];
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++)
			r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
	std::memcpy(out, r, sizeof(r));
}

//rotation about a body axis, 0 forward, 1 left, 2 up
static void Axis(int axis, float angle, float* out)
{
	float c = std::cos(angle), s = std::sin(angle);
	float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	int a = (axis + 1) % 3, b = (axis + 2) % 3;
	m[a * 3 + a] = c; m[a * 3 + b] = -s;
	m[b * 3 + a] = s; m[b * 3 + b] = c;
	std::memcpy(out, m, sizeof(m));
}

struct Run
{
	State state;
	float rotation[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	float x = 0, y = 0, z = 0;
	bool done = false;
	Result result;

	bool Step(bool takeoff, bool touchdown, float impact = 4.0f, bool crashed = false, bool slowmo = true, bool riding = true)
	{
		Frame f;
		f.riding = riding;
		f.takeoff = takeoff;
		f.touchdown = touchdown;
		f.x = x; f.y = y; f.z = z;
		f.rotation = rotation;
		f.planarSpeed = 20.0f;
		f.impactSpeed = impact;
		f.crashed = crashed;
		f.slowmo = slowmo;
		f.dt = 1.0f / 60.0f;
		if (Advance(state, f, result)) done = true;
		return done;
	}

	void Rotate(int axis, float angle)
	{
		float step[9];
		Axis(axis, angle, step);
		Multiply(rotation, step, rotation);
	}

	//one flight of seconds while rotating each body axis by a total, then a landing
	void Jump(float seconds, const float turns[3], float impact = 4.0f, bool crashAfter = false)
	{
		const float dt = 1.0f / 60.0f;
		Step(true, false);
		int frames = (int)(seconds / dt);
		for (int i = 0; i < frames; i++) {
			y += 20.0f * 70.0f * dt;
			float t = (i + 1) * dt;
			z = 70.0f * (10.0f * t - 4.905f * t * t);
			for (int a = 0; a < 3; a++) Rotate(a, turns[a] / frames);
			Step(false, false);
		}
		Step(false, true, impact);
		for (int i = 0; i < 70 && !done; i++) Step(false, false, 0, crashAfter && i > 10);
	}
};

static const float kDeg = 3.14159265f / 180.0f;

int main()
{
	{
		Run run;
		float none[3] = {};
		run.Jump(2.0f, none);
		char eb[48], title[96], body[128];
		Describe(run.result, false, eb, sizeof(eb), title, sizeof(title), body, sizeof(body));
		Check(run.done && std::fabs(run.result.airtime - 2.0f) < 0.05f && std::fabs(run.result.distance - 40.0f) < 1.0f,
			"flat jump measures airtime and horizontal distance");
		Check(run.result.grade == kPerfect && std::strcmp(eb, "Perfect!") == 0 && std::strstr(title, "Big air") == title,
			"soft upright landing grades perfect big air");
		Run hard;
		hard.Jump(2.0f, none, 20.0f);
		Check(hard.done && hard.result.grade == kPerfect, "a fast level landing still grades perfect");
		Check(std::fabs(run.result.height - (10.0f * 10.0f / (2 * 9.81f))) < 0.3f, "apex height above takeoff");
	}
	{
		Run run;
		float back[3] = { 0, -340 * kDeg, 0 };
		run.Jump(2.0f, back);
		char title[64];
		TrickName(run.result, title, sizeof(title));
		Check(run.done && std::strcmp(title, "Backflip") == 0, "340 degrees nose up is a backflip");
	}
	{
		Run run;
		float front[3] = { 0, 600 * kDeg, 0 };
		run.Jump(2.0f, front);
		char title[64];
		TrickName(run.result, title, sizeof(title));
		Check(std::strcmp(title, "Frontflip") == 0, "600 degrees is one frontflip, not a double");
		Run twice;
		float more[3] = { 0, 670 * kDeg, 0 };
		twice.Jump(2.5f, more);
		TrickName(twice.result, title, sizeof(title));
		Check(std::strcmp(title, "Double frontflip") == 0, "670 degrees is a double frontflip");
	}
	{
		Run run;
		const float dt = 1.0f / 60.0f;
		run.Step(true, false);
		for (int i = 0; i < 180; i++) {
			run.Rotate(1, (i / 15 % 2 ? 1.0f : -1.0f) * 20 * kDeg / 15);
			run.Rotate(0, (i / 10 % 2 ? 1.0f : -1.0f) * 15 * kDeg / 10);
			run.y += 20.0f * 70.0f * dt;
			run.Step(false, false);
		}
		run.Step(false, true);
		for (int i = 0; i < 70 && !run.done; i++) run.Step(false, false);
		char title[64];
		TrickName(run.result, title, sizeof(title));
		Check(run.done && std::strcmp(title, "Big air") == 0 && std::fabs(run.result.pitch) < 0.2f,
			"wobble cancels instead of adding up to a flip");
	}
	{
		Run run;
		float combo[3] = { 330 * kDeg, 0, -365 * kDeg };
		run.Jump(2.5f, combo);
		char title[64];
		TrickName(run.result, title, sizeof(title));
		Check(std::strcmp(title, "Barrel roll + 360") == 0, "roll and spin name together");
	}
	{
		Run run;
		float none[3] = {};
		run.Jump(2.0f, none, 4.0f, true);
		Check(run.done && run.result.grade == kWipeout, "rollover inside the settle window is a wipeout");
		Run inverted;
		float half[3] = { 0, 180 * kDeg, 0 };
		inverted.Jump(2.0f, half);
		Check(inverted.done && inverted.result.grade == kWipeout, "landing upside down is a wipeout");
		Run thrown;
		float none2[3] = {};
		const float dt = 1.0f / 60.0f;
		thrown.Step(true, false);
		for (int i = 0; i < 120; i++) { thrown.y += 20.0f * 70.0f * dt; thrown.Rotate(0, none2[0]); thrown.Step(false, false); }
		thrown.Step(false, true, 17.0f);
		thrown.Step(false, false, 0, false, true, true);
		thrown.Step(false, false, 0, false, true, false);
		Check(thrown.done && thrown.result.grade == kWipeout && thrown.result.airtime > 1.9f,
			"a rider thrown during the settle reads as a wipeout with the flight kept");
		Run slam;
		slam.Step(true, false);
		for (int i = 0; i < 120; i++) { slam.y += 20.0f * 70.0f * dt; slam.Step(false, false); }
		Frame hit;
		hit.riding = true; hit.contact = true; hit.impactSpeed = 23.4f; hit.x = slam.x; hit.y = slam.y; hit.z = slam.z;
		hit.rotation = slam.rotation; hit.dt = dt; hit.slowmo = true;
		Advance(slam.state, hit, slam.result);
		for (int i = 0; i < 60; i++) { slam.y += 5.0f; slam.Step(false, false); }
		slam.Step(false, true, 5.8f);
		for (int i = 0; i < 70 && !slam.done; i++) slam.Step(false, false);
		Check(slam.done && std::fabs(slam.result.impactSpeed - 23.4f) < 0.01f && slam.result.airtime < 2.1f,
			"a hard first hit ends the flight before the bounce");
		Run brush;
		brush.Step(true, false);
		for (int i = 0; i < 120; i++) { brush.y += 20.0f * 70.0f * dt; brush.Step(false, false); }
		Frame graze = hit;
		graze.impactSpeed = 3.0f; graze.x = brush.x; graze.y = brush.y; graze.rotation = brush.rotation;
		Advance(brush.state, graze, brush.result);
		for (int i = 0; i < 30; i++) { brush.y += 20.0f; brush.Step(false, false); }
		brush.Step(false, true, 4.0f);
		for (int i = 0; i < 70 && !brush.done; i++) brush.Step(false, false);
		Check(brush.done && brush.result.airtime > 2.4f, "a soft brush before the landing keeps the flight going");
	}
	{
		Check(GradeLanding(0.99f, false, false, false) == kPerfect && GradeLanding(0.95f, false, false, false) == kClean
			&& GradeLanding(0.8f, false, false, false) == kRough && GradeLanding(0.6f, false, false, false) == kBarely,
			"grades follow how level the car lands");
		Check(GradeLanding(0.99f, true, false, false) == kClean && GradeLanding(0.99f, true, true, false) == kRough
			&& GradeLanding(0.8f, true, true, false) == kBarely && GradeLanding(0.99f, false, false, true) == kWipeout,
			"a bounce and a scrape cost a grade each");
		float pitched[9];
		Axis(1, -20 * kDeg, pitched);
		float slope[3] = { std::sin(-20 * kDeg), 0, std::cos(20 * kDeg) };
		Check(LandingUp(pitched, slope) > 0.999f && LandingUp(pitched, nullptr) < 0.95f,
			"a car tilted with the slope it lands on reads as level");
	}
	{
		Run run;
		const float dt = 1.0f / 60.0f;
		run.Step(true, false);
		for (int i = 0; i < 18; i++) { run.y += 20; run.Step(false, false); }
		run.Step(false, true);
		for (int i = 0; i < 90; i++) run.Step(false, false);
		Check(!run.done, "a 0.3 second hop is not a jump");
		Run warp;
		warp.Step(true, false);
		for (int i = 0; i < 60; i++) { warp.y += 20; warp.Step(false, false); }
		warp.y += 50000;
		warp.Step(false, false);
		for (int i = 0; i < 60; i++) { warp.y += 20; warp.Step(false, false); }
		warp.Step(false, true);
		for (int i = 0; i < 90; i++) warp.Step(false, false);
		Check(!warp.done, "a teleport mid-flight drops the jump");
		Run off;
		off.Step(true, false);
		for (int i = 0; i < 60; i++) { off.y += 20; off.Step(false, false, 0, false, true, i < 30); }
		off.Step(false, true);
		for (int i = 0; i < 90; i++) off.Step(false, false);
		Check(!off.done, "leaving the ride mid-flight drops the jump");
		(void)dt;
	}
	{
		//seconds of flight at a planar speed in m/s with a launch climb rate in m/s, yaw turned in place
		auto hop = [](float seconds, float speed, float climb, float yaw) {
			Run run;
			const float dt = 1.0f / 60.0f;
			run.Step(true, false);
			int frames = (int)(seconds / dt);
			for (int i = 0; i < frames; i++) {
				float t = (i + 1) * dt;
				run.y += speed * 70.0f * dt;
				run.z = 70.0f * (climb * t - 4.905f * t * t);
				run.Rotate(2, yaw / frames);
				run.Step(false, false);
			}
			run.Step(false, true);
			for (int i = 0; i < 90 && !run.done; i++) run.Step(false, false);
			return run;
		};
		Run stand = hop(0.71f, 0.15f, 3.4f, 0);
		Check(!stand.done, "a standing jump-key hop is not big air");
		Result logged;
		logged.airtime = 0.71f; logged.distance = 0.1f; logged.height = 0.4f;
		Check(!Qualifies(logged), "the logged unicycle hop does not qualify");
		Run roll = hop(0.8f, 4.0f, 3.9f, 0);
		Check(!roll.done, "a rolling hop short of the span is not big air");
		Run spin = hop(0.8f, 0.5f, 3.9f, 190 * kDeg);
		char title[64] = "";
		if (spin.done) TrickName(spin.result, title, sizeof(title));
		Check(spin.done && std::strcmp(title, "180") == 0, "a half turn in place still scores on rotation");
		Run tall = hop(1.2f, 0.5f, 5.9f, 0);
		Check(tall.done && tall.result.height >= kBigAirHeight && tall.result.distance < kBigAirDistance,
			"a tall hop clears the height span");
		Run longHop = hop(0.6f, 9.0f, 2.9f, 0);
		Check(longHop.done && longHop.result.distance >= kBigAirDistance && longHop.result.height < kBigAirHeight,
			"a long flat flight clears the distance span");
		Result ledge;
		ledge.airtime = 1.0f; ledge.distance = 1.0f; ledge.height = 0; ledge.drop = 4.0f;
		Check(Qualifies(ledge), "a slow roll off a ledge clears the drop span");
		ledge.drop = 2.0f;
		Check(!Qualifies(ledge), "a small step down is not big air");
	}
	{
		Result r;
		r.airtime = 3.2f; r.distance = 45.0f; r.drop = 12.0f; r.takeoffSpeed = 26.8f; r.grade = kRough;
		char eb[48], title[96], body[128];
		Describe(r, true, eb, sizeof(eb), title, sizeof(title), body, sizeof(body));
		Check(std::strcmp(eb, "Rough landing") == 0 && std::strcmp(title, "Big air, 148 ft") == 0
			&& std::strcmp(body, "3.2 s air, 39 ft drop, 60 mph takeoff") == 0, "imperial readout text");
		Describe(r, false, eb, sizeof(eb), title, sizeof(title), body, sizeof(body));
		Check(std::strcmp(title, "Big air, 45 m") == 0 && std::strcmp(body, "3.2 s air, 12 m drop, 96 km/h takeoff") == 0,
			"metric readout text");
		float a[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, b[9], v[3];
		Axis(1, 0.3f, b);
		Check(RelativeRotation(a, b, v) && std::fabs(v[1] - 0.3f) < 1e-4f && std::fabs(v[0]) < 1e-5f
			&& std::fabs(v[2]) < 1e-5f, "relative rotation reads the body axis");
		float c[9] = { NAN, 0, 0, 0, 1, 0, 0, 0, 1 };
		Check(!RelativeRotation(a, c, v), "non-finite rotation rejected");
	}
	printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}

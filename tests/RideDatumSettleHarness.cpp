#include "../drivables/RideDatumSettle.h"
#include <cstdio>

using namespace Drivables::RideDatumSettle;
static unsigned failures = 0;
static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) ++failures;
}

//a righted hull placed above its rest height, falling under gravity onto springs and settling
struct Drop
{
	float z, vz = 0, rest, x = 0, y = 0, vx = 0;
	Drop(float start, float restGap) : z(start), rest(restGap) {}
	void Step(float dt)
	{
		float force = z > rest ? -980.0f : (rest - z) * 400.0f - vz * 25.0f;
		vz += force * dt;
		z += vz * dt;
		x += vx * dt;
	}
};

static Step RunUntilDone(State& state, Drop& drop, float dt, bool probed, unsigned& frames, float& gapAtRest)
{
	for (frames = 1; frames < 2000; ++frames) {
		drop.Step(dt);
		Step step = Advance(state, probed, drop.z, drop.x, drop.y, dt);
		if (step == Step::Rested) { gapAtRest = drop.z; return step; }
		if (step == Step::Expired) return step;
	}
	return Step::Waiting;
}

int main()
{
	State idle;
	Check(Advance(idle, true, 5, 0, 0, 1.0f / 60) == Step::Idle, "no invalidation means no resample");

	State entry;
	Check(Invalidate(entry, false) && entry.pending && !entry.settled,
		"entry discards any datum and measures a provisional one");

	State recovery;
	recovery.settled = true;
	Check(!Invalidate(recovery, true) && recovery.pending && recovery.settled,
		"a recovery keeps the settled datum while the hull settles");

	State righted;
	righted.settled = true;
	Check(Invalidate(righted, false) && !righted.settled,
		"a righting discards a datum taken in the old attitude");

	//bug 6: rollover righting placed the buggy hull about 29 units above its rest gap
	{
		State state;
		state.settled = true;
		Invalidate(state, true);
		Drop drop(29.0f, 0.2f);
		unsigned frames = 0;
		float gap = 0;
		Step step = RunUntilDone(state, drop, 1.0f / 60, true, frames, gap);
		Check(step == Step::Rested && std::fabs(gap - 0.2f) < 1.0f && frames > kRestFrames,
			"a hull dropped from 29 units is resampled only at its rest gap");
		std::printf("  rested after %u frames at gap %.2f\n", frames, gap);
	}

	{
		State state;
		Invalidate(state, false);
		Step step = Step::Waiting;
		for (unsigned i = 0; i < kRestFrames - 1; ++i) step = Advance(state, true, 3, 0, 0, 1.0f / 60);
		step = Advance(state, false, 3, 0, 0, 1.0f / 60);
		Check(step == Step::Waiting && state.restFrames == 0, "a missing contact restarts the count");
		for (unsigned i = 0; i < kRestFrames; ++i) step = Advance(state, true, 3, 0, 0, 1.0f / 60);
		Check(step == Step::Rested && state.settled && !state.pending, "all contacts held still settle the datum");
	}

	{
		State state;
		Invalidate(state, false);
		Step step = Step::Waiting;
		for (unsigned i = 0; i < 50; ++i) step = Advance(state, true, 3, 0, 0, 0);
		Check(step == Step::Waiting && state.restFrames == 0 && state.window == kWindow,
			"paused frames neither count nor spend the window");
	}

	{
		State state;
		Invalidate(state, false);
		Drop drop(0.2f, 0.2f);
		drop.vx = 200.0f;
		unsigned frames = 0;
		float gap = 0;
		Step step = RunUntilDone(state, drop, 1.0f / 144, true, frames, gap);
		Check(step == Step::Expired && !state.settled && !state.pending,
			"a hull driven away never samples, the provisional datum expires untrusted");
	}

	{
		State state;
		state.settled = true;
		Invalidate(state, true);
		Step step = Step::Waiting;
		float gap = 0;
		for (unsigned i = 0; i < 1000 && step == Step::Waiting; ++i) {
			gap = gap > 0 ? -1.0f : 1.0f;
			step = Advance(state, true, gap, 0, 0, 1.0f / 30);
		}
		Check(step == Step::Expired && state.settled, "a never resting recovery keeps its settled datum");
	}

	{
		State a, b;
		Invalidate(a, false);
		Invalidate(b, false);
		Step sa = Step::Waiting, sb = Step::Waiting;
		unsigned fa = 0, fb = 0;
		for (unsigned i = 0; i < 100 && sa != Step::Rested; ++i, ++fa) sa = Advance(a, true, 3, 0, 0, 1.0f / 30);
		for (unsigned i = 0; i < 100 && sb != Step::Rested; ++i, ++fb) sb = Advance(b, true, 3, 0, 0, 1.0f / 144);
		Check(sa == Step::Rested && sb == Step::Rested && fa == fb && fa == kRestFrames + 1,
			"rest is counted in frames once the first sample is taken");
	}

	std::printf("%u failures\n", failures);
	return failures ? 1 : 0;
}

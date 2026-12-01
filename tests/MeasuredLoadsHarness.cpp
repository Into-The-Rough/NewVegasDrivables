#include "../dynamics/DynamicsCore.h"

#include <cmath>
#include <cstdio>

using namespace DrivingDynamics;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance)
{
	return std::fabs(a - b) <= tolerance;
}

//hot rod geometry in the solver's metres, rear axle nearer the centre of mass
static Parameters HotRod()
{
	Parameters p;
	p.mass = 1500;
	p.frontDistance = 111.608f / 70.0f;
	p.rearDistance = 75.866f / 70.0f;
	p.halfTrack = 60.665f / 70.0f;
	p.cgHeight = 42.0f / 70.0f;
	p.bicycle = false;
	return p;
}

static void Support(State& state, FrameInput& input, const float (&loads)[kPatchCount])
{
	input.suspensionLoadAuthority = true;
	input.suspensionLoadMeasured = true;
	for (int w = 0; w < kPatchCount; w++) {
		input.suspensionLoad[w] = loads[w];
		state.patch[w].supported = loads[w] > 0;
		state.patch[w].support = loads[w] > 0 ? 1.0f : 0;
	}
}

int main()
{
	Parameters p = HotRod();
	{
		//springs pushed the front harder than the solver's geometry carries it
		State state;
		FrameInput input;
		const float springs[kPatchCount] = { 3545, 3545, 3945, 3945 };
		Support(state, input, springs);
		ApplyMeasuredLoads(state, p, input, 0.01f);
		float front = state.patch[0].normalLoad + state.patch[1].normalLoad;
		float rear = state.patch[2].normalLoad + state.patch[3].normalLoad;
		Check(Near(state.sumLoad, 14980, 1), "the measured total is what the tyres carry");
		Check(Near(rear / (front + rear), 111.608f / 187.474f, 0.002f),
			"the split is the solver's own, not the springs'");
	}
	{
		State state;
		FrameInput input;
		const float loop[kPatchCount] = { 30000, 22000, 34000, 19000 };
		Support(state, input, loop);
		ApplyMeasuredLoads(state, p, input, 0.01f);
		Check(Near(state.sumLoad, 105000, 1), "a loop's seven weights reach the tyres on the first sample");
		const float settle[kPatchCount] = { 3745, 3745, 3745, 3745 };
		Support(state, input, settle);
		ApplyMeasuredLoads(state, p, input, 0.01f);
		Check(state.sumLoad < 105000 && state.sumLoad > 14980, "a sudden drop eases over the response time");
		for (int i = 0; i < 100; i++) ApplyMeasuredLoads(state, p, input, 0.01f);
		Check(Near(state.sumLoad, 14980, 1), "and settles on the new total");
	}
	{
		State state;
		FrameInput input;
		const float three[kPatchCount] = { 0, 4000, 5000, 5000 };
		Support(state, input, three);
		ApplyMeasuredLoads(state, p, input, 0.01f);
		Check(state.patch[0].normalLoad == 0 && Near(state.sumLoad, 14000, 1),
			"an unsupported wheel carries nothing, the others carry the measured total");
		const float none[kPatchCount] = {};
		Support(state, input, none);
		ApplyMeasuredLoads(state, p, input, 0.01f);
		Check(state.sumLoad == 0, "no support, no tyre load at once");
	}
	{
		//a motorbike stands its two tyres on four support springs, one pair per axle
		Parameters bike;
		bike.mass = 300;
		bike.frontDistance = 71.0f / 70.0f;
		bike.rearDistance = 50.0f / 70.0f;
		bike.cgHeight = 42.0f / 70.0f;
		bike.bicycle = true;
		State state;
		FrameInput input;
		const float springs[kPatchCount] = { 610, 610, 860, 860 };
		Support(state, input, springs);
		state.patch[1].supported = state.patch[3].supported = false;
		ApplyMeasuredLoads(state, bike, input, 0.01f);
		Check(Near(state.sumLoad, 2940, 1), "a single-track tyre carries both springs on its axle");
		Check(state.patch[1].normalLoad == 0 && state.patch[3].normalLoad == 0,
			"and the inactive side patches carry nothing");
		state.patch[0].supported = false;
		state.patch[2].supported = false;
		state.measuredLoad = 0;
		ApplyMeasuredLoads(state, bike, input, 0.01f);
		Check(state.sumLoad == 0, "a tyre off the ground drops both of its springs");
	}
	std::printf("%d failures\n", failures);
	return failures ? 1 : 0;
}

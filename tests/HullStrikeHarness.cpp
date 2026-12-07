#include "../dynamics/HullStrike.h"
#include <cassert>
#include <cstdio>

using namespace HullStrike;

static float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static float Tilt(const float change[3], const float up[3])
{
	float yaw = Dot(change, up), sum = 0;
	for (int i = 0; i < 3; ++i) {
		float t = change[i] - up[i] * yaw;
		sum += t * t;
	}
	return std::sqrt(sum);
}

static Strike MakeStrike(unsigned id, unsigned tick, float closing, float x, float y, float z)
{
	Strike s;
	s.vehicle.refID = id;
	s.vehicle.epoch = 1;
	s.tick = tick;
	s.closing = closing;
	s.angular[0] = x;
	s.angular[1] = y;
	s.angular[2] = z;
	return s;
}

int main()
{
	using namespace DrivingDynamics;
	assert(TiltLimit(kHandlingSim) == 0);
	assert(TiltLimit(kHandlingArcade) > 0 && TiltLimit(kHandlingArcade) < TiltLimit(kHandlingBalanced));

	float level[3] = {0, 0, 1}, tipped[3] = {0.8f, 0, 0.6f}, loose[3] = {0, 0, 0.9f};
	assert(Upright(level) && !Upright(tipped) && !Upright(loose));

	//the hot rod's logged strike: 181 deg/s of spin in one solver frame
	float before[3] = {0.368f, -0.630f, -0.104f}, after[3] = {2.558f, -2.679f, -1.078f};
	float up[3] = {0.03101f, -0.08536f, 0.99587f}, result[3];
	Windows windows;
	Window* w = windows.Open(MakeStrike(7, 1000, 80, before[0], before[1], before[2]));
	assert(w && w->opened == 1000);
	float limit = TiltLimit(kHandlingBalanced);
	assert(Limit(*w, up, after, limit, result));
	float asked[3], kept[3], yawAsked, yawKept;
	for (int i = 0; i < 3; ++i) {
		asked[i] = after[i] - before[i];
		kept[i] = result[i] - before[i];
	}
	yawAsked = Dot(asked, up);
	yawKept = Dot(kept, up);
	assert(Tilt(asked, up) > 2.9f);
	assert(std::fabs(Tilt(kept, up) - limit) < 0.001f);
	assert(std::fabs(yawAsked - yawKept) < 0.001f);
	assert(std::fabs(w->trimmed - (Tilt(asked, up) - limit)) < 0.001f);

	//the allowance is the strike's, a second push the same way is taken out whole
	float second[3], again[3];
	for (int i = 0; i < 3; ++i) {
		w->reference[i] = result[i];
		second[i] = result[i] + asked[i] * 0.5f;
	}
	assert(Limit(*w, up, second, limit, again));
	float moved[3];
	for (int i = 0; i < 3; ++i) moved[i] = again[i] - result[i];
	assert(Tilt(moved, up) < 0.001f);
	assert(std::fabs(Dot(moved, up) - yawAsked * 0.5f) < 0.001f);

	//the solver may always take its own tilt back
	float back[3], unused[3];
	for (int i = 0; i < 3; ++i) {
		w->reference[i] = again[i];
		back[i] = again[i] - w->gained[i];
	}
	assert(!Limit(*w, up, back, limit, unused));
	assert(Tilt(w->gained, up) < 0.001f);

	//a strike inside the allowance is the solver's alone
	Window* soft = windows.Open(MakeStrike(8, 1000, 10, 0, 0, 0));
	float nudge[3] = {0.3f, 0.2f, 0.9f};
	assert(soft && soft != w && !Limit(*soft, level, nudge, limit, unused));
	assert(soft->trimmed == 0 && std::fabs(Tilt(soft->gained, level) - std::sqrt(0.13f)) < 0.001f);

	//a ram from a body that can move during a wall strike is the solver's, the wall keeps what it used
	Windows rammed;
	Window* wall = rammed.Open(MakeStrike(9, 1000, 80, 0, 0, 0));
	float pinned[3] = {1.0f, 0, 0}, ram[3] = {2.0f, 0, 0}, afterRam[3] = {2.5f, 0, 0}, held[3];
	assert(Limit(*wall, level, pinned, limit, held) && std::fabs(held[0] - limit) < 0.001f);
	float used = wall->trimmed;
	Strike foreign = MakeStrike(9, 1010, 90, 0, 0, 0);
	foreign.vehicle.epoch = 2;
	rammed.Release(foreign);
	assert(!wall->foreign);
	rammed.Release(MakeStrike(9, 1010, 90, 0, 0, 0));
	assert(wall->foreign);
	for (int i = 0; i < 3; ++i) wall->reference[i] = held[i];
	assert(!Limit(*wall, level, ram, limit, held));
	assert(!wall->foreign && std::fabs(wall->gained[0] - limit) < 0.001f && wall->trimmed == used);
	for (int i = 0; i < 3; ++i) wall->reference[i] = ram[i];
	assert(Limit(*wall, level, afterRam, limit, held) && std::fabs(held[0] - ram[0]) < 0.001f);

	//sim and a tumbling hull are left alone
	Window free;
	assert(!Limit(free, up, after, TiltLimit(kHandlingSim), unused));
	assert(!Limit(free, tipped, after, limit, unused));
	assert(free.trimmed == 0);

	//a fresh contact extends the strike without a fresh allowance or reference
	Window* same = windows.Open(MakeStrike(7, 1100, 120, 9, 9, 9));
	assert(same == w && w->tick == 1100 && w->opened == 1000 && w->closing == 120);
	assert(w->reference[0] != 9);
	Strike other = MakeStrike(7, 1100, 5, 0, 0, 0);
	other.vehicle.epoch = 2;
	assert(windows.Open(other) != w);
	unsigned open = 0;
	for (auto& entry : windows) open += entry.vehicle.refID != 0;
	assert(open == 3);
	Windows full;
	for (unsigned i = 0; i < kWindows; ++i) assert(full.Open(MakeStrike(100 + i, 0, 1, 0, 0, 0)));
	assert(!full.Open(MakeStrike(999, 0, 1, 0, 0, 0)));

	//the queue keeps a step's first spin sample and its hardest closing speed
	Queue queue;
	Strike drained[kPending];
	queue.Push(MakeStrike(7, 2000, 30, 1, 2, 3));
	queue.Push(MakeStrike(7, 2005, 90, 4, 5, 6));
	queue.Push(MakeStrike(8, 2005, 20, 0, 0, 0));
	assert(queue.Drain(drained) == 2);
	assert(drained[0].angular[0] == 1 && drained[0].closing == 90 && drained[0].tick == 2000);
	assert(queue.Drain(drained) == 0);
	queue.Push(MakeStrike(7, 2000, 30, 1, 2, 3));
	queue.Push(MakeStrike(7, 2000 + kMaxAgeMs + 1, 10, 4, 5, 6));
	assert(queue.Drain(drained) == 1 && drained[0].angular[0] == 4 && drained[0].closing == 10);
	for (unsigned i = 0; i < kPending + 3; ++i) queue.Push(MakeStrike(50 + i, 0, 1, 0, 0, 0));
	assert(queue.Drain(drained) == kPending);
	queue.Push(MakeStrike(7, 0, 1, 0, 0, 0));
	queue.Reset();
	assert(queue.Drain(drained) == 0);

	std::printf("hull strike: logged strike asked %.2f rad/s of tilt, kept %.2f, yaw %.2f untouched PASS\n",
		Tilt(asked, up), limit, yawAsked);
	return 0;
}

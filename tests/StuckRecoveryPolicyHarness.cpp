#include "../drivables/StuckRecoveryPolicy.h"
#include <cstdio>
#include <functional>

using RecoveryPolicy::Pose;
using namespace StuckRecovery;
static unsigned failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) ++failures;
}

static bool Near(float a, float b, float e = .05f) { return std::fabs(a - b) < e; }

struct World {
	Pose origin{-57256.2f, -31895.1f, 5579.8f, 2.888f};
	float bottom = -6.4f;
	RecoveryPolicy::State state;
	//the ground the engine would measure at a candidate, false when it refuses the spot
	std::function<bool(const Candidate&, Fit&)> ground;
	bool navmesh = true;
	unsigned evaluations = 0;

	bool Avoided(const Pose& at) { return RecoveryPolicy::Avoided(state, at); }

	bool Floor(float, float, float& z)
	{
		z = origin.z + 41.5f;
		return navmesh;
	}

	bool Evaluate(const Candidate& c, Fit& fit)
	{
		++evaluations;
		fit = {};
		fit.target = c.at;
		return ground(c, fit);
	}

	bool Find(Candidate& chosen, Fit& fit, Stats& stats)
	{
		Candidate list[kMaximumCandidates];
		unsigned n = Gather(origin, bottom, state, *this, list);
		return Choose(origin, list, n, *this, chosen, fit, stats);
	}
};

static float Radius(const World& w, const Candidate& c) { return HorizontalDistance(w.origin, c.at); }

int main()
{
	Candidate chosen;
	Fit fit;
	Stats stats;

	World open;
	open.ground = [](const Candidate& c, Fit&) {
		return c.kind != Kind::Seat;
	};
	Check(open.Find(chosen, fit, stats) && chosen.kind == Kind::Ring && Near(Radius(open, chosen), 70),
		"open ground takes the nearest spot");
	Check(Near(chosen.at.yaw, open.origin.yaw) && chosen.index == 0,
		"the first spot tried is straight back on the current heading");
	Check(stats.evaluated < 30, "a good near spot ends the search without surveying the far rings");

	World ditch;
	ditch.ground = [&](const Candidate& c, Fit&) {
		return c.kind == Kind::Ring && Radius(ditch, c) > 100;
	};
	Check(ditch.Find(chosen, fit, stats) && Near(Radius(ditch, chosen), 140),
		"logged ditch: a car wedged in the bank goes to the first clear ground beyond it");
	Check(Near(fit.target.z, ditch.origin.z + 41.5f + 2 - ditch.bottom, .1f),
		"ring spots are seated on the navmesh floor at their own height, not the sunk car's");

	World tilted;
	tilted.ground = [&](const Candidate& c, Fit& f) {
		if (c.kind != Kind::Ring) return false;
		if (Radius(tilted, c) < 100) f.pitch = .5f;
		return true;
	};
	Check(tilted.Find(chosen, fit, stats) && Near(Radius(tilted, chosen), 140) && stats.accepted > 1,
		"a flat spot further out beats a steep one close by");
	Check(stats.evaluated < 60, "the search stops once no remaining spot can beat the best");

	World driven;
	driven.state.count = 1;
	driven.state.trail[0] = {{driven.origin.x + 250, driven.origin.y, driven.origin.z, 1.0f}, 0};
	driven.ground = [&](const Candidate& c, Fit& f) {
		if (c.kind == Kind::Seat) return false;
		if (c.kind == Kind::Ring) f.pitch = .3f;
		return true;
	};
	Check(driven.Find(chosen, fit, stats) && chosen.kind == Kind::Trail && Near(fit.target.yaw, 1.0f),
		"a breadcrumb the car stood on beats unknown sloped ground, facing the way it was driven");

	World far;
	far.ground = [&](const Candidate& c, Fit&) {
		return c.kind == Kind::Ring && Radius(far, c) > 1900;
	};
	Check(far.Find(chosen, fit, stats) && Near(Radius(far, chosen), 2000),
		"cluttered ground is searched all the way out to the last ring");

	World turned;
	turned.ground = [&](const Candidate& c, Fit&) {
		return c.kind == Kind::Ring && HeadingGap(c.at.yaw, turned.origin.yaw) > 1;
	};
	Check(turned.Find(chosen, fit, stats) && HeadingGap(fit.target.yaw, turned.origin.yaw) > 1,
		"a spot that only fits the car turned away from the snag is used turned");

	World seat;
	seat.ground = [](const Candidate& c, Fit& f) {
		f.pitch = c.kind == Kind::Seat ? .1f : 0;
		return true;
	};
	Check(seat.Find(chosen, fit, stats) && chosen.kind == Kind::Seat, "a helpful reseat in place costs no distance");

	World navmesh;
	navmesh.ground = [&](const Candidate& c, Fit& f) {
		f.offNavmesh = c.kind == Kind::Ring && Radius(navmesh, c) < 100;
		return c.kind == Kind::Ring;
	};
	Check(navmesh.Find(chosen, fit, stats) && Near(Radius(navmesh, chosen), 140) && !fit.offNavmesh,
		"ground on the navmesh beats equal ground off it");

	World nothing;
	nothing.ground = [](const Candidate&, Fit&) {
		return false;
	};
	Check(!nothing.Find(chosen, fit, stats) && stats.evaluated == stats.candidates
			&& stats.candidates <= kMaximumCandidates,
		"with nothing clear every candidate is tried once and the search fails");

	World repress;
	repress.ground = [](const Candidate& c, Fit&) {
		return c.kind != Kind::Seat;
	};
	repress.Find(chosen, fit, stats);
	Pose first = fit.target;
	RecoveryPolicy::Committed(repress.state, RecoveryPolicy::Action::Backtrack, repress.origin, first);
	Pose stuck = repress.origin;
	repress.origin = first;
	repress.ground = [](const Candidate&, Fit&) {
		return true;
	};
	Check(repress.Find(chosen, fit, stats) && chosen.kind != Kind::Seat
			&& HorizontalDistance(fit.target, first) >= RecoveryPolicy::kAvoidRadius
			&& HorizontalDistance(fit.target, stuck) >= RecoveryPolicy::kAvoidRadius,
		"a second press moves on, never back to the spot it left or the one it just used");
	repress.state.time += RecoveryPolicy::kAvoidSeconds + 1;
	Check(repress.Find(chosen, fit, stats) && chosen.kind == Kind::Seat, "avoided spots come back after a while");

	World full;
	full.state.count = 8;
	for (unsigned i = 0; i < 8; ++i) full.state.trail[i] = {{full.origin.x + 100 + 125 * i, full.origin.y, full.origin.z, 0}, 0};
	Candidate list[kMaximumCandidates];
	unsigned n = Gather(full.origin, full.bottom, full.state, full, list);
	bool sorted = true;
	for (unsigned i = 1; i < n; ++i) sorted = sorted && list[i - 1].prior <= list[i].prior;
	Check(n <= kMaximumCandidates && sorted, "candidates fit their fixed capacity and are ordered by their bound");
	full.ground = [](const Candidate&, Fit& f) {
		f.pitch = .2f;
		f.roughness = 4;
		f.offNavmesh = true;
		return true;
	};
	full.Find(chosen, fit, stats);
	bool bounded = true;
	for (unsigned i = 0; i < n; ++i) {
		Fit probe;
		probe.target = list[i].at;
		probe.pitch = .2f;
		probe.roughness = 4;
		probe.offNavmesh = true;
		bounded = bounded && list[i].prior <= Cost(list[i], full.origin, probe) + .01f;
		bounded = bounded && Cost(list[i], full.origin, probe) >= stats.cost - kCostTie - .01f;
	}
	Check(bounded, "every bound is below its cost and nothing pruned could have beaten the choice");

	struct Profile { float springDroopF = 30, springDroopR = 30, travelF = 14, travelR = 14; } buggy, legacy;
	legacy.springDroopF = legacy.springDroopR = -1;
	buggy.springDroopR = 24;
	Check(Near(WheelReach(buggy), 24) && Near(WheelReach(legacy), 14),
		"wheel reach is the shorter axle's droop, the travel where a profile has no droop");
	World seatBad;
	Check(SeatHelps(.9f, 0, 0) && SeatHelps(1, 10, 0) && !SeatHelps(1, 2, 0) && !SeatHelps(.9f, 0, 20),
		"a reseat must change attitude or height and never balance on a hump");
	Pose bad{std::nanf(""), 0, 0, 0};
	Check(!Gather(bad, 0, seatBad.state, seatBad, list), "an invalid source yields no candidates");

	std::printf("%u failures\n", failures);
	return failures ? 1 : 0;
}

#include "drivables/SpawnPoints.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

using namespace Drivables::SpawnPoints;

static std::vector<double> s_rolls;
static size_t s_rollAt = 0;

static double NextRoll()
{
	double r = s_rolls.empty() ? 0.0 : s_rolls[s_rollAt % s_rolls.size()];
	s_rollAt++;
	return r;
}

static void Anchors()
{
	const Anchor towns[] = {{0, 0, 1000}, {5000, 0, 300}};
	assert(InAnchor(towns, 2, 0, 0));
	assert(InAnchor(towns, 2, 999.9f, 0));
	assert(!InAnchor(towns, 2, 1000, 0)); //the edge is outside
	assert(!InAnchor(towns, 2, 0, -1000));
	assert(!InAnchor(towns, 2, 1000.1f, 0));
	assert(InAnchor(towns, 2, 707, 707));
	assert(!InAnchor(towns, 2, 708, 708));
	assert(InAnchor(towns, 2, 5000, 299));
	assert(!InAnchor(towns, 2, 5300, 0));
	assert(!InAnchor(towns, 0, 0, 0)); //no anchors loaded refuses nothing
	const Anchor empty[] = {{0, 0, 0}};
	assert(!InAnchor(empty, 1, 0, 0)); //a zero radius holds no point
	//a column whose leader sits outside still loses the follower that lands inside
	const float heading = 0, spacing = 260;
	const float leaderY = 1100;
	assert(!InAnchor(towns, 2, 0, leaderY));
	float followerY = leaderY - cosf(heading) * spacing;
	assert(InAnchor(towns, 2, 0, followerY));
	float secondY = leaderY - cosf(heading) * spacing * 2;
	assert(InAnchor(towns, 2, 0, secondY));
}

static void Exits()
{
	const Anchor towns[] = {{0, 0, 1000}, {2500, 0, 1000}, {0, 0, 0}};
	const float margin = 600;
	//a point outside every anchor stays put, the edge counts as outside
	assert(RayExit(towns, 3, 0, 0, 0, 1, 1700, margin) == 1700);
	assert(RayExit(towns, 3, 0, 0, 0, 1, 1000, margin) == 1000);
	//from the centre the ray leaves by the radius plus the margin
	assert(fabsf(RayExit(towns, 3, 0, 0, 0, 1, 700, margin) - 1600) < 0.01f);
	//an off-centre origin leaves along its own spoke, not radially
	float t = RayExit(towns, 1, 600, 0, 0, 1, 100, margin);
	assert(fabsf(t - sqrtf(1600 * 1600 - 600 * 600)) < 0.5f && !InAnchor(towns, 1, 600, t));
	//a ray leaving one town into the next is carried past both
	t = RayExit(towns, 3, 0, 0, 1, 0, 500, margin);
	assert(fabsf(t - 4100) < 0.01f && !InAnchor(towns, 3, t, 0));
	//no anchors moves nothing
	assert(RayExit(towns, 0, 0, 0, 1, 0, 500, margin) == 500);
}

static void Bands()
{
	const Marker listed[] = {
		{799, 0, 0, 0}, //short of the band
		{800, 0, 0, 0.5f}, //on the inner edge, kept
		{0, 3000, 0, 1}, //inside
		{-5000, 0, 0, 2}, //on the outer edge, kept
		{5001, 0, 0, 3}, //past the reach
		{NAN, 0, 0, 0}, //never kept
	};
	Marker out[kMaxMarkers];
	s_rolls = {0.0};
	uint32_t n = Band(listed, 6, 0, 0, 800, 5000, NextRoll, out, kMaxMarkers);
	assert(n == 3);
	std::set<float> headings;
	for (uint32_t i = 0; i < n; i++) headings.insert(out[i].heading);
	assert(headings == std::set<float>({0.5f, 1, 2}));
	//a roll of 0 always swaps the last with the first
	assert(out[0].heading == 1 && out[1].heading == 2 && out[2].heading == 0.5f);
	//the band is measured from the player, not the origin
	n = Band(listed, 6, 4000, 0, 800, 1500, NextRoll, out, kMaxMarkers);
	assert(n == 1 && out[0].heading == 3);
	//the output never overflows
	n = Band(listed, 6, 0, 0, 0, 1e9f, NextRoll, out, 2);
	assert(n == 2);
	//every order is reachable, the shuffle is not the list order every time
	std::set<std::vector<float>> orders;
	const double rolls[] = {0.0, 0.34, 0.67, 0.99};
	for (double a : rolls)
		for (double b : rolls) {
			s_rolls = {a, b};
			s_rollAt = 0;
			uint32_t got = Band(listed, 6, 0, 0, 800, 5000, NextRoll, out, kMaxMarkers);
			assert(got == 3);
			orders.insert({out[0].heading, out[1].heading, out[2].heading});
		}
	assert(orders.size() == 6);
	//rolls out of range stay inside the list
	s_rolls = {1.0, -2.0, NAN};
	s_rollAt = 0;
	assert(Band(listed, 6, 0, 0, 800, 5000, NextRoll, out, kMaxMarkers) == 3);
}

struct Script {
	std::set<int> inView, unsafe, refused, failed;
	std::vector<int> placedTried;
};

static int32_t Run(const Script& script, uint32_t count, Tally& tally, std::vector<int>* tried = nullptr)
{
	Marker markers[kMaxMarkers];
	for (uint32_t i = 0; i < count; i++) markers[i] = {(float)i, 0, 0, 0};
	auto inView = [&](const Marker& m) {
		return script.inView.count((int)m.x) > 0;
	};
	auto unsafe = [&](const Marker& m, const char** why) {
		if (!script.unsafe.count((int)m.x)) return false;
		*why = "town";
		return true;
	};
	auto place = [&](const Marker& m) {
		if (tried) tried->push_back((int)m.x);
		if (script.failed.count((int)m.x)) return kFailed;
		return script.refused.count((int)m.x) ? kRefused : kPlaced;
	};
	return FirstPlaced(markers, count, inView, unsafe, place, tally);
}

static void Searches()
{
	//the first marker that is hidden, safe and holds its footprint wins, the rest are never placed
	{
		Tally tally;
		std::vector<int> tried;
		Script script;
		script.inView = {0};
		script.unsafe = {1};
		script.refused = {2};
		assert(Run(script, 5, tally, &tried) == 3);
		assert(tried == std::vector<int>({2, 3}));
		assert(tally.tried == 4 && tally.inView == 1 && tally.unsafe == 1 && tally.refused == 1);
		assert(!strcmp(tally.unsafeWhy, "town"));
		assert(!strcmp(Describe(tally), "4 markers, 1 in view, 1 unsafe (town), 1 refused at the footprint"));
	}
	//a marker in view is never placed, nor one that is unsafe
	{
		Tally tally;
		std::vector<int> tried;
		Script script;
		script.inView = {0, 1};
		script.unsafe = {2};
		assert(Run(script, 3, tally, &tried) == -1);
		assert(tried.empty());
		assert(tally.tried == 3 && tally.inView == 2 && tally.unsafe == 1 && tally.refused == 0);
	}
	//every footprint refused: the search ends empty, the caller waits like the road search
	{
		Tally tally;
		Script script;
		script.refused = {0, 1, 2};
		assert(Run(script, 3, tally) == -1);
		assert(tally.refused == 3);
		assert(!strcmp(Describe(tally), "3 markers, 0 in view, 0 unsafe, 3 refused at the footprint"));
	}
	//a ride that fails outright stops the search, another marker would only fail the same way
	{
		Tally tally;
		std::vector<int> tried;
		Script script;
		script.failed = {0};
		assert(Run(script, 3, tally, &tried) == -1);
		assert(tried == std::vector<int>({0}) && tally.tried == 1);
	}
	//no marker in the band
	{
		Tally tally;
		assert(Run(Script(), 0, tally) == -1);
		assert(!strcmp(Describe(tally), "no marker within reach"));
	}
}

int main()
{
	Anchors();
	Exits();
	Bands();
	Searches();
	puts("town anchors: anchor edges, ray exits, marker band and shuffle, marker search refusals passed");
	return 0;
}

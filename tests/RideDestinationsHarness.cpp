#include "drivables/RideDestinations.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <set>

using namespace Drivables;
using namespace Drivables::RideDestinations;

static const SpawnPoints::Anchor kTowns[] = {
	{0, 0, 3000}, //a town round the first place
	{40000, 0, 6000}, //a wide town round the second
	{40500, 0, 1000}, //a market inside the wide town
};

static void Resolving()
{
	//an anchored place is reached at its anchor's edge plus the margin, measured from the anchor's centre
	Destination town = Resolve({1, 800, -200, 50}, kTowns, 3);
	assert(town.refID == 1 && town.x == 0 && town.y == 0 && town.z == 50);
	assert(town.radius == 3000 + kArrivalMargin);
	//the widest anchor holding the place wins, so the rider parks outside every town round it
	Destination wide = Resolve({2, 40500, 0, 0}, kTowns, 3);
	assert(wide.x == 40000 && wide.radius == 6000 + kArrivalMargin);
	//a place on an anchor's edge belongs to it
	Destination edge = Resolve({3, 3000, 0, 0}, kTowns, 3);
	assert(edge.x == 0 && edge.radius == 3000 + kArrivalMargin);
	//a place no anchor holds is reached at the unanchored radius round itself
	Destination lone = Resolve({4, 90000, 5000, 7}, kTowns, 3);
	assert(lone.x == 90000 && lone.y == 5000 && lone.radius == kUnanchoredArrival);
	Destination bare = Resolve({5, 0, 0, 0}, kTowns, 0);
	assert(bare.radius == kUnanchoredArrival);
}

static void Arrival()
{
	Destination town = Resolve({1, 0, 0, 0}, kTowns, 3);
	float edge = 3000 + kArrivalMargin;
	assert(!Arrived(town, 0, edge + 1)); //short of the edge still rides
	assert(Arrived(town, 0, edge)); //the edge is arrival
	assert(Arrived(town, edge * 0.7f, edge * 0.7f));
	//the rider stops outside the town itself
	assert(edge > kTowns[0].radius && !SpawnPoints::InAnchor(kTowns, 3, 0, edge));
	//an unbound destination is never reached
	Destination none;
	assert(!Arrived(none, 0, 0));
	//the same radius steers the ride and decides arrival, so a ride holding at the edge always dismounts
	assert(Arrived(town, 0, town.radius - 0.01f));
}

static void Picking()
{
	const Place places[] = {{1, 0, 0, 0}, {2, 40500, 0, 0}, {3, 90000, 0, 0}};
	Destination out;
	//a spawn point inside a destination's arrival radius excludes it, the draw runs over the rest
	float x = 0, y = 3000 + kArrivalMargin - 10;
	std::set<uint32_t> seen;
	for (double roll : {0.0, 0.25, 0.49, 0.5, 0.75, 0.999}) {
		assert(Pick(places, 3, kTowns, 3, x, y, roll, &out));
		assert(out.refID != 1);
		seen.insert(out.refID);
	}
	assert(seen == (std::set<uint32_t>{2, 3}));
	assert(Pick(places, 3, kTowns, 3, x, y, 0.0, &out) && out.refID == 2);
	assert(Pick(places, 3, kTowns, 3, x, y, 0.999, &out) && out.refID == 3);
	//just past the arrival edge every place is open
	seen.clear();
	for (double roll : {0.0, 0.34, 0.67, 0.99}) {
		assert(Pick(places, 3, kTowns, 3, 0, 3000 + kArrivalMargin + 10, roll, &out));
		seen.insert(out.refID);
	}
	assert(seen.size() == 3);
	//the wide town excludes the market inside it as well
	assert(Pick(places, 3, kTowns, 3, 34000, 0, 0.0, &out) && out.refID != 2);
	//rolls outside [0, 1) and a non finite place never escape the open set
	assert(Pick(places, 3, kTowns, 3, x, y, -1.0, &out) && out.refID == 2);
	assert(Pick(places, 3, kTowns, 3, x, y, 7.0, &out) && out.refID == 2);
	const Place broken[] = {{9, NAN, 0, 0}, {0, 500, 500, 0}, {3, 90000, 0, 0}};
	assert(Pick(broken, 3, kTowns, 3, x, y, 0.0, &out) && out.refID == 3);
	//a spawn inside every arrival radius, or no places at all, binds nothing and the package decides
	const Place only[] = {{1, 0, 0, 0}};
	out = Destination();
	assert(!Pick(only, 1, kTowns, 3, 0, 0, 0.5, &out) && out.refID == 0);
	assert(!Pick(places, 0, kTowns, 3, 0, 0, 0.5, &out));
	//more places than the table holds are cut at the table, never overrun
	Place many[kMaxPlaces + 8];
	for (uint32_t i = 0; i < kMaxPlaces + 8; i++) many[i] = {i + 1, 100000.0f + i * 10, 0, 0};
	assert(Pick(many, kMaxPlaces + 8, kTowns, 3, 0, 0, 0.999, &out) && out.refID == kMaxPlaces);
}

int main()
{
	Resolving();
	Arrival();
	Picking();
	puts("ride destinations: anchor edge resolution, arrival, exclusion of the spawn's own destination");
	return 0;
}

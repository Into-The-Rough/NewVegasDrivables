#include "../dynamics/DriverModel.h"
#include "../dynamics/MineKeepOut.h"
#include "../src/LaneDrive.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace Lanes;

static const char* kRoadFolder = "config/drivables/patrols/falloutnv_esm-0DA726/";

//a straight road north along x = 0, a node every spacing units, its reach either side by y
template<class Width>
static Road Straight(float length, Width width, float spacing = 100)
{
	Road road;
	for (float y = 0; y <= length + .5f; y += spacing) {
		Node node;
		node.point = {0, y, 0};
		width(y, node.left, node.right);
		road.nodes.push_back(node);
	}
	assert(!Prepare(road));
	return road;
}

static Road Even(float length, float halfWidth)
{
	return Straight(length, [&](float, float& l, float& r) { l = r = halfWidth; });
}

//300 either side, 150 over [from, to]
static Road Narrowed(float length, float from, float to)
{
	return Straight(length, [&](float y, float& l, float& r) { l = r = y >= from && y <= to ? 150.0f : 300.0f; });
}

static Road Load(const char* name)
{
	std::ifstream file(std::string(kRoadFolder) + name);
	assert(file.good());
	std::stringstream text;
	text << file.rdbuf();
	Road road;
	assert(Parse(text.str().c_str(), road));
	assert(!Prepare(road));
	return road;
}

static Footprint Wreck(float x, float y)
{
	Footprint f;
	f.x = x;
	f.y = y;
	f.z = 50;
	f.yaw = 1.5707963f;
	f.minX = -277;
	f.maxX = 277;
	f.minY = -102;
	f.maxY = 106;
	f.minZ = -58;
	f.maxZ = 48;
	f.ref = 0x161CAD;
	return f;
}

static Footprint Box(float x, float y, float halfX, float halfY, uint32_t ref)
{
	Footprint f;
	f.x = x;
	f.y = y;
	f.z = 0;
	f.minX = -halfX;
	f.maxX = halfX;
	f.minY = -halfY;
	f.maxY = halfY;
	f.minZ = 0;
	f.maxZ = 100;
	f.ref = ref;
	return f;
}

//the game's horse as its profile measures it from its skeleton: half width, ahead and behind
constexpr float kHorseHalf = 40, kHorseFront = 107, kHorseRear = 57;

static Ride Make(const Road& road, uint32_t id, uint8_t direction, float along, float speed, bool controlled = true)
{
	Ride ride;
	ride.id = id;
	ride.direction = direction;
	ride.along = along;
	ride.across = Lane(road, along, direction, ride.halfWidth);
	ride.speed = speed;
	ride.cruise = 8;
	ride.controlled = controlled;
	ride.kind = KindOf(ride.halfWidth, false);
	return ride;
}

constexpr float kParkedSpeedTest = .5f;
constexpr float kReverseGapTest = 150.0f;

static bool Near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

//rides move along their roads as their plans say, frozen ones stay put
struct Sim {
	const Road* road = nullptr;
	uint32_t roadCount = 1;
	const Link* links = nullptr;
	uint32_t linkCount = 0;
	std::vector<Blocker> blockers;
	std::vector<std::vector<Blocker>> perRoad;
	std::vector<Ride> rides;
	std::vector<bool> frozen;
	State state;
	std::vector<Plan> plans;
	bool pureIdm = false;

	void Add(const Ride& ride, bool fixed = false)
	{
		rides.push_back(ride);
		frozen.push_back(fixed);
	}

	Ride* Get(uint32_t id)
	{
		for (Ride& r : rides)
			if (r.id == id) return &r;
		return nullptr;
	}

	const Plan& PlanOf(uint32_t id)
	{
		const Plan* p = Find(plans, id);
		assert(p);
		return *p;
	}

	void Tick(float dt)
	{
		Input in;
		perRoad.assign(roadCount, {});
		perRoad[0] = blockers;
		in.roads = road;
		in.roadCount = roadCount;
		in.blockers = perRoad.data();
		in.links = links;
		in.linkCount = linkCount;
		in.rides = rides.data();
		in.rideCount = uint32_t(rides.size());
		in.dt = dt;
		Step(state, in, plans);
		for (size_t i = 0; i < rides.size(); ++i) {
			Ride& r = rides[i];
			if (frozen[i]) continue;
			if (r.controlled) {
				const Plan& p = PlanOf(r.id);
				if (p.reverse) r.speed = (std::max)(-kReversePace, r.speed - r.braking * dt);
				else if (pureIdm) r.speed = p.speed == 0 ? (std::max)(0.0f, r.speed - r.braking * dt) : (std::max)(0.0f, r.speed + p.accel * dt);
				else {
					float target = p.speed;
					r.speed += (std::max)(-r.braking * dt, (std::min)(r.accel * dt, target - r.speed));
				}
			}
			r.along += (r.direction ? -1 : 1) * r.speed * dt * kUnitsPerMetre;
			//a controlled ride moves along its plan's path as far as it travelled, the rest keep their lane
			if (r.controlled) {
				const Plan& p = PlanOf(r.id);
				float t = (std::min)(1.0f, std::fabs(r.speed) * dt * kUnitsPerMetre / (std::max)(1.0f, p.profileStep));
				r.across = p.lateral[0] + (p.lateral[1] - p.lateral[0]) * t;
			} else r.across = Lane(road[r.road], r.along, r.direction, r.halfWidth);
		}
	}
};

static void TestParse()
{
	Road road;
	const char* seven = "# a road\n0 0 0 200 80 20 1\n0 100 0 200 80 20 0 # trailing\n\n0 200 0 150 80 15 1\n";
	assert(Parse(seven, road));
	assert(road.nodes.size() == 3 && road.nodes[0].left == 200 && road.nodes[0].right == 200);
	assert(!road.nodes[1].passing && road.nodes[2].speedLimit == 15 && road.nodes[2].left == 150);
	assert(!road.ready && !Prepare(road) && road.ready && Near(road.length, 200, .01f));
	const char* eight = "0 0 0 120 250 80 20 1\n0 100 0 130 260 70 18 0\n";
	assert(Parse(eight, road));
	assert(road.nodes[0].left == 120 && road.nodes[0].right == 250 && road.nodes[1].heightTolerance == 70 && road.nodes[1].speedLimit == 18);
	assert(!Prepare(road));
	//the 7 and 8 column forms carry no carriageway: a side's is its reach less the bake's verge of 128, never under 128 nor
	//past the reach
	assert(Parse(seven, road) && !Prepare(road) && road.nodes[0].pavedLeft == 128 && road.nodes[0].pavedRight == 128 && road.nodes[2].pavedLeft == 128);
	assert(Parse("0 0 0 120 500 80 20 1\n0 100 0 300 384 80 20 1\n", road) && !Prepare(road));
	assert(road.nodes[0].pavedLeft == 120 && road.nodes[0].pavedRight == 372 && road.nodes[1].pavedLeft == 172 && road.nodes[1].pavedRight == 256);
	//10 columns: the 8 and the carriageway's edge either side, never past the reach once prepared
	const char* ten = "0 0 0 300 400 80 20 1 200 260\n0 100 0 300 400 70 18 0 210 500 # wider than its reach\n";
	assert(Parse(ten, road) && road.nodes[0].pavedLeft == 200 && road.nodes[0].pavedRight == 260 && road.nodes[1].pavedRight == 500);
	assert(!road.nodes[1].passing && road.nodes[1].heightTolerance == 70 && road.nodes[1].speedLimit == 18);
	assert(!Prepare(road) && road.nodes[1].pavedLeft == 210 && road.nodes[1].pavedRight == 400);
	Station st = At(road, 50);
	assert(Near(st.pavedLeft, 205, .01f) && Near(st.pavedRight, 330, .01f) && Near(st.left, 300, .01f));
	assert(!Parse("0 0 0 300 400 80 20 1 200\n0 100 0 300 400 80 20 1 200\n", road));
	assert(!Parse("0 0 0 300 400 80 20 1 200 260 9\n0 100 0 300 400 80 20 1 200 260 9\n", road));
	//an unmeasured side has no carriageway of its own, in any form: the narrower of its measured neighbours' along the road
	const char* unmeasured8 = "0 0 0 300 400 80 20 1\n0 100 0 300 988 80 20 1\n0 200 0 300 988 80 20 1\n0 300 0 300 500 80 20 1\n";
	assert(Parse(unmeasured8, road) && !Prepare(road));
	assert(road.nodes[1].pavedRight == 272 && road.nodes[2].pavedRight == 272 && road.nodes[1].right < 500 && road.nodes[1].pavedLeft == 172);
	const char* unmeasured10 = "0 0 0 300 400 80 20 1 300 230\n0 100 0 300 988 80 20 1 300 900\n0 200 0 300 500 80 20 1 300 480\n";
	assert(Parse(unmeasured10, road) && !Prepare(road) && road.nodes[1].pavedRight == 230 && Near(road.nodes[1].right, 450, .01f));
	//a node given no carriageway reads its reach as one
	Road given = Even(1000, 300);
	assert(given.nodes[3].pavedLeft == 300 && given.nodes[3].pavedRight == 300);
	assert(!Parse("0 0 0 1 2\n0 1 0 1 2\n", road));
	assert(!Parse("0 0 0 200 80 20 1\n", road));
	assert(Parse("0 0 0 200 80 20 1\n0 5 0 200 80 20 1\n", road));
	const char* why = Prepare(road);
	assert(why && std::string(why) == "point spacing" && !road.ready);
	assert(Parse("0 0 0 200 80 20 1\n0 600 0 200 80 20 1\n", road) && Prepare(road));

	//two narrow runs closer than the merge gap once padded join, a third far off stays apart
	Road narrow = Straight(7000, [](float y, float& l, float& r) {
		bool tight = (y >= 2000 && y <= 2200) || (y >= 2900 && y <= 3000) || (y >= 5000 && y <= 5000);
		l = r = tight ? 150.0f : 300.0f;
	});
	assert(narrow.narrow.size() == 2);
	float pad = 2 * narrow.trafficHalfWidth + 150;
	assert(Near(narrow.narrow[0].begin, 1963.3f - pad, 1) && Near(narrow.narrow[0].end, 3036.7f + pad, 1));
	assert(Near(narrow.narrow[1].begin, 4963.3f - pad, 1) && Near(narrow.narrow[1].end, 5036.7f + pad, 1));
	assert(Even(3000, 300).narrow.empty());
}

//a road that turns by the angle given over a few nodes between two straights, its reach either side even
static Road Bent(float turn, float halfWidth, uint32_t nodes = 3)
{
	Road road;
	float x = 0, y = 0, heading = 0;
	auto add = [&]() {
		Node node;
		node.point = {x, y, 0};
		node.left = node.right = halfWidth;
		road.nodes.push_back(node);
	};
	for (int i = 0; i < 30; ++i) {
		add();
		y += 100;
	}
	for (uint32_t i = 0; i < nodes; ++i) {
		add();
		heading += turn / nodes;
		x += std::sin(heading) * 100;
		y += std::cos(heading) * 100;
	}
	for (int i = 0; i < 30; ++i) {
		add();
		x += std::sin(heading) * 100;
		y += std::cos(heading) * 100;
	}
	assert(!Prepare(road));
	return road;
}

static void TestBendSections()
{
	//a sixty degree kink over three nodes, radius well under a car's lock: single file for a lock bound body, with the run out
	//past it on the forward way's side since the forward way turns right, nothing for bikes and horses, nothing on a gentle bend
	Road kink = Bent(1.05f, 450);
	assert(Bend(kink, 1000) == 0 && Bend(kink, 3150) > .8f && Bend(kink, 3150) < 1.3f);
	std::vector<Narrow> narrows;
	DetectNarrows(kink, nullptr, 87, 87, 720, narrows);
	assert(narrows.size() == 1 && narrows[0].baked && narrows[0].bendOnly && narrows[0].bend > .8f);
	assert(narrows[0].begin < 3000 && narrows[0].begin > 3150 - kKinkLeadIn - 400 && narrows[0].end > 3150 + kKinkRunOut - 100 && narrows[0].end < 3150 + kKinkRunOut + 400);
	//a width narrow is single file for everyone
	DetectNarrows(Narrowed(6000, 2500, 3500), nullptr, 87, 87, 720, narrows);
	assert(narrows.size() == 1 && !narrows[0].bendOnly);
	DetectNarrows(kink, nullptr, 87, 87, 0, narrows);
	assert(narrows.empty());
	Road left = Bent(-1.05f, 450);
	DetectNarrows(left, nullptr, 87, 87, 720, narrows);
	assert(narrows.size() == 1 && narrows[0].begin < 3150 - kKinkRunOut + 100 && narrows[0].end < 3150 + kKinkLeadIn + 400);
	Road gentle = Bent(.3f, 450, 6);
	DetectNarrows(gentle, nullptr, 87, 87, 720, narrows);
	assert(narrows.empty());
	assert(Swing(1.05f, 720) > kSwingSingle && Swing(.3f, 720) < kSwingSingle && Swing(1.05f, 100) == 0);
}

static void TestLanes()
{
	auto road = [](float left, float right) {
		return Straight(1000, [&](float, float& l, float& r) { l = left, r = right; });
	};
	Road wide = road(300, 300);
	assert(Near(Lane(wide, 500, 0, 90), 90 + kCentreGap, .01f));
	assert(Near(Lane(wide, 500, 1, 90), -(90 + kCentreGap), .01f));
	assert(Near(Lane(wide, 500, 0, 40), kLaneOffset, .01f));
	//its own side too narrow: slides toward and past the centre, still inside the road
	Road tight = road(300, 150);
	float o = Lane(tight, 500, 0, 90);
	assert(Near(o, 150 - 90 - kEdge, .01f) && o + 90 <= 150 - kEdge + .01f);
	//the other way moves over to leave it room, the two bodies kPassGap apart
	assert(Lane(tight, 500, 0, 90) - Lane(tight, 500, 1, 90) >= 2 * 90 + kPassGap - .01f && Lane(tight, 500, 1, 90) - 90 >= -300 + kEdge - .01f);
	//a bake's per side minimum against a wide other side: two lanes fit and are placed apart, nothing judged narrow
	Road lopsided = Straight(1000, [&](float, float& l, float& r) { l = 132.6f, r = 600; });
	lopsided.trafficHalfWidth = 122.6f;
	assert(!Prepare(lopsided) && lopsided.narrow.empty());
	for (float along = 0; along <= 1000; along += 50) {
		float a = Lane(lopsided, along, 0, 122.6f), b = Lane(lopsided, along, 1, 122.6f);
		assert(a - b >= 2 * 122.6f + kPassGap - .01f && b - 122.6f >= -132.6f + kEdge - .01f && a + 122.6f <= 600 - kEdge + .01f);
	}
	//where both do not fit at the traffic width the stretch is narrow
	Road squeezed = Straight(1000, [&](float, float& l, float& r) { l = 132.6f, r = 380; });
	squeezed.trafficHalfWidth = 122.6f;
	assert(!Prepare(squeezed) && squeezed.narrow.size() == 1);
	Road tighter = road(300, 80);
	o = Lane(tighter, 500, 0, 90);
	assert(o < 0 && Near(o + 90, 80 - kEdge, .01f));
	//too narrow for edge margins: the road's middle
	assert(Near(Lane(road(100, 100), 500, 0, 90), 0, .01f));
	assert(Near(Lane(road(140, 60), 500, 0, 90), -40, .01f));
	assert(Near(Lane(road(140, 60), 500, 1, 90), -40, .01f));
	//the driving line keeps to the carriageway, not the reach: a standard 256 paved half inside a verge, wheeled bodies at its
	//middle, a horse 96 out, each body kEdgeKeep inside the paved edge and clear of the centre line, way 1 on its left
	Road verged = Straight(1000, [&](float, float& l, float& r) { l = r = 384; });
	for (Node& n : verged.nodes) {
		n.pavedLeft = 256;
		n.pavedRight = 256;
	}
	assert(!Prepare(verged));
	for (uint8_t d = 0; d < 2; ++d) {
		assert(Near(KeepRight(verged, 500, d, 35, Kind::Bike), 128, .01f) && Near(KeepRight(verged, 500, d, 87.4f, Kind::Car), 128, .01f));
		assert(Near(KeepRight(verged, 500, d, 62.5f, Kind::Horse), 96, .01f));
		for (float w : {35.0f, 45.0f, 62.5f, 87.4f})
			for (Kind kind : {Kind::Bike, Kind::Car, Kind::Horse}) {
				const float lane = KeepRight(verged, 500, d, w, kind);
				assert(lane + w + kEdgeKeep <= 256 + .01f && lane - w >= kCentreKeep - .01f);
			}
	}
	//a half too narrow for the body hugs the paved edge over the centre, every kind alike, the verge never taken
	assert(Near(KeepRight(verged, 500, 0, 122.6f, Kind::Truck), 256 - kEdgeKeep - 122.6f, .01f));
	Road kerbs = Straight(1000, [&](float, float& l, float& r) { l = 600, r = 400; });
	for (Node& n : kerbs.nodes) {
		n.pavedLeft = 700;
		n.pavedRight = 150;
	}
	assert(!Prepare(kerbs) && kerbs.nodes[0].pavedLeft == 600);
	assert(Near(KeepRight(kerbs, 500, 0, 87.4f, Kind::Car), 150 - kEdgeKeep - 87.4f, .01f) && Near(KeepRight(kerbs, 500, 0, 62.5f, Kind::Horse), 150 - kEdgeKeep - 62.5f, .01f));
	//a wide one keeps right no further than kKeepRightMax
	assert(Near(KeepRight(kerbs, 500, 1, 87.4f, Kind::Car), kKeepRightMax, .01f) && Near(KeepRight(kerbs, 500, 1, 62.5f, Kind::Horse), 600 * kHorseLaneShare, .01f));
	//places sit at the lane offset, right of the way
	Point p = Place(wide, 500, 120);
	assert(Near(p.x, 120, .01f) && Near(p.y, 500, .01f));
	assert(Own(wide, 1, 200) == wide.length - 200 && Forward(wide, 1, Own(wide, 1, 200)) == 200);
}

static void TestLocate()
{
	Road hairpin;
	auto add = [&](float x, float y) {
		Node n;
		n.point = {x, y, 0};
		n.left = n.right = 140;
		hairpin.nodes.push_back(n);
	};
	for (float y = 0; y <= 2000; y += 100) add(0, y);
	add(50, 2087);
	add(150, 2120);
	add(250, 2087);
	for (float y = 2000; y >= 0; y -= 100) add(300, y);
	assert(!Prepare(hairpin));
	float legB = hairpin.along[24] + 1000;
	Station s;
	//nearer the other leg, but the hint keeps it on its own
	assert(Locate(hairpin, {200, 1000, 0}, 1000, 400, s));
	assert(Near(s.along, 1000, 1) && Near(s.across, 200, 1));
	assert(Locate(hairpin, {200, 1000, 0}, legB, 400, s));
	assert(Near(s.along, legB, 1) && Near(s.across, 100, 1));
	assert(!Locate(hairpin, {200, 1000, 900}, 1000, 400, s));
	uint8_t direction = 9;
	assert(Find(hairpin, {200, 1000, 0}, 0, 500, s, direction) && direction == 1 && Near(s.along, legB, 1));
	assert(Find(hairpin, {40, 1000, 0}, 0, 500, s, direction) && direction == 0 && Near(s.along, 1000, 1));
	assert(Find(hairpin, {40, 1000, 0}, 3.1f, 500, s, direction) && direction == 1 && Near(s.along, 1000, 1));
	assert(!Find(hairpin, {40, 1000, 0}, 1.5707963f, 500, s, direction));
	//the averaged centre runs through a bend without a jump at its node
	Station a = At(hairpin, hairpin.along[20] - 1), b = At(hairpin, hairpin.along[20] + 1);
	assert(std::hypot(a.centre.x - b.centre.x, a.centre.y - b.centre.y) < 3);
}

static void TestProject()
{
	Road road = Even(3000, 200);
	std::vector<Blocker> out;
	Footprint wreck = Wreck(100, 1500);
	Project(road, &wreck, 1, out);
	assert(out.size() == 1 && out[0].ref == 0x161CAD && out[0].kind == BlockerKind::Static);
	assert(Near(out[0].begin, 1223 - kMargin, 1) && Near(out[0].end, 1777 + kMargin, 1));
	assert(Near(out[0].low, -2 - kMargin, 1) && Near(out[0].high, 206 + kMargin, 1));
	Footprint low = wreck, high = wreck, aside = Wreck(800, 1500);
	low.z = -40;
	high.z = 400;
	Project(road, &low, 1, out);
	assert(out.empty());
	Project(road, &high, 1, out);
	assert(out.empty());
	Project(road, &aside, 1, out);
	assert(out.empty());
	//round 3 I: a post just past the edge is kept, the lane beside it shifts in on its own side
	Road kerbed = Even(3000, 225);
	Footprint post = Box(225 + 20, 1500, 10, 10, 11);
	Project(kerbed, &post, 1, out);
	assert(out.size() == 1 && out[0].low < 225);
	std::vector<Passage> round;
	Passages(kerbed, out, 0, 90, 0, kerbed.length, round);
	//clear of it with the turned body's allowance, which may take it a hair over the centre line
	assert(round.size() == 1 && !round[0].closed && round[0].across + 90 + kPassGap <= out[0].low + .5f && round[0].across > 90 - 20);
	//the same kerb with a verge beyond it the post stands in: the driving line keeps to the carriageway, clear of the post
	Road verged = Even(3000, 225 + 128);
	for (Node& n : verged.nodes) n.pavedLeft = n.pavedRight = 225;
	assert(!Prepare(verged));
	for (float along = 0; along <= verged.length; along += 50) {
		const float lane = KeepRight(verged, along, 0, 90, Kind::Car);
		assert(lane + 90 + kEdgeKeep <= 225 + .01f && lane + 90 < out[0].low && lane - 90 >= kCentreKeep - .01f);
	}
	Footprint pair[2] = {Wreck(100, 1500), Wreck(100, 1900)};
	Project(road, pair, 2, out);
	//two wrecks nose to tail stay two pieces that together span both
	assert(out.size() == 2);
	assert(Near((std::min)(out[0].begin, out[1].begin), 1223 - kMargin, 1) && Near((std::max)(out[0].end, out[1].end), 2177 + kMargin, 1));
	Footprint apart[2] = {Wreck(150, 1500), Wreck(-150, 1500)};
	Project(road, apart, 2, out);
	assert(out.size() == 2);
	//a long box over a bend is cut at the mitre and joined back as one
	Road bend;
	for (int i = 0; i <= 10; ++i) {
		Node n;
		n.point = {0, i * 100.0f, 0};
		n.left = n.right = 200;
		bend.nodes.push_back(n);
	}
	for (int i = 1; i <= 10; ++i) {
		Node n;
		n.point = {i * 70.7f, 1000 + i * 70.7f, 0};
		n.left = n.right = 200;
		bend.nodes.push_back(n);
	}
	assert(!Prepare(bend));
	//a long box along a bend is one or more pieces, each where the box is beside the road, together spanning it
	Footprint long_ = Box(60, 1000, 40, 300, 7);
	Project(bend, &long_, 1, out);
	assert(!out.empty());
	float spanBegin = kFar, spanEnd = -kFar;
	bool holds60 = false;
	for (const Blocker& b : out) {
		spanBegin = (std::min)(spanBegin, b.begin);
		spanEnd = (std::max)(spanEnd, b.end);
		holds60 = holds60 || (b.low < 60 && b.high > 60);
	}
	assert(spanBegin < 1000 - 200 && spanEnd > 1000 + 100 && holds60);
}

//a small static by a sharp kinked bend stays as small as its box, and one off the road makes nothing
static void TestProjectBend()
{
	Road kink;
	auto put = [&](float x, float y) {
		Node n;
		n.point = {x, y, 0};
		n.left = n.right = 300;
		kink.nodes.push_back(n);
	};
	for (float y = 0; y <= 2000; y += 100) put(0, y);
	put(10, 2012);
	put(25, 2015);
	for (int i = 1; i <= 20; ++i) put(25 + .866f * 100 * i, 2015 - .5f * 100 * i);
	assert(!Prepare(kink));
	const float grown = std::hypot(60.0f, 60.0f) + 2 * kMargin + 1;
	std::vector<Blocker> out;
	Footprint outside = Box(-120, 2120, 30, 30, 1), off = Box(-400, 2300, 30, 30, 2), inside = Box(200, 1700, 30, 30, 3);
	Project(kink, &outside, 1, out);
	assert(out.size() == 1 && out[0].high - out[0].low <= grown && out[0].end - out[0].begin <= grown && out[0].high < 0);
	Project(kink, &off, 1, out);
	assert(out.empty());
	Project(kink, &inside, 1, out);
	assert(out.size() == 1 && out[0].high - out[0].low <= grown && out[0].low > -kMargin);
}

static Road Beside(bool reversed, float length)
{
	Road b;
	for (float k = 0; k <= length + .5f; k += 100) {
		Node n;
		n.point = {30, reversed ? length - k : k, 0};
		n.left = n.right = 300;
		b.nodes.push_back(n);
	}
	assert(!Prepare(b) && b.narrow.empty());
	return b;
}

//the widest fDynamicsHalfTrack of a car class profile in the shipped ini
static float WidestCar()
{
	std::ifstream ini("config/NewVegasDrivables.ini");
	assert(ini.good());
	std::string line;
	float track = -1, widest = 0;
	bool car = false;
	auto close = [&]() {
		if (car) widest = (std::max)(widest, track);
		track = -1;
		car = false;
	};
	while (std::getline(ini, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (!line.empty() && line[0] == '[') close();
		else if (line == "sRouteClass=car") car = true;
		else if (line.rfind("fDynamicsHalfTrack=", 0) == 0) track = std::stof(line.substr(19));
	}
	close();
	assert(widest > 60);
	return widest;
}

//every installed patrol road carries its carriageway, and on every one, both ways, every 50 units, each body whose paved half
//holds it keeps right kEdgeKeep inside the paved edge
static void TestInstalledLanes()
{
	const float car = WidestCar();
	uint32_t roads = 0, samples = 0, narrow = 0;
	for (const auto& entry : std::filesystem::directory_iterator(kRoadFolder)) {
		if (entry.path().extension() != ".txt") continue;
		std::ifstream file(entry.path());
		std::string line;
		while (std::getline(file, line) && (line.empty() || line[0] == '#')) {}
		std::istringstream row(line);
		uint32_t columns = 0;
		for (std::string v; row >> v;) ++columns;
		assert(columns == 10);
		Road road = Load(entry.path().filename().string().c_str());
		++roads;
		for (uint8_t d = 0; d < 2; ++d)
			for (float along = 0; along <= road.length; along += 50) {
				const Station st = At(road, along);
				const float paved = d ? st.pavedLeft : st.pavedRight;
				assert(paved <= (d ? st.left : st.right) + .01f);
				for (float w : {35.0f, kHorseHalf, 45.0f, car}) {
					const Kind kind = KindOf(w, w == kHorseHalf);
					const float lane = KeepRight(road, along, d, w, kind);
					++samples;
					if (paved < 2 * w + kEdgeKeep + kCentreKeep) {
						++narrow;
						continue;
					}
					if (lane + w + kEdgeKeep > paved + .01f) {
						std::fprintf(stderr, "%s way %u along %.0f w %.1f lane %.1f paved %.1f\n", entry.path().filename().string().c_str(), d, along, w, lane, paved);
						assert(false);
					}
				}
			}
	}
	assert(roads >= 15);
	printf("installed lanes: %u roads, %u samples keep inside the carriageway, %u where the paved half is narrower than the body, widest car %.1f\n",
		roads, samples - narrow, narrow, car);
}

static void TestLinks()
{
	const float dt = 1.0f / 30;
	Road pair[2] = {Narrowed(10000, 4000, 5000), Beside(true, 10000)};
	std::vector<Link> links;
	Links(pair, 2, links);
	assert(links.size() == 1 && links[0].secondary == 1 && links[0].primary == 0 && links[0].reversed);
	assert(links[0].begin <= 50 && links[0].end >= 9950);
	float pa, pc, sa, sc;
	assert(ToPrimary(links[0], 2500, 100, pa, pc) && Near(pa, 7500, 2) && Near(pc, -70, 2));
	assert(ToSecondary(links[0], pa, pc, sa, sc) && Near(sa, 2500, 2) && Near(sc, 100, 2));
	assert(!ToPrimary(links[0], 10100, 0, pa, pc));
	{
		//one ride on each road meeting at the narrow stretch only the first road knows of: one arbiter, one holds
		Span span = pair[0].narrow[0];
		Sim sim;
		sim.road = pair;
		sim.roadCount = 2;
		sim.links = links.data();
		sim.linkCount = 1;
		sim.Add(Make(pair[0], 1, 0, 1500, 8));
		Ride other = Make(pair[1], 2, 0, 1500, 8);
		other.road = 1;
		sim.Add(other);
		bool waited = false;
		for (int frame = 0; frame < 30 * 90; ++frame) {
			sim.Tick(dt);
			//the stretch is the section the model detects, the road's padded span only brackets it
			assert(sim.state.sections.size() == 1 && sim.state.sections[0].road == 0);
			const Section& sec = sim.state.sections[0];
			assert(sec.begin >= span.begin && sec.end <= span.end);
			const Ride& a = *sim.Get(1);
			const Ride& b = *sim.Get(2);
			float y = 10000 - b.along;
			bool aInside = a.along + a.front > sec.begin && a.along - a.rear < sec.end;
			bool bInside = y + b.rear > sec.begin && y - b.front < sec.end;
			assert(!(aInside && bInside));
			waited = waited || sim.PlanOf(1).wait == Wait::Oncoming || sim.PlanOf(2).wait == Wait::Oncoming;
		}
		assert(waited && sim.Get(1)->along > span.end + 500 && 10000 - sim.Get(2)->along < span.begin - 500);
	}
	{
		//a follower on the second road queues behind a leader on the first where they share tarmac
		Road same[2] = {Even(12000, 300), Beside(false, 12000)};
		std::vector<Link> along;
		Links(same, 2, along);
		assert(along.size() == 1 && !along[0].reversed);
		Sim sim;
		sim.road = same;
		sim.roadCount = 2;
		sim.links = along.data();
		sim.linkCount = 1;
		sim.pureIdm = true;
		sim.Add(Make(same[0], 1, 0, 3000, 3, false));
		Ride follower = Make(same[1], 2, 0, 1000, 8);
		follower.road = 1;
		follower.cruise = 10;
		sim.Add(follower);
		bool followed = false;
		for (int frame = 0; frame < 30 * 40; ++frame) {
			sim.Tick(dt);
			const Ride& l = *sim.Get(1);
			const Ride& f = *sim.Get(2);
			assert(l.along - l.rear - (f.along + f.front) > 100);
			followed = followed || (sim.PlanOf(2).wait == Wait::Leader && sim.PlanOf(2).blocker == 1);
		}
		assert(followed && Near(sim.Get(2)->speed, 3, .3f));
	}
}

static void TestClosedLoop()
{
	Road road = Load("goodsprings-sloan.txt");
	Vehicle vehicle;
	Ride ride;
	ride.id = 1;
	ride.cruise = 10;
	float along = 200;
	Station at = At(road, along);
	Pose pose;
	pose.point = Place(road, along, Lane(road, along, 0, ride.halfWidth));
	pose.heading = at.heading;
	float v = 0, centreClear = kFar, bodyClear = kFar;
	State traffic;
	DriveState drive;
	std::vector<Plan> plans;
	const float dt = 1.0f / 60;
	for (int frame = 0; frame < 60 * 60; ++frame) {
		Station s;
		assert(Locate(road, pose.point, along, 300 + std::fabs(v) * kUnitsPerMetre * dt * 4, s));
		along = s.along;
		pose.point.z = s.centre.z;
		float clear = (std::min)(s.right - s.across, s.left + s.across);
		assert(clear >= 0);
		centreClear = (std::min)(centreClear, clear);
		//the start sits on a corner tighter than the bicycle's turning circle, past it the body stays on the road
		if (frame > 60 * 10) {
			bodyClear = (std::min)(bodyClear, clear - ride.halfWidth);
			assert(clear >= ride.halfWidth);
		}
		ride.along = s.along;
		ride.across = s.across;
		ride.speed = v;
		ride.onRoad = clear >= 0;
		Input in;
		in.roads = &road;
		in.roadCount = 1;
		in.rides = &ride;
		in.rideCount = 1;
		in.dt = dt;
		Step(traffic, in, plans);
		const Plan& plan = *Find(plans, 1);
		Command c = Drive(drive, road, 0, plan, s, pose, v, vehicle, kFar, dt);
		float accel = c.throttle * 2 - c.brake * 4 - c.reverse * 2;
		v += accel * dt;
		if (!c.reverse && v < 0) v = 0;
		float wheel = c.steer * vehicle.steerLimit;
		pose.heading += v * kUnitsPerMetre / vehicle.wheelbase * std::tan(wheel) * dt;
		pose.point.x += std::sin(pose.heading) * v * kUnitsPerMetre * dt;
		pose.point.y += std::cos(pose.heading) * v * kUnitsPerMetre * dt;
	}
	assert(along > 200 + 15000);
	printf("closed loop: %.0f units in 60 s, centre %.0f and body %.0f units inside the edges at worst\n", along - 200, centreClear, bodyClear);
}

//a ride stood for good at a wall across the road turns round where it stands: a three point turn kept to the road and its
//verge, then it drives back the other way with its clocks reset
static void TestTurnBack()
{
	Road road = Even(6000, 350);
	Vehicle vehicle;
	Ride ride = Make(road, 1, 0, 1000, 0);
	Blocker wall;
	wall.begin = 3000 - kMargin;
	wall.end = 3100 + kMargin;
	wall.low = -400;
	wall.high = 400;
	wall.ref = 7;
	std::vector<Blocker> blockers{wall};
	float along = ride.along;
	Pose pose;
	pose.point = Place(road, along, ride.across);
	pose.heading = At(road, along).heading;
	float v = 0, centreClear = kFar, turnedAt = -1, stoodAt = -1, backAlong = 0;
	uint8_t direction = 0;
	uint32_t legs = 0;
	State traffic;
	DriveState drive;
	std::vector<Plan> plans;
	const float dt = 1.0f / 60;
	for (int frame = 0; frame < 60 * 240; ++frame) {
		const float time = frame * dt;
		Station s;
		assert(Locate(road, pose.point, along, 600, s));
		along = s.along;
		pose.point.z = s.centre.z;
		float way = s.heading + (direction ? kPi : 0.0f);
		ride.direction = direction;
		ride.along = s.along;
		ride.across = s.across;
		ride.speed = v * std::cos(pose.heading - way);
		ride.yaw = std::remainder(pose.heading - way, 2 * kPi);
		ride.onRoad = s.across <= s.right && s.across >= -s.left;
		Input in;
		in.roads = &road;
		in.roadCount = 1;
		in.blockers = &blockers;
		in.rides = &ride;
		in.rideCount = 1;
		in.dt = dt;
		Step(traffic, in, plans);
		const Plan& plan = *Find(plans, 1);
		if (stoodAt < 0 && plan.wait == Wait::Closed && std::fabs(v) < .1f) stoodAt = time;
		//the wall stands across the road and the sweep sees it, as the engine's does: the room from the leading face to it the way the
		//body moves, judged from the aim before the drive
		DriveState aimState = drive;
		Command aim = Drive(aimState, road, direction, plan, s, pose, v, vehicle, kFar, dt);
		float motion = std::cos(pose.heading) * (aim.backing ? -1.0f : 1.0f);
		float face = pose.point.y + std::cos(pose.heading) * (aim.backing ? -vehicle.rear : vehicle.front);
		float swept = motion > .05f ? (std::max)(0.0f, (wall.begin + kMargin - face) / motion) : kFar;
		Command c = Drive(drive, road, direction, plan, s, pose, v, vehicle, swept, dt);
		assert(c.turn != Turn::Failed);
		assert(pose.point.y + (std::max)(vehicle.front, vehicle.rear) < wall.begin + kMargin);
		if (c.turn == Turn::Turning) {
			centreClear = (std::min)(centreClear, (std::min)(s.right - s.across, s.left + s.across));
			legs = drive.legs;
		}
		if (c.turn == Turn::Turned && turnedAt < 0) {
			turnedAt = time;
			direction = 1;
			backAlong = along;
		}
		if (turnedAt >= 0 && time > turnedAt + 2) assert(plan.recovery == Recovery::None && !plan.reverse);
		if (turnedAt >= 0 && time > turnedAt + 60) break;
		float push = c.throttle * 2 - c.reverse * 2, brake = c.brake * 4, a = push;
		if (v > 0) a -= brake;
		else if (v < 0) a += brake;
		else if (std::fabs(push) <= brake) a = 0;
		float next = v + a * dt;
		if (v != 0 && (next > 0) != (v > 0)) next = 0;
		v = next;
		float wheel = c.steer * vehicle.steerLimit;
		pose.heading += v * kUnitsPerMetre / vehicle.wheelbase * std::tan(wheel) * dt;
		pose.point.x += std::sin(pose.heading) * v * kUnitsPerMetre * dt;
		pose.point.y += std::cos(pose.heading) * v * kUnitsPerMetre * dt;
	}
	assert(stoodAt >= 0 && turnedAt > stoodAt);
	assert(centreClear > -kVerge * .5f);
	assert(backAlong - along > 1500);
	printf("turn back: stood at %.0f s, turned in %u legs by %.0f s with the centre %.0f inside the edges at worst, %.0f units back in 60 s\n", stoodAt, legs,
		turnedAt, centreClear, backAlong - along);
}

//no ride is ever told to stand with nothing physical named as the reason
static void AssertExplained(const Sim& sim) { assert(sim.state.unexplained == 0); }

//the in-game case: FF0021EA stood for good on open road, a wall reported 600 ahead where nothing stood
static void TestOpenRoadNeverStops()
{
	Road road = Load("primm-outpost.txt");
	road.trafficHalfWidth = 87.4f;
	assert(!Prepare(road));
	//the statics round there as the game sliced them, forward along and across
	auto block = [](float begin, float end, float low, float high, uint32_t ref) {
		Blocker b;
		b.begin = begin - kMargin;
		b.end = end + kMargin;
		b.low = low - kMargin;
		b.high = high + kMargin;
		b.ref = ref;
		return b;
	};
	Sim sim;
	sim.road = &road;
	sim.blockers = {block(50428, 50565, -771, -585, 0x162379), block(50411, 50596, -651, -382, 0x16238B), block(49284, 50001, -263, -73, 0x161CAF),
		block(49464, 49830, 346, 573, 0x161C93), block(49807, 50113, 455, 845, 0x161C92), block(49678, 49981, 534, 1021, 0x161C91),
		block(48398, 48460, 387, 538, 0x16916E), block(48490, 48556, 575, 726, 0x16916E), block(47755, 48369, 79, 438, 0x161CB0)};
	Ride car = Make(road, 1, 1, road.length - 15300, 0);
	car.across = -106;
	sim.Add(car);
	float start = sim.Get(1)->along;
	for (int frame = 0; frame < 30 * 40; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		assert(sim.PlanOf(1).wait != Wait::Oncoming && sim.PlanOf(1).recovery == Recovery::None);
	}
	//it drove on through the wrecks, way 1 runs down the forward along
	assert(start - sim.Get(1)->along > 4000);
	printf("open road: FF0021EA's stretch driven %.0f units in 40 s with no stop\n", start - sim.Get(1)->along);
}

//two oncoming cars on a two lane road keep right and pass, nobody waits, nobody backs
static void TestOncomingPass()
{
	Road road = Even(8000, 350);
	Sim sim;
	sim.road = &road;
	sim.Add(Make(road, 1, 0, 1000, 8));
	sim.Add(Make(road, 2, 1, 7000, 8));
	for (int frame = 0; frame < 30 * 60; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		assert(!sim.PlanOf(1).reverse && !sim.PlanOf(2).reverse);
		const Ride& a = *sim.Get(1);
		const Ride& b = *sim.Get(2);
		if (std::fabs(a.along - b.along) < a.front + b.front) assert(std::fabs(a.across - b.across) >= a.halfWidth + b.halfWidth);
	}
	assert(sim.Get(1)->along > 7000 && sim.Get(2)->along < 1000);
	puts("oncoming: two cars keep right and pass without waiting or backing");
}

//a car behind a slower one follows at a gap and never touches it
static void TestFollow()
{
	Road road = Even(20000, 350);
	Sim sim;
	sim.road = &road;
	Ride slow = Make(road, 1, 0, 3000, 3, false);
	sim.Add(slow);
	sim.Add(Make(road, 2, 0, 1000, 8));
	for (int frame = 0; frame < 30 * 60; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const Ride& l = *sim.Get(1);
		const Ride& f = *sim.Get(2);
		assert(l.along - l.rear - (f.along + f.front) > 50);
	}
	assert(sim.PlanOf(2).wait == Wait::Leader && sim.PlanOf(2).blocker == 1 && Near(sim.Get(2)->speed, 3, .4f));
	puts("follow: a car keeps its gap behind a slower one");
}

//a car parked in the lane is driven round once it has stood, the oncoming lane being free
static void TestPassParked()
{
	Road road = Even(10000, 350);
	Sim sim;
	sim.road = &road;
	sim.Add(Make(road, 1, 0, 4000, 0, false), true);
	sim.Add(Make(road, 2, 0, 1000, 8));
	for (int frame = 0; frame < 30 * 40; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const Ride& p = *sim.Get(1);
		const Ride& c = *sim.Get(2);
		if (std::fabs(p.along - c.along) < p.front + c.front) assert(std::fabs(p.across - c.across) >= p.halfWidth + c.halfWidth);
	}
	assert(sim.Get(2)->along > 4500);
	puts("parked: a car is driven round once it has stood in the lane");
}

//a driven ride stood in a road one ride wide with another come up behind it: the one behind waits, it never backs off its leader
static void TestQueueStands()
{
	Road road = Even(10000, 150);
	Sim sim;
	sim.road = &road;
	Ride lead = Make(road, 1, 0, 4000, 0);
	lead.cruise = 0;
	sim.Add(lead);
	sim.Add(Make(road, 2, 0, 1000, 8));
	bool closed = false;
	for (int frame = 0; frame < 30 * 240; ++frame) {
		sim.Tick(1.0f / 30);
		const Ride& l = *sim.Get(1);
		const Ride& f = *sim.Get(2);
		closed = closed || l.along - l.rear - (f.along + f.front) < 400;
		assert(!sim.PlanOf(2).reverse && sim.PlanOf(2).recovery != Recovery::Reverse);
	}
	assert(closed);
	puts("queue: a ride come up behind a stood driven one waits and never backs off it");
}

//the same queue on a road too narrow to pass in: the one behind comes up and waits, it never backs off its leader
static void TestQueueOneWide()
{
	Road road = Even(10000, 70);
	Sim sim;
	sim.road = &road;
	Ride lead = Make(road, 1, 0, 4000, 0);
	lead.cruise = 0;
	sim.Add(lead);
	sim.Add(Make(road, 2, 0, 1000, 8));
	bool closed = false;
	float furthest = 0;
	for (int frame = 0; frame < 30 * 240; ++frame) {
		sim.Tick(1.0f / 30);
		const Ride& l = *sim.Get(1);
		const Ride& f = *sim.Get(2);
		closed = closed || l.along - l.rear - (f.along + f.front) < 1000;
		furthest = (std::max)(furthest, f.along);
		if (sim.PlanOf(2).reverse || sim.PlanOf(2).recovery == Recovery::Reverse || f.along < furthest - 5) {
			fprintf(stderr, "backed off its leader at %.1f s\n", frame / 30.0f);
			assert(false);
		}
	}
	assert(closed);
	puts("queue one wide: a ride stood behind a stood driven one on a road too narrow to pass waits and never backs off it");
}

static Ride Horse(const Road& road, uint32_t id, uint8_t direction, float along, float speed);

//a horse its people filter holds for a person waits as at a hold point: no stuck clock, no ladder, the ride behind held with it,
//and the person gone it goes on at once
static void TestPersonHold()
{
	constexpr uint32_t kPerson = 0x99;
	Road road = Even(10000, 70);
	Sim sim;
	sim.road = &road;
	Ride horse = Horse(road, 1, 0, 4000, 0);
	horse.givingWay = kPerson;
	sim.Add(horse, true);
	sim.Add(Make(road, 2, 0, 1000, 8));
	float followerStuck = 0;
	for (int frame = 0; frame < 30 * 150; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const Plan& held = sim.PlanOf(1);
		assert(held.wait == Wait::Person && held.blocker == kPerson && held.recovery == Recovery::None && held.stuck < kStuckAfter && !held.horn);
		const Plan& behind = sim.PlanOf(2);
		assert(behind.recovery == Recovery::None && !behind.reverse);
		followerStuck = (std::max)(followerStuck, behind.stuck);
	}
	assert(followerStuck < kStuckAfter);
	sim.Get(1)->givingWay = 0;
	sim.frozen[0] = false;
	const float from = sim.Get(1)->along;
	for (int frame = 0; frame < 30 * 10; ++frame) {
		sim.Tick(1.0f / 30);
		assert(sim.PlanOf(1).wait != Wait::Person);
	}
	assert(sim.Get(1)->along > from + 500);
	printf("person hold: a horse given way for 150 s stood with no stuck clock, the car behind at most %.1f s stuck, then rode on %.0f\n", followerStuck,
		sim.Get(1)->along - from);
}

//a stretch one ride wide: one way holds short of it while the other comes through, then goes
static void TestSingleFile()
{
	Road road = Narrowed(10000, 4500, 5500);
	assert(road.narrow.size() == 1);
	//where the road is really one wide, the baked span round it is padded
	Span span{4500, 5500};
	Sim sim;
	sim.road = &road;
	sim.Add(Make(road, 1, 0, 2500, 8));
	sim.Add(Make(road, 2, 1, 7500, 8));
	bool held = false;
	for (int frame = 0; frame < 30 * 90; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const Ride& a = *sim.Get(1);
		const Ride& b = *sim.Get(2);
		bool aIn = a.along + a.front > span.begin && a.along - a.rear < span.end;
		bool bIn = b.along + b.rear > span.begin && b.along - b.front < span.end;
		assert(!(aIn && bIn));
		held = held || sim.PlanOf(1).wait == Wait::Oncoming || sim.PlanOf(2).wait == Wait::Oncoming;
		assert(!sim.PlanOf(1).reverse && !sim.PlanOf(2).reverse);
	}
	assert(held && sim.Get(1)->along > span.end + 500 && sim.Get(2)->along < span.begin - 500);
	puts("single file: one way holds short, the other comes through, then it goes");
}

//many rides both ways on a real road with wrecks: nobody ever stands unexplained, nobody backs for another ride
static void TestSoak()
{
	Road road = Load("goodsprings-primm.txt");
	road.trafficHalfWidth = 87.4f;
	assert(!Prepare(road));
	Sim sim;
	sim.road = &road;
	std::vector<Footprint> prints;
	for (float along = 3000; along < road.length - 3000; along += 2600) {
		Station st = At(road, along);
		Point p = Place(road, along, (int(along) / 2600) % 2 ? st.right * .6f : -st.left * .6f);
		prints.push_back(Box(p.x, p.y, 110, 230, uint32_t(along)));
	}
	Project(road, prints.data(), uint32_t(prints.size()), sim.blockers);
	for (uint32_t i = 0; i < 12; ++i) {
		uint8_t d = i % 2;
		float along = d ? road.length - 1000 - i * 2400 : 1000 + i * 2400;
		Ride r = Make(road, 10 + i, d, along, 6);
		r.cruise = 7 + i % 4;
		sim.Add(r);
	}
	uint32_t reverses = 0;
	float worstStill = 0;
	std::vector<float> still(sim.rides.size(), 0);
	for (int frame = 0; frame < 30 * 300; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		//a ride at its road's end ends its trip, as the game takes it off the road
		for (size_t i = 0; i < sim.rides.size();) {
			const Plan& p = sim.PlanOf(sim.rides[i].id);
			if (p.wait == Wait::Arrived && std::fabs(sim.rides[i].speed) < .3f) {
				sim.rides.erase(sim.rides.begin() + i);
				sim.frozen.erase(sim.frozen.begin() + i);
				still.erase(still.begin() + i);
			} else ++i;
		}
		for (size_t i = 0; i < sim.rides.size(); ++i) {
			const Ride& r = sim.rides[i];
			const Plan& p = sim.PlanOf(r.id);
			reverses += p.reverse;
			bool arrived = p.wait == Wait::Arrived;
			still[i] = std::fabs(r.speed) < .3f && !arrived ? still[i] + 1.0f / 30 : 0;
			worstStill = (std::max)(worstStill, still[i]);
		}
	}
	assert(reverses == 0);
	printf("soak: 12 rides both ways for 300 s, longest stand %.1f s, no reverses\n", worstStill);
}

static Ride Horse(const Road& road, uint32_t id, uint8_t direction, float along, float speed)
{
	Ride r = Make(road, id, direction, along, speed);
	r.halfWidth = kHorseHalf;
	r.front = kHorseFront;
	r.rear = kHorseRear;
	r.livingMount = true;
	r.kind = Kind::Horse;
	r.cruise = 5;
	r.across = Lane(road, along, direction, r.halfWidth);
	return r;
}

//a stretch two horses pass side by side in but two cars do not: horses keep on, cars take turns
static void TestWidths()
{
	//190 either side over the stretch, kerbed with no verge: two horses with their gaps fit, two cars do not. either side
	//of it 222 of carriageway and a verge
	Road road = Straight(10000, [](float y, float& l, float& r) { l = r = y >= 4500 && y <= 5500 ? 190.0f : 350.0f; });
	for (size_t i = 0; i < road.nodes.size(); ++i)
		if (road.nodes[i].left > 190) road.nodes[i].pavedLeft = road.nodes[i].pavedRight = 222;
	assert(!Prepare(road));
	for (uint8_t d = 0; d < 2; ++d) {
		assert(2 * KeepRight(road, 5000, d, kHorseHalf, Kind::Horse) - 2 * kHorseHalf >= kBodyGap);
		assert(2 * KeepRight(road, 5000, d, 90, Kind::Car) - 2 * 90 < kBodyGap);
		assert(KeepRight(road, 2000, d, 90, Kind::Car) + 90 + kEdgeKeep <= 222 && KeepRight(road, 2000, d, kHorseHalf, Kind::Horse) + kHorseHalf + kEdgeKeep <= 222);
	}
	{
		Sim sim;
		sim.road = &road;
		sim.Add(Horse(road, 1, 0, 3500, 5));
		sim.Add(Horse(road, 2, 1, 6500, 5));
		for (int frame = 0; frame < 30 * 40; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			assert(sim.PlanOf(1).wait != Wait::Oncoming && sim.PlanOf(2).wait != Wait::Oncoming);
		}
		assert(sim.Get(1)->along > 6500 && sim.Get(2)->along < 3500);
	}
	{
		Sim sim;
		sim.road = &road;
		sim.Add(Make(road, 1, 0, 3000, 8));
		sim.Add(Make(road, 2, 1, 7000, 8));
		bool turns = false;
		for (int frame = 0; frame < 30 * 60; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			turns = turns || sim.PlanOf(1).wait == Wait::Oncoming || sim.PlanOf(2).wait == Wait::Oncoming;
		}
		assert(turns && sim.Get(1)->along > 6000 && sim.Get(2)->along < 4000);
	}
	puts("widths: two horses pass side by side where two cars take turns");
}

//two horses nose to nose, one over the centre line: one decision, the one out of place gives way, they part within seconds
static void TestStandOff()
{
	//two horses meeting head on with room to step: one steps aside and they part
	Road road = Even(6000, 300);
	{
		Sim sim;
		sim.road = &road;
		Ride a = Horse(road, 1, 0, 2860, 0);
		Ride b = Horse(road, 2, 1, 3340, 0);
		b.across = 30;
		sim.Add(a);
		sim.Add(b);
		float parted = -1;
		for (int frame = 0; frame < 30 * 40 && parted < 0; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			assert(!sim.PlanOf(1).reverse && !sim.PlanOf(2).reverse);
			const Ride* ra = sim.Get(1);
			const Ride* rb = sim.Get(2);
			//neither ever drives into the other
			bool overlapAlong = rb->along - rb->front < ra->along + ra->front;
			assert(!(overlapAlong && std::fabs(ra->across - rb->across) < ra->halfWidth + rb->halfWidth));
			if (ra->along > rb->along + 300) parted = frame / 30.0f;
		}
		assert(parted >= 0 && parted < 20);
		printf("stand off: two horses meeting with room parted in %.1f s\n", parted);
	}
	//nose to nose with no room to step, neither moves into the other, both clocks run, then the one stepping aside backs
	//a length for room and they part
	{
		Sim sim;
		sim.road = &road;
		Ride a = Horse(road, 1, 0, 2860, 0);
		Ride b = Horse(road, 2, 1, 3100, 0);
		b.across = 30;
		sim.Add(a);
		sim.Add(b);
		float parted = -1, backed = -1;
		for (int frame = 0; frame < 30 * 40 && parted < 0; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			const Ride* ra = sim.Get(1);
			const Ride* rb = sim.Get(2);
			bool overlapAlong = rb->along - rb->front < ra->along + ra->front - 1;
			assert(!(overlapAlong && std::fabs(ra->across - rb->across) < ra->halfWidth + rb->halfWidth));
			if (frame == 30 * 5) assert(sim.PlanOf(1).stuck > 4 && sim.PlanOf(2).stuck > 4);
			if (backed < 0 && (sim.PlanOf(1).reverse || sim.PlanOf(2).reverse)) backed = frame / 30.0f;
			if (ra->along > rb->along + 300) parted = frame / 30.0f;
		}
		assert(backed >= 5 && parted >= 0 && parted < 30);
		printf("stand off: nose to nose neither moves in, one backs at %.1f s, parted in %.1f s\n", backed, parted);
	}
}

//a live mine's keep-out as the runtime gives it to the lanes: its disc projected as a keep-out footprint of its height gate
static void Mine(const Road& road, float along, float across, float radius, uint32_t ref, std::vector<Blocker>& out)
{
	static Point outline[kKeepOutSides];
	Footprint print;
	KeepOut(Place(road, along, across), radius, radius + MineKeepOut::kHeightGate, ref, outline, print);
	std::vector<Blocker> projected;
	Project(road, &print, 1, projected);
	assert(!projected.empty());
	out.insert(out.end(), projected.begin(), projected.end());
}

static Ride Bike(const Road& road, uint32_t id, uint8_t direction, float along, float speed)
{
	Ride r = Make(road, id, direction, along, speed);
	r.halfWidth = 35;
	r.front = r.rear = 100;
	r.kind = Kind::Bike;
	r.across = Lane(road, along, direction, r.halfWidth);
	return r;
}

static Ride Car(const Road& road, uint32_t id, uint8_t direction, float along, float speed)
{
	Ride r = Make(road, id, direction, along, speed);
	r.halfWidth = WidestCar();
	r.kind = KindOf(r.halfWidth, false);
	r.across = Lane(road, along, direction, r.halfWidth);
	return r;
}

//a ride passes the mine's disc with its centre never inside it and no reverse, the closest its centre came returned
static float PassMine(const Road& road, const Ride& ride, float mineAlong, float mineAcross, float radius)
{
	Sim sim;
	sim.road = &road;
	Mine(road, mineAlong, mineAcross, radius, 0xFF000801, sim.blockers);
	sim.Add(ride);
	float closest = kFar;
	for (int frame = 0; frame < 30 * 90 && sim.Get(ride.id)->along < mineAlong + radius + 1500; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const Ride& r = *sim.Get(ride.id);
		assert(!sim.PlanOf(ride.id).reverse);
		closest = (std::min)(closest, std::hypot(r.along - mineAlong, r.across - mineAcross));
		assert(closest >= radius);
	}
	assert(sim.Get(ride.id)->along >= mineAlong + radius + 1500);
	return closest;
}

//a mine on the lane line is gone round like a thing on the road: a bike, a horse and the widest car pass it, none with its
//centre inside the keep-out, and it is no step to climb nor anything under the wheels
static void TestMineOnLane()
{
	Road road = Straight(10000, [](float, float& l, float& r) { l = r = 350; });
	for (Node& node : road.nodes) node.pavedLeft = node.pavedRight = 256;
	assert(!Prepare(road));
	const float radius = 160 + 40, lane = Lane(road, 5000, 0, kHorseHalf);
	//a keep-out further below the road than its height gate is another level's
	{
		Point outline[kKeepOutSides], under = Place(road, 5000, lane);
		under.z -= radius + MineKeepOut::kHeightGate + 1;
		Footprint print;
		KeepOut(under, radius, radius + MineKeepOut::kHeightGate, 1, outline, print);
		std::vector<Blocker> projected;
		Project(road, &print, 1, projected);
		assert(projected.empty());
	}
	const float bike = PassMine(road, Bike(road, 1, 0, 1000, 8), 5000, lane, radius);
	const float horse = PassMine(road, Horse(road, 1, 0, 1000, 5), 5000, lane, radius);
	const float car = PassMine(road, Car(road, 1, 0, 1000, 8), 5000, lane, radius);
	printf("mine on the lane: keep-out %.0f, closest centre bike %.0f horse %.0f car %.0f\n", radius, bike, horse, car);
}

//a keep-out wider than the paved half but narrower than the reach: every kind passes on what the reach leaves beside it
static void TestMineWiderThanPaved()
{
	Road road = Straight(10000, [](float, float& l, float& r) { l = r = 400; });
	for (Node& node : road.nodes) node.pavedLeft = node.pavedRight = 200;
	assert(!Prepare(road));
	const float radius = 230;
	assert(2 * radius > 200 && 2 * radius < 800);
	const float bike = PassMine(road, Bike(road, 1, 0, 1000, 8), 5000, 0, radius);
	const float horse = PassMine(road, Horse(road, 1, 0, 1000, 5), 5000, 0, radius);
	const float car = PassMine(road, Car(road, 1, 0, 1000, 8), 5000, 0, radius);
	printf("mine wider than the paved half: keep-out %.0f across a 200 paved half, closest centre bike %.0f horse %.0f car %.0f\n", radius, bike,
		horse, car);
}

//what closes the whole reach and its verge with no way beside it: the ride stands short of it, never past it nor off the reach
//and its verge, and turns back on the ladder's clock. a wall and a mine's keep-out alike
static void TestReachClosed()
{
	for (int mine = 0; mine < 2; ++mine) {
		Road road = Even(10000, 200);
		Sim sim;
		sim.road = &road;
		if (mine) Mine(road, 5000, 0, 380, 0xFF000802, sim.blockers);
		else sim.blockers.push_back(Blocker{4985, 5115, -200 - kVerge - kMargin, 200 + kVerge + kMargin, 7});
		const float face = sim.blockers.front().begin;
		sim.Add(Car(road, 1, 0, 2000, 8));
		float stoodAt = -1, turnedAt = -1;
		for (int frame = 0; frame < 30 * 120 && turnedAt < 0; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			const Ride& r = *sim.Get(1);
			const Plan& p = sim.PlanOf(1);
			assert(r.along + r.front < face + 1 && std::fabs(r.across) <= 200 + kVerge);
			if (stoodAt < 0 && std::fabs(r.speed) < .1f) {
				stoodAt = frame / 30.0f;
				assert(p.wait == Wait::Closed);
			}
			if (p.recovery == Recovery::TurnBack) turnedAt = frame / 30.0f;
		}
		assert(stoodAt >= 0 && turnedAt > stoodAt && turnedAt - stoodAt <= kTurnBackAfter);
		printf("reach closed by a %s: stood at %.0f s, turned back at %.0f s, never past it or off the reach\n", mine ? "mine" : "wall", stoodAt, turnedAt);
	}
	//a ride a way round may be asked for asks once stood at the wall, before it backs or turns, the way past the wall on its lane. its
	//way refused, it turns back on the ladder's clock as one with none to ask
	Road road = Even(10000, 200);
	Sim sim;
	sim.road = &road;
	sim.blockers.push_back(Blocker{4985, 5115, -200 - kVerge - kMargin, 200 + kVerge + kMargin, 7});
	Ride car = Car(road, 1, 0, 2000, 8);
	car.mayAsk = true;
	sim.Add(car);
	float askedAt = -1, turnedAt = -1;
	for (int frame = 0; frame < 30 * 120 && turnedAt < 0; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const Plan& p = sim.PlanOf(1);
		assert(askedAt >= 0 || (!p.reverse && p.recovery == Recovery::None));
		if (p.ask && askedAt < 0) {
			askedAt = frame / 30.0f;
			assert(p.askOn == 7 && p.askTo >= 5115 + car.front + car.rear && p.askTo <= sim.Get(1)->along + kAskReach + 1);
			sim.Get(1)->mayAsk = false;
		}
		if (p.recovery == Recovery::TurnBack) turnedAt = frame / 30.0f;
	}
	assert(askedAt >= 0 && turnedAt > askedAt && turnedAt - askedAt <= kTurnBackAfter);
	printf("reach closed with a way round to ask: asked at %.0f s, refused it turned back at %.0f s\n", askedAt, turnedAt);
}

//what holds a ride is another ride, stood across the whole road: whatever the ladder does about it, it never asks for a way round,
//the planner is for statics and a stood ride is gone round by the lanes or waited on
static void TestAsksOnlyForStatics()
{
	Road road = Even(10000, 200);
	Sim sim;
	sim.road = &road;
	Ride stood = Make(road, 2, 0, 5000, 0, false);
	stood.halfWidth = 260;
	stood.across = 0;
	sim.Add(stood, true);
	Ride car = Car(road, 1, 0, 2000, 8);
	car.mayAsk = true;
	sim.Add(car);
	float heldAt = -1;
	for (int frame = 0; frame < 30 * 90; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		assert(!sim.PlanOf(1).ask);
		if (heldAt < 0 && std::fabs(sim.Get(1)->speed) < .1f) heldAt = frame / 30.0f;
	}
	assert(heldAt >= 0);
	printf("asks only for statics: held by a stood ride from %.0f s, never asked in 90 s\n", heldAt);
}

//two rides meeting at what closes the whole reach, one each side: neither waits on the other, neither backs for the other, both
//turn back
static void TestReachClosedMeeting()
{
	Road road = Even(10000, 200);
	Sim sim;
	sim.road = &road;
	sim.blockers.push_back(Blocker{4985, 5115, -200 - kVerge - kMargin, 200 + kVerge + kMargin, 7});
	sim.Add(Car(road, 1, 0, 2500, 8));
	sim.Add(Car(road, 2, 1, 7500, 8));
	bool turned[2] = {};
	for (int frame = 0; frame < 30 * 120 && !(turned[0] && turned[1]); ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		for (uint32_t id = 1; id <= 2; ++id) {
			const Plan& p = sim.PlanOf(id);
			const RideState* rs = nullptr;
			for (const RideState& state : sim.state.rides)
				if (state.id == id) rs = &state;
			assert(rs && p.wait != Wait::Leader && p.wait != Wait::Oncoming);
			assert(!p.reverse || rs->backing == RideState::Backing::Static);
			turned[id - 1] = turned[id - 1] || p.recovery == Recovery::TurnBack;
		}
	}
	assert(turned[0] && turned[1]);
	puts("reach closed, two meeting: neither waits or backs for the other, both turn back");
}

//rides held stood by their sweeps against a wall across the road the lanes do not know of, at along wall, the lead first in
//column. a hold names a reference when it is the engine's, none when the cast could not finish. what each did is returned
struct UnseenHold {
	float reversedAt = -1, turnedAt = -1, gaveUpAt = -1;
	uint32_t reverseTries = 0;
};

static void HeldUnseen(const Road& road, std::vector<Ride> column, float wall, uint32_t ref, UnseenHold* out)
{
	Sim sim;
	sim.road = &road;
	for (const Ride& ride : column) sim.Add(ride);
	for (int frame = 0; frame < 30 * 150; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const float t = frame / 30.0f;
		for (size_t i = 0; i < sim.rides.size(); ++i) {
			Ride& r = sim.rides[i];
			UnseenHold& o = out[i];
			const Plan& p = sim.PlanOf(r.id);
			if (o.turnedAt >= 0 || o.gaveUpAt >= 0) continue;
			//the wall holds the body, the sweep sees it once the ride stands with its front close up
			if (r.along + r.front > wall) {
				r.along = wall - r.front;
				r.speed = (std::min)(r.speed, 0.0f);
			}
			r.blockedAhead = std::fabs(r.speed) < kStillSpeed && r.along + r.front > wall - 30;
			r.blockedOn = r.blockedAhead ? ref : 0;
			if (p.recovery == Recovery::Reverse && o.reversedAt < 0) o.reversedAt = t;
			if (p.recovery == Recovery::TurnBack) o.turnedAt = t;
			if (p.recovery == Recovery::GiveUp) o.gaveUpAt = t;
			for (const RideState& state : sim.state.rides)
				if (state.id == r.id) o.reverseTries = (std::max)(o.reverseTries, state.reverseTries);
		}
	}
}

//a stood ride held by its sweep close ahead is against a static whether or not the hold names one: it backs off and then turns back
//on the ladder's clock, never giving up while it may turn
static void TestUnseenHold()
{
	Road road = Even(10000, 350);
	const Ride kinds[3] = {Bike(road, 1, 0, 2000, 8), Horse(road, 1, 0, 2000, 5), Car(road, 1, 0, 2000, 8)};
	const char* names[3] = {"bike", "horse", "car"};
	for (int k = 0; k < 3; ++k)
		for (uint32_t ref : {0u, 0x2B3Cu}) {
			UnseenHold held;
			HeldUnseen(road, {kinds[k]}, 3000, ref, &held);
			printf("unseen hold, %s, %s: backed at %.0f s, turned back at %.0f s, %u reverses tried\n", names[k], ref ? "named" : "no reference",
				held.reversedAt, held.turnedAt, held.reverseTries);
			assert(held.reversedAt > 0 && held.turnedAt > held.reversedAt && held.gaveUpAt < 0 && held.turnedAt <= kTurnBackAfter + 30);
		}
}

//a mount told to turn back stood nose to a wall with a body close behind, both its sweep's: no leg of a turn has room, it turns where
//it stands as its rein does stood, and with room behind it turns the same. its turn never fails
static void TestMountTurnsWhereItStands()
{
	Road road = Even(6000, 350);
	for (float behind : {20.0f, 400.0f}) {
		Vehicle vehicle;
		vehicle.halfWidth = kHorseHalf;
		vehicle.front = kHorseFront;
		vehicle.rear = kHorseRear;
		vehicle.wheelbase = kHorseFront + kHorseRear;
		vehicle.turn = ReinLaw::Mount(true, 90, 0);
		const float pivot = 90 * .0174532925f;
		float along = 2000;
		Pose pose;
		pose.point = Place(road, along, 100);
		pose.heading = At(road, along).heading;
		const float ahead = pose.point.y + vehicle.front + 10, back = pose.point.y - vehicle.rear - behind;
		Plan plan;
		plan.id = 1;
		plan.recovery = Recovery::TurnBack;
		plan.speed = 3;
		DriveState drive;
		float v = 0, turnedAt = -1;
		const float dt = 1.0f / 60;
		for (int frame = 0; frame < 60 * 60 && turnedAt < 0; ++frame) {
			Station s;
			assert(Locate(road, pose.point, along, 600, s));
			along = s.along;
			DriveState probe = drive;
			const Command aim = Drive(probe, road, 0, plan, s, pose, v, vehicle, kFar, dt);
			const float motion = std::cos(pose.heading) * (aim.backing ? -1.0f : 1.0f);
			const float face = pose.point.y + std::cos(pose.heading) * (aim.backing ? -vehicle.rear : vehicle.front);
			const float swept = motion > .05f ? (std::max)(0.0f, (ahead - face) / motion) : motion < -.05f ? (std::max)(0.0f, (face - back) / -motion)
																										   : kFar;
			const Command c = Drive(drive, road, 0, plan, s, pose, v, vehicle, swept, dt);
			assert(c.turn != Turn::Failed);
			if (c.turn == Turn::Turned) turnedAt = frame * dt;
			float push = c.throttle * 2 - c.reverse * 2, brake = c.brake * 4, a = push;
			if (v > 0) a -= brake;
			else if (v < 0) a += brake;
			else if (std::fabs(push) <= brake) a = 0;
			const float next = v + a * dt;
			v = v != 0 && (next > 0) != (v > 0) ? 0 : next;
			//stood a mount turns at its pivot rate by its rein, under way the same in this model
			pose.heading += c.steer * pivot * dt;
			pose.point.x += std::sin(pose.heading) * v * kUnitsPerMetre * dt;
			pose.point.y += std::cos(pose.heading) * v * kUnitsPerMetre * dt;
			assert(pose.point.y + vehicle.front * std::fabs(std::cos(pose.heading)) < ahead + 1 && pose.point.y - vehicle.rear * std::fabs(std::cos(pose.heading)) > back - 1);
		}
		assert(turnedAt > 0 && turnedAt < 10);
		printf("mount turns where it stands, %.0f behind: turned back in %.1f s\n", behind, turnedAt);
	}
}

//a wall right across the reach and its verge with one gap in it, centred on the ride's lane, raw edges gap apart
static void GapWall(const Road& road, const Ride& ride, float gap, std::vector<Blocker>& out, float& g0, float& g1)
{
	const float lane = Lane(road, 5000, ride.direction, ride.halfWidth);
	g0 = lane - gap * .5f;
	g1 = lane + gap * .5f;
	out.push_back(Blocker{5000 - kMargin, 5100 + kMargin, -1000, g0 + kMargin, 11});
	out.push_back(Blocker{5000 - kMargin, 5100 + kMargin, g1 - kMargin, 1000, 12});
}

//held at a gap its body fits but its margins do not, a ride's frustration grows until it gives up enough margin to go through,
//never touching what it passes. a gap its body does not fit is never taken and the ride turns back as from a closed road
static void TestFrustrationGap()
{
	Road road = Even(10000, 350);
	const Ride kinds[3] = {Bike(road, 1, 0, 2000, 8), Horse(road, 1, 0, 2000, 5), Car(road, 1, 0, 2000, 8)};
	const char* names[3] = {"bike", "horse", "car"};
	for (int k = 0; k < 3; ++k) {
		const float w = kinds[k].halfWidth;
		//narrower than the body and both margins, wider than the body by more than the margin a held ride keeps at the last
		const float fits = 2 * w + 2 * kMargin - 8;
		assert(fits - 2 * (kMargin - Relief(1).shrink) > 2 * w && fits - 2 * kMargin < 2 * w);
		float passedAt = -1, frustration = 0;
		{
			Sim sim;
			sim.road = &road;
			float g0, g1;
			GapWall(road, kinds[k], fits, sim.blockers, g0, g1);
			sim.Add(kinds[k]);
			for (int frame = 0; frame < 30 * 120 && passedAt < 0; ++frame) {
				sim.Tick(1.0f / 30);
				AssertExplained(sim);
				const Ride& r = *sim.Get(1);
				const Plan& p = sim.PlanOf(1);
				assert(p.recovery != Recovery::TurnBack && p.recovery != Recovery::GiveUp);
				if (r.along + r.front > 5000 && r.along - r.rear < 5100) assert(r.across - w >= g0 - .5f && r.across + w <= g1 + .5f);
				frustration = (std::max)(frustration, p.frustration);
				if (r.along - r.rear > 5100 + 500) passedAt = frame / 30.0f;
			}
			assert(passedAt > 0);
		}
		float turnedAt = -1;
		{
			Sim sim;
			sim.road = &road;
			float g0, g1;
			GapWall(road, kinds[k], 2 * w - 10, sim.blockers, g0, g1);
			sim.Add(kinds[k]);
			for (int frame = 0; frame < 30 * 120 && turnedAt < 0; ++frame) {
				sim.Tick(1.0f / 30);
				AssertExplained(sim);
				const Ride& r = *sim.Get(1);
				assert(r.along + r.front < 5000 - kMargin + 1);
				if (sim.PlanOf(1).recovery == Recovery::TurnBack) turnedAt = frame / 30.0f;
			}
			assert(turnedAt > 0);
		}
		printf("frustration gap: %s through a gap %.0f wider than its body at %.0f s, frustration %.2f, turned back at %.0f s from one %.0f narrower\n",
			names[k], fits - 2 * w, passedAt, frustration, turnedAt, 10.0f);
	}
}

//a road reaching 200 either side with a wall across its reach and verge from 5000 to 5100, the reach grown by left and right
//over 3000 to 7000 as the ground read beside it would grow it
constexpr float kRoundWall0 = 5000, kRoundWall1 = 5100, kRoundWallHalf = 200 + kVerge;

static Road Grown(float left, float right)
{
	Road road = Even(10000, 200);
	Roadside beside;
	beside.begin = 3000;
	beside.step = 70;
	const uint32_t n = uint32_t(4000 / beside.step) + 1;
	beside.left.assign(n, left);
	beside.right.assign(n, right);
	Road out;
	assert(!Widen(road, &beside, 1, out));
	return out;
}

static Blocker RoundWall() { return Blocker{kRoundWall0 - kMargin, kRoundWall1 + kMargin, -kRoundWallHalf - kMargin, kRoundWallHalf + kMargin, 7}; }

//neither body ever in the wall, nor past the grown reach and its verge, nor in the other
static void AssertRoundBodies(const Road& road, const Sim& sim)
{
	for (const Ride& r : sim.rides) {
		//the sim moves a ride across between its plan's places a profile step apart, so the reach is the most over that step
		Station st = At(road, r.along);
		for (float at : {r.along - 100, r.along + 100}) {
			const Station s = At(road, at);
			st.left = (std::max)(st.left, s.left);
			st.right = (std::max)(st.right, s.right);
		}
		assert(r.across - r.halfWidth >= -st.left - kVerge - 1 && r.across + r.halfWidth <= st.right + kVerge + 1);
		if (r.along + r.front > kRoundWall0 && r.along - r.rear < kRoundWall1) assert(r.across - r.halfWidth >= kRoundWallHalf - 1 || r.across + r.halfWidth <= -kRoundWallHalf + 1);
	}
	for (size_t i = 0; i < sim.rides.size(); ++i)
		for (size_t j = i + 1; j < sim.rides.size(); ++j) {
			const Ride& a = sim.rides[i];
			const Ride& b = sim.rides[j];
			const float a0 = a.along - (a.direction ? a.front : a.rear), a1 = a.along + (a.direction ? a.rear : a.front);
			const float b0 = b.along - (b.direction ? b.front : b.rear), b1 = b.along + (b.direction ? b.rear : b.front);
			assert(!(a0 < b1 && b0 < a1 && std::fabs(a.across - b.across) < a.halfWidth + b.halfWidth));
		}
}

//a ride alone at the wall with ground beside it leaves the road, passes in the grown reach and rejoins, never backing, never in
//the wall nor past the grown reach and its verge. the across it reached returned
static float RoundAlone(const Road& road, const Ride& ride)
{
	Sim sim;
	sim.road = &road;
	sim.blockers.push_back(RoundWall());
	sim.Add(ride);
	float widest = 0;
	for (int frame = 0; frame < 30 * 90 && sim.Get(ride.id)->along < 8000; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		AssertRoundBodies(road, sim);
		const Plan& p = sim.PlanOf(ride.id);
		assert(!p.reverse && p.recovery == Recovery::None);
		widest = (std::max)(widest, std::fabs(sim.Get(ride.id)->across));
	}
	const Ride& r = *sim.Get(ride.id);
	assert(r.along >= 8000 && std::fabs(r.across) + r.halfWidth <= 200);
	assert(widest + ride.halfWidth > 200);
	return widest;
}

//a wall across the reach and its verge with rideable ground beside it, read into a grown reach: every kind goes round on the
//ground, both sides grown and one side only, and rides on along its lane past it
static void TestRoundWall()
{
	for (int sides = 0; sides < 2; ++sides) {
		Road road = Grown(sides ? 0.0f : 320.0f, 320);
		const Ride kinds[3] = {Bike(road, 1, 0, 2000, 8), Horse(road, 1, 0, 2000, 5), Car(road, 1, 0, 2000, 8)};
		float reached[3];
		for (int k = 0; k < 3; ++k) reached[k] = RoundAlone(road, kinds[k]);
		printf("round a wall, ground %s: centre out to bike %.0f horse %.0f car %.0f past a 200 reach, rejoined\n", sides ? "right only" : "both sides",
			reached[0], reached[1], reached[2]);
	}
}

//two rides meeting at the wall with ground beside it: neither stands for ever, neither backs, both pass and rejoin. where the
//one gap both must use holds them side by side they pass in it at once, else they take turns from the hold points
static void RoundMeet(const Road& road, const Ride& a, const Ride& b, bool& sideBySide, bool& turns, float& done)
{
	Sim sim;
	sim.road = &road;
	sim.blockers.push_back(RoundWall());
	sim.Add(a);
	sim.Add(b);
	sideBySide = turns = false;
	done = -1;
	for (int frame = 0; frame < 30 * 150 && done < 0; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		AssertRoundBodies(road, sim);
		const Ride& ra = *sim.Get(a.id);
		const Ride& rb = *sim.Get(b.id);
		for (uint32_t id : {a.id, b.id}) {
			const Plan& p = sim.PlanOf(id);
			assert(!p.reverse && p.recovery == Recovery::None);
			turns = turns || p.wait == Wait::Oncoming;
		}
		auto beside = [](const Ride& r) {
			return r.along + r.front > kRoundWall0 && r.along - r.rear < kRoundWall1;
		};
		sideBySide = sideBySide || (beside(ra) && beside(rb));
		if (ra.along > 7500 && rb.along < 2500) done = frame / 30.0f;
	}
	assert(done > 0);
}

static void TestRoundMeeting()
{
	struct Case {
		const char* name;
		float left, right;
		int pair;
		bool together;
	};
	//a gap the two fit side by side on the reach alone is shared with a divider in it, a narrower one is single file. both
	//sides grown, each way has its own
	const Case cases[] = {{"horse/horse, ground right only", 0, 480, 0, true}, {"bike/car, ground right only", 0, 480, 1, true},
		{"car/car, ground right only", 0, 560, 2, true}, {"horse/horse, ground right only, one wide", 0, 250, 0, false},
		{"car/car, ground right only, one wide", 0, 300, 2, false}, {"horse/horse, ground both sides", 320, 320, 0, true},
		{"bike/car, ground both sides", 320, 320, 1, true}, {"car/car, ground both sides", 320, 320, 2, true}};
	for (const Case& c : cases) {
		Road road = Grown(c.left, c.right);
		Ride a, b;
		if (c.pair == 0) a = Horse(road, 1, 0, 2000, 5), b = Horse(road, 2, 1, 8000, 5);
		else if (c.pair == 1) a = Bike(road, 1, 0, 2000, 8), b = Car(road, 2, 1, 8000, 8);
		else a = Car(road, 1, 0, 2000, 8), b = Car(road, 2, 1, 8000, 8);
		bool together = false, turns = false;
		float done = 0;
		RoundMeet(road, a, b, together, turns, done);
		printf("round meeting, %s: %s%s, both past in %.0f s, neither backed\n", c.name, together ? "side by side" : "one at a time", turns ? " from a hold point" : "", done);
		assert(together == c.together && turns != c.together);
	}
}

//the statics close the reach and its verge and the ground beside is still being read: the ride is told the road is shut over
//the wall's along but turns back only once the read has ended without opening it, sooner than the patience clock
static float RoundTurnsBack(float readFor, float& shutAt)
{
	Road road = Even(10000, 200);
	Sim sim;
	sim.road = &road;
	sim.blockers.push_back(RoundWall());
	Ride ride = Car(road, 1, 0, 2000, 8);
	ride.groundPending = readFor > 0;
	sim.Add(ride);
	float turnedAt = -1;
	shutAt = -1;
	for (int frame = 0; frame < 30 * 120 && turnedAt < 0; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		const float t = frame / 30.0f;
		const Plan& p = sim.PlanOf(1);
		if (p.shut && shutAt < 0) {
			shutAt = t;
			assert(p.shutBegin <= kRoundWall0 && p.shutEnd >= kRoundWall1 && p.shutEnd - p.shutBegin < 400);
		}
		if (t >= readFor) sim.Get(1)->groundPending = false;
		if (p.recovery == Recovery::TurnBack) turnedAt = t;
	}
	return turnedAt;
}

static void TestRoundAwaitsGround()
{
	float shutAt = -1;
	const float unread = RoundTurnsBack(0, shutAt), readFor = unread + 15, read = RoundTurnsBack(readFor, shutAt);
	assert(shutAt >= 0 && unread > 0 && read >= readFor && read < readFor + 1 && read < kTurnBackAfter + 30);
	printf("round awaits ground: shut seen at %.0f s, turned back at %.0f s unread, at %.0f s with a read ending at %.0f s\n", shutAt, unread, read, readFor);
}

//two statics each leaving half the road open, overlapping along so that between them no line is left: the road is shut there
//though neither closes it alone and the samples either side of the overlap are open
static void TestRoundStaggered()
{
	Road road = Even(10000, 200);
	Sim sim;
	sim.road = &road;
	const float edge = 200 + kVerge + kMargin;
	sim.blockers.push_back(Blocker{5000 - kMargin, 5100 + kMargin, -edge, 60, 7});
	sim.blockers.push_back(Blocker{5080 - kMargin, 5180 + kMargin, -60, edge, 8});
	sim.Add(Car(road, 1, 0, 2000, 8));
	float shutAt = -1;
	for (int frame = 0; frame < 30 * 60 && shutAt < 0; ++frame) {
		sim.Tick(1.0f / 30);
		const Plan& p = sim.PlanOf(1);
		assert(!p.reverse || sim.Get(1)->along < 5000);
		if (p.shut) shutAt = frame / 30.0f;
	}
	assert(shutAt >= 0 && sim.Get(1)->along + sim.Get(1)->front < 5080);
	printf("round staggered: two half walls overlapping along shut the road, seen at %.0f s\n", shutAt);
}

//a mine's keep-out wider than the reach and its verge, ground beside it read on both sides as far as the read goes: every kind
//goes round it with its centre never inside the keep-out, never backing, and rejoins
static void TestRoundMine()
{
	const float grown = kRoadsideReach - kVerge, radius = 380;
	Road road = Grown(grown, grown);
	assert(radius + kMargin > 200 + kVerge);
	const Ride kinds[3] = {Bike(road, 1, 0, 1000, 8), Horse(road, 1, 0, 1000, 5), Car(road, 1, 0, 1000, 8)};
	const char* names[3] = {"bike", "horse", "car"};
	float closest[3], passed[3];
	for (int k = 0; k < 3; ++k) {
		Sim sim;
		sim.road = &road;
		Mine(road, 5000, 0, radius, 0xFF000801, sim.blockers);
		sim.Add(kinds[k]);
		closest[k] = kFar;
		passed[k] = -1;
		for (int frame = 0; frame < 30 * 120 && passed[k] < 0; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			AssertRoundBodies(road, sim);
			const Ride& r = *sim.Get(1);
			const Plan& p = sim.PlanOf(1);
			assert(!p.reverse && p.recovery == Recovery::None);
			closest[k] = (std::min)(closest[k], std::hypot(r.along - 5000, r.across));
			assert(closest[k] >= radius);
			if (r.along >= 5000 + radius + 1500) passed[k] = frame / 30.0f;
		}
		assert(passed[k] > 0 && std::fabs(sim.Get(1)->across) + kinds[k].halfWidth <= 200);
	}
	printf("round a mine: keep-out %.0f on a 200 reach grown %.0f, past in %s %.0f s %s %.0f s %s %.0f s, closest centres %.0f %.0f %.0f\n", radius, grown,
		names[0], passed[0], names[1], passed[1], names[2], passed[2], closest[0], closest[1], closest[2]);
}

//the grown reach given up while a ride is still out on it past the wall: beside the plain road it is found there, never lost,
//and brought back onto the plain road
static void TestRoundDropped()
{
	Road grown = Grown(0, 480), plain = Even(10000, 200);
	Sim sim;
	sim.road = &grown;
	sim.blockers.push_back(RoundWall());
	sim.Add(Car(grown, 1, 0, 2000, 8));
	float droppedAt = -1, across = 0;
	for (int frame = 0; frame < 30 * 90 && sim.Get(1)->along < 8000; ++frame) {
		const Ride& r = *sim.Get(1);
		if (droppedAt < 0 && r.along >= kRoundWall1 + 200) {
			sim.road = &plain;
			droppedAt = r.along;
			across = r.across;
			assert(std::fabs(r.across) - r.halfWidth > 200 + kVerge);
		}
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		AssertRoundBodies(grown, sim);
		assert(sim.PlanOf(1).recovery == Recovery::None);
		Station st;
		assert(Locate(*sim.road, Place(*sim.road, sim.Get(1)->along, sim.Get(1)->across), sim.Get(1)->along, 600, st));
	}
	const Ride& r = *sim.Get(1);
	assert(droppedAt > 0 && r.along >= 8000 && std::fabs(r.across) + r.halfWidth <= 200);
	printf("round dropped: the grown reach given up at %.0f with the car out at %.0f across, found beside the plain road and back on it\n", droppedAt, across);
}

//a row of low barricades across the installed Crimson Caravan road and the picnic tables behind it, as the game sliced them:
//raw across and along, the margin put back as Project does
struct RowSlice {
	uint32_t ref;
	float lo, hi, a0, a1;
};

static const RowSlice kRowSlices[] = {{0x2800A656, 52, 119, 70981, 71003}, {0x2800A655, 111, 213, 70975, 71001}, {0x2800A654, 211, 236, 70954, 70971},
	{0x2800A652, -144, -76, 70994, 71010}, {0x2800A650, 108, 177, 70884, 70899}, {0x2800A64E, 83, 117, 70897, 70899}, {0x2800A64B, -159, -135, 70944, 71004},
	{0x001002A0, -935, -868, 69955, 69980}, {0x00100287, -833, -798, 70790, 70813}, {0x00100286, -868, -693, 70645, 70764}, {0x000FFDF0, -610, -353, 70554, 70691},
	{0x000FFDEE, -612, -576, 70765, 70838}, {0x000FFDED, -610, -538, 70484, 70528}, {0x000FFE1D, -450, -377, 71254, 71344}, {0x000FFE1D, -231, -158, 71301, 71387},
	{0x000FFE17, -617, -546, 71459, 71472}, {0x000FFE16, -313, -144, 71655, 71782}, {0x000FFE16, -313, -144, 71782, 71909}, {0x000FFE16, -313, -144, 71909, 72036},
	{0x000F4CBB, -723, -692, 71290, 71433}, {0x000F4CBB, -723, -692, 71433, 71576}, {0x000F4CBB, -723, -692, 71576, 71719}, {0x000F4CBB, -723, -692, 71719, 71862},
	{0x000F4CBB, -723, -692, 71862, 72005}, {0x000F4CBB, -723, -692, 72005, 72148}, {0x000FFE0C, -628, -493, 72228, 72241}, {0x000FFE0D, -296, -260, 72300, 72303},
	{0x000FFE0E, -170, -132, 72496, 72513}, {0x000FFE03, -171, -145, 72771, 72787}, {0x000FFE04, -325, -289, 72970, 72977}, {0x000FFE05, -441, -307, 72995, 73019}};

static void RowBlockers(std::vector<Blocker>& out)
{
	for (const RowSlice& s : kRowSlices) out.push_back(Blocker{s.a0 - kMargin, s.a1 + kMargin, s.lo - kMargin, s.hi + kMargin, s.ref});
}

//no body ever in a slice
static void AssertClearOfRow(const Ride& r)
{
	const float b0 = r.along - (r.direction ? r.front : r.rear), b1 = r.along + (r.direction ? r.rear : r.front);
	for (const RowSlice& s : kRowSlices) assert(!(b0 < s.a1 && b1 > s.a0 && r.across - r.halfWidth < s.hi && r.across + r.halfWidth > s.lo));
}

static const RideState* StateOf(const Sim& sim, uint32_t id)
{
	for (const RideState& s : sim.state.rides)
		if (s.id == id) return &s;
	return nullptr;
}

//the planner's answer granted as the runtime takes it: the ride back on its lane where its way comes back, standing, its lane state
//forgotten as a ride rejoining from its way round is re-seated
static void Grant(Sim& sim, uint32_t id)
{
	Ride& r = *sim.Get(id);
	r.along = sim.PlanOf(id).askTo;
	r.across = Lane(*sim.road, r.along, r.direction, r.halfWidth);
	r.speed = 0;
	r.yaw = 0;
	for (RideState& s : sim.state.rides)
		if (s.id == id) s = {};
}

static bool InRow(uint32_t ref)
{
	for (const RowSlice& s : kRowSlices)
		if (s.ref == ref) return true;
	return false;
}

static bool PastRow(const Ride& r) { return r.direction ? r.along + r.front < 70884 - 500 : r.along - r.rear > 71500; }

//a patrol ride at the row and the tables with a way round to be had, watched each frame: never a body in a slice, never backing for a
//static, turning back or giving up. stood where it has no line it can start it asks, naming a static of the row or the tables and a
//rejoin past it on its way, and the harness grants the way
struct RowWatch {
	uint32_t id = 0;
	bool grant = true;
	float asked = -1, past = -1, askAt = 0, askTo = 0;
	uint32_t askOn = 0, asks = 0;

	void Frame(Sim& sim, float t)
	{
		const Ride& r = *sim.Get(id);
		const Plan& p = sim.PlanOf(id);
		AssertClearOfRow(r);
		const RideState* rs = StateOf(sim, id);
		assert(!(rs && rs->recovery == Recovery::Reverse && (rs->backing == RideState::Backing::Static || rs->backing == RideState::Backing::Room)));
		assert(p.recovery != Recovery::TurnBack && p.recovery != Recovery::GiveUp);
		if (p.ask) {
			assert(InRow(p.askOn) && (r.direction ? p.askTo < r.along : p.askTo > r.along) && p.askGap >= -r.front);
			if (!asks++) {
				asked = t;
				askAt = r.along;
				askTo = p.askTo;
				askOn = p.askOn;
			}
			if (grant) Grant(sim, id);
		}
		if (past < 0 && PastRow(*sim.Get(id))) past = t;
	}
};

static void RunRow(Sim& sim, RowWatch& watch, float seconds)
{
	for (int frame = 0; frame < 30 * seconds && watch.past < 0; ++frame) {
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		watch.Frame(sim, frame / 30.0f);
	}
	assert(watch.asks && watch.past > 0);
}

//the horse the game sent at the row from the verge, and the bicycle it sent the other way, each alone: the lane model alone never backs
//for the row or the tables and never gives up on them, stood with no line it can start it asks for a way round, granted it is past
static void TestBarricadeRow()
{
	Road road = Load("crimson-188.txt");
	RowWatch horse, bike;
	{
		Sim sim;
		sim.road = &road;
		RowBlockers(sim.blockers);
		Ride r = Horse(road, 0x21E8, 0, 69200, 0);
		r.across = 253;
		r.mayAsk = true;
		sim.Add(r);
		horse.id = r.id;
		RunRow(sim, horse, 90);
	}
	{
		Sim sim;
		sim.road = &road;
		RowBlockers(sim.blockers);
		Ride r = Bike(road, 0x2226, 1, 72550, 0);
		r.across = -85;
		r.mayAsk = true;
		sim.Add(r);
		bike.id = r.id;
		RunRow(sim, bike, 120);
	}
	printf("barricade row: the horse asks at %.0f s at %.0f on %08X for %.0f and is past at %.0f s, the bicycle asks at %.0f s at %.0f on %08X for %.0f and is past "
		   "at %.0f s\n",
		horse.asked, horse.askAt, horse.askOn, horse.askTo, horse.past, bike.asked, bike.askAt, bike.askOn, bike.askTo, bike.past);
}

//the game's patrol horse as its profile measures it, a patrol that may not turn back and may be planned a way round
static Ride RowHorse(const Road& road)
{
	Ride r = Horse(road, 0x21E4, 0, 69200, 0);
	r.wheelbase = r.front + r.rear;
	r.across = 253;
	r.mayTurn = false;
	r.mayAsk = true;
	return r;
}

//the game's second run at the row: the patrol horse, the bicycle started 3 s later the other way, and a traveller's horse walking the
//other way far beyond. neither backs for a static nor gives up: the horse stood with no line it can start asks, the bicycle at its own
//short body threads the gap or asks where it is held, and granted their ways both are past each other and the row
static void TestBarricadeRowLease()
{
	Road road = Load("crimson-188.txt");
	Sim sim;
	sim.road = &road;
	RowBlockers(sim.blockers);
	sim.Add(RowHorse(road));
	Ride traveller = Horse(road, 0x21E9, 1, 75900, .45f);
	traveller.controlled = false;
	sim.Add(traveller);
	Ride bike = Bike(road, 0x2226, 1, 72549, 0);
	bike.front = bike.rear = 43;
	bike.across = -89;
	bike.mayAsk = true;
	RowWatch horse, cycle;
	horse.id = 0x21E4;
	cycle.id = bike.id;
	for (int frame = 0; frame < 30 * 120 && (horse.past < 0 || cycle.past < 0); ++frame) {
		if (frame == 30 * 3) sim.Add(bike);
		sim.Tick(1.0f / 30);
		AssertExplained(sim);
		horse.Frame(sim, frame / 30.0f);
		if (frame >= 30 * 3) cycle.Frame(sim, frame / 30.0f);
	}
	assert(horse.asks && horse.past > 0 && cycle.past > 0);
	printf("barricade row lease: the horse asks at %.0f s on %08X and is past at %.0f s, the bicycle asked %u times and is past at %.0f s\n", horse.asked, horse.askOn,
		horse.past, cycle.asks, cycle.past);
}

//the game's patrol horse alone at the row: it asks before it ever backs or gives up, granted it is past the row and the tables. its way
//refused, the ladder goes on as it always has and the horse surrenders the spot there
static void TestBarricadeRowAlone()
{
	Road road = Load("crimson-188.txt");
	RowWatch granted;
	{
		Sim sim;
		sim.road = &road;
		RowBlockers(sim.blockers);
		sim.Add(RowHorse(road));
		granted.id = 0x21E4;
		RunRow(sim, granted, 90);
	}
	float refusedAt = -1, surrendered = -1;
	{
		Sim sim;
		sim.road = &road;
		RowBlockers(sim.blockers);
		sim.Add(RowHorse(road));
		for (int frame = 0; frame < 30 * 180 && surrendered < 0; ++frame) {
			sim.Tick(1.0f / 30);
			AssertExplained(sim);
			const Plan& p = sim.PlanOf(0x21E4);
			if (p.ask && refusedAt < 0) {
				refusedAt = frame / 30.0f;
				sim.Get(0x21E4)->mayAsk = false;
			}
			assert(refusedAt >= 0 || (p.recovery == Recovery::None && !p.reverse));
			if (refusedAt >= 0 && (p.recovery == Recovery::Reverse || p.recovery == Recovery::GiveUp)) surrendered = frame / 30.0f;
		}
		assert(refusedAt >= 0 && surrendered > refusedAt);
	}
	printf("barricade row alone: asks at %.0f s on %08X at %.0f for %.0f, past at %.0f s; refused at %.0f s the ladder answers at %.0f s\n", granted.asked,
		granted.askOn, granted.askAt, granted.askTo, granted.past, refusedAt, surrendered);
}

//the holder of a single file stretch rolling in with its nose past the stretch's end and its centre not yet: it is short of the
//stretch and committed, its lease stands and the other way, stood at its hold point, still waits
static void TestLeaseNoseIn()
{
	Road road = Even(10000, 200);
	State state;
	Section s;
	s.id = 1;
	s.begin = 3000;
	s.end = 4000;
	s.hold[0] = 2550;
	s.hold[1] = 4450;
	s.held = 1;
	s.grantee = 2;
	state.sections.push_back(s);
	Ride waiting = Make(road, 1, 0, 2400, 0), holder = Make(road, 2, 1, 4100, 3);
	RideState ws, hs;
	const std::vector<Body> bodies = {MakeBody(waiting, &ws, road, 0, 0, waiting.along, waiting.across), MakeBody(holder, &hs, road, 0, 1, holder.along, holder.across)};
	assert(bodies[1].s0 < s.end && holder.along > s.end);
	UpdateLeases(state, 0, bodies, 1.0f / 30);
	const Section& after = state.sections.front();
	assert(after.held == 1 && after.grantee == 2 && !MayEnter(after, 0, true));
	puts("lease nose in: the holder with its nose in the stretch keeps its lease, the other way waits");
}

static void Timing()
{
	Road road = Load("188-sloan.txt");
	Sim sim;
	sim.road = &road;
	for (uint32_t i = 0; i < 16; ++i) sim.Add(Make(road, 1 + i, i % 2, 2000 + i * 4000, 8, i < 12));
	auto began = std::chrono::steady_clock::now();
	for (int frame = 0; frame < 300; ++frame) sim.Tick(1.0f / 30);
	double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() / 300;
	printf("step: %.3f ms with 16 rides on a %u node road\n", ms, uint32_t(road.nodes.size()));
}

static void TestTightTurnRoundSweepHalf()
{
	Road road = Straight(6000, [](float, float& l, float& r) { l = r = 180; });
	DriveState state;
	Plan plan;
	plan.recovery = Recovery::TurnBack;
	plan.speed = 4;
	Vehicle scooter;
	scooter.wheelbase = 35;
	scooter.steerLimit = 0.55f;
	scooter.halfWidth = 22;
	scooter.front = 40;
	scooter.rear = 35;
	scooter.braking = 4;
	scooter.accel = 3;
	Pose pose{{60, 1000, 0}, 0};
	Station at = At(road, 1000);
	Command c = Drive(state, road, 0, plan, at, pose, 0, scooter, kFar, 1.0f / 60);
	assert(std::isfinite(c.sweepHalf) && c.sweepHalf >= scooter.halfWidth);
	assert(std::isfinite(c.look) && c.look > 0);
	printf("tight turn round: sweepHalf %.1f (halfWidth %.1f) look %.1f\n", c.sweepHalf, scooter.halfWidth, c.look);
}

static const struct {
	const char* name;
	void (*run)();
} kTests[] = {{"TestParse", TestParse}, {"TestBendSections", TestBendSections}, {"TestLanes", TestLanes}, {"TestInstalledLanes", TestInstalledLanes},
	{"TestLocate", TestLocate}, {"TestProject", TestProject}, {"TestProjectBend", TestProjectBend}, {"TestLinks", TestLinks},
	{"TestOpenRoadNeverStops", TestOpenRoadNeverStops}, {"TestOncomingPass", TestOncomingPass}, {"TestFollow", TestFollow},
	{"TestPassParked", TestPassParked}, {"TestQueueStands", TestQueueStands}, {"TestQueueOneWide", TestQueueOneWide}, {"TestPersonHold", TestPersonHold}, {"TestSingleFile", TestSingleFile}, {"TestWidths", TestWidths}, {"TestStandOff", TestStandOff},
	{"TestSoak", TestSoak}, {"TestClosedLoop", TestClosedLoop}, {"TestTurnBack", TestTurnBack}, {"TestMineOnLane", TestMineOnLane},
	{"TestMineWiderThanPaved", TestMineWiderThanPaved}, {"TestReachClosed", TestReachClosed}, {"TestReachClosedMeeting", TestReachClosedMeeting}, {"TestAsksOnlyForStatics", TestAsksOnlyForStatics}, {"TestUnseenHold", TestUnseenHold}, {"TestMountTurnsWhereItStands", TestMountTurnsWhereItStands}, {"TestFrustrationGap", TestFrustrationGap},
	{"TestRoundWall", TestRoundWall}, {"TestRoundMeeting", TestRoundMeeting}, {"TestRoundAwaitsGround", TestRoundAwaitsGround}, {"TestRoundStaggered", TestRoundStaggered},
	{"TestRoundMine", TestRoundMine}, {"TestRoundDropped", TestRoundDropped}, {"TestBarricadeRow", TestBarricadeRow}, {"TestBarricadeRowLease", TestBarricadeRowLease}, {"TestBarricadeRowAlone", TestBarricadeRowAlone}, {"TestLeaseNoseIn", TestLeaseNoseIn}, {"TestTightTurnRoundSweepHalf", TestTightTurnRoundSweepHalf}, {"Timing", Timing}};

//with no argument lists the tests, else runs the one named
int main(int argc, char** argv)
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	for (const auto& test : kTests) {
		if (argc < 2) puts(test.name);
		else if (!strcmp(argv[1], test.name)) {
			test.run();
			return 0;
		}
	}
	return argc < 2 ? 0 : 2;
}

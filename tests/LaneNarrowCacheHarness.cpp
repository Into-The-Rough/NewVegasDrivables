//one scripted run fed to two states, one stepping with kept narrows and one through a copy of the step that detects
//every frame, compared field by field every frame, with detection counted against the frames whose inputs changed
#include "dynamics/DriverModel.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace Lanes;

static void Check(bool ok, const char* what, int frame = -1)
{
	if (ok) return;
	std::fprintf(stderr, "FAIL %s (frame %d)\n", what, frame);
	std::exit(1);
}

template<class T>
static bool Bits(const T& a, const T& b)
{
	return !std::memcmp(&a, &b, sizeof(T));
}

#define SAME(f) Bits(a.f, b.f)

static bool SameNarrow(const Narrow& a, const Narrow& b)
{
	return SAME(begin) && SAME(end) && SAME(baked) && SAME(bendOnly) && SAME(bend) && SAME(hold);
}

static bool SameNarrows(const std::vector<Narrow>& a, const std::vector<Narrow>& b)
{
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); ++i)
		if (!SameNarrow(a[i], b[i])) return false;
	return true;
}

static bool SameSection(const Section& a, const Section& b)
{
	return SAME(id) && SAME(road) && SAME(begin) && SAME(end) && SAME(priority) && SAME(held) && SAME(grantee) && SAME(granted) && SAME(waiting)
		&& SAME(admitted) && SAME(baked) && SAME(conflict) && SAME(bendOnly) && SAME(bend) && SAME(hold) && SAME(inside) && SAME(swinging)
		&& SAME(idle) && SAME(advanced) && SAME(retreat) && SAME(lapsedRide);
}

static bool SamePlan(const Plan& a, const Plan& b)
{
	return SAME(id) && SAME(speed) && SAME(accel) && SAME(stop) && SAME(wait) && SAME(mode) && SAME(blocker) && SAME(section) && SAME(gap)
		&& SAME(borrowing) && SAME(reverse) && SAME(horn) && SAME(recovery) && SAME(stuck) && SAME(grade) && SAME(frustration) && SAME(line)
		&& SAME(lateral) && SAME(profileStep);
}

static bool SameRide(const RideState& a, const RideState& b)
{
	return SAME(id) && SAME(direction) && SAME(seen) && SAME(anchor) && SAME(stuck) && SAME(spent) && SAME(parked) && SAME(mode)
		&& SAME(modeSince) && SAME(lTarget) && SAME(shiftLaid) && SAME(shiftStart) && SAME(segments) && SAME(decisionIn) && SAME(safe)
		&& SAME(clear) && SAME(blockerRef) && SAME(section) && SAME(recovery) && SAME(waited) && SAME(reverses) && SAME(reverseTries)
		&& SAME(holding) && SAME(yieldTo) && SAME(retreatTo) && SAME(frustration) && SAME(horn) && SAME(surrenders);
}

static void Compare(const State& a, const State& b, const std::vector<Plan>& pa, const std::vector<Plan>& pb, int frame)
{
	Check(a.sections.size() == b.sections.size(), "section count", frame);
	for (size_t i = 0; i < a.sections.size(); ++i) Check(SameSection(a.sections[i], b.sections[i]), "section fields and order", frame);
	Check(SAME(nextSection) && SAME(clock) && SAME(unexplained), "state counters", frame);
	for (uint32_t i = 0; i < kMaxRides; ++i) Check(SameRide(a.rides[i], b.rides[i]), "ride state", frame);
	Check(pa.size() == pb.size(), "plan count", frame);
	for (size_t i = 0; i < pa.size(); ++i) Check(SamePlan(pa[i], pb[i]), "plan fields", frame);
}

//the sections pass as it stood when it detected every frame, the hold points from the road
static void ReferenceReconcile(State& state, uint32_t roadIndex, const Road& road, const std::vector<Narrow>& narrows)
{
	const uint32_t roadId = roadIndex;
	const float length = road.length;
	std::vector<Section> kept;
	for (const Section& s : state.sections)
		if (s.road != roadId) kept.push_back(s);
	for (const Narrow& n : narrows) {
		Section fresh;
		const Section* was = nullptr;
		for (const Section& s : state.sections)
			if (s.road == roadId && s.begin <= n.end && s.end >= n.begin && (!was || std::fabs(s.begin - n.begin) < std::fabs(was->begin - n.begin))) was = &s;
		Section s = was ? *was : fresh;
		if (!was) s.id = state.nextSection++;
		s.road = roadId;
		s.begin = n.begin;
		s.end = n.end;
		s.baked = n.baked;
		s.bendOnly = n.bendOnly;
		s.bend = n.bend;
		s.hold[0] = (std::max)(0.0f, n.begin - kHoldClear - LaneReturn(road, n.begin, 1));
		s.hold[1] = (std::min)(length, n.end + kHoldClear + LaneReturn(road, n.end, 0));
		kept.push_back(s);
	}
	state.sections.swap(kept);
}

//the step detecting every ridden road's narrows every frame
static void ReferenceStep(State& state, const Input& input, std::vector<Plan>& out)
{
	out.clear();
	state.unexplained = 0;
	const float dt = std::isfinite(input.dt) ? Clamp(input.dt, 0, .25f) : 0.0f;
	state.clock += dt;
	if (!input.roads || !input.rides) return;
	for (auto& s : state.rides) s.seen = false;
	static std::vector<std::vector<Body>> bodies;
	ProjectRides(input, Slot, state, bodies);
	for (uint32_t i = 0; i < input.rideCount; ++i) {
		const Ride& ride = input.rides[i];
		if (ride.road >= input.roadCount) continue;
		if (RideState* rs = Slot(state, ride.id)) {
			if (rs->direction != ride.direction) {
				uint32_t turns = rs->surrenders;
				float closed = rs->roadClosed;
				uint8_t closedWay = rs->closedWay;
				*rs = {};
				rs->id = ride.id;
				rs->direction = ride.direction;
				rs->surrenders = turns;
				rs->roadClosed = closed;
				rs->closedWay = closedWay;
			}
			rs->seen = true;
			rs->parked = std::fabs(ride.speed) < kStaticSpeed ? rs->parked + dt : 0.0f;
		}
	}
	for (auto& s : state.rides)
		if (s.id && !s.seen) s = {};
	std::vector<Narrow> narrows;
	std::vector<std::vector<float>> dividers(input.roadCount);
	for (uint32_t r = 0; r < input.roadCount; ++r) {
		if (!input.roads[r].ready) continue;
		if (bodies[r].empty()) {
			state.sections.erase(std::remove_if(state.sections.begin(), state.sections.end(), [r](const Section& s) { return s.road == r; }), state.sections.end());
			continue;
		}
		float widest[2] = {0, 0}, present[2] = {0, 0}, lock = 0;
		for (const Body& b : bodies[r]) {
			if (b.ride->kind != Kind::Bike) widest[b.direction] = (std::max)(widest[b.direction], b.ride->halfWidth);
			present[b.direction] = (std::max)(present[b.direction], b.ride->halfWidth);
			if (b.ride->kind != Kind::Bike && b.ride->kind != Kind::Horse) lock = (std::max)(lock, b.ride->turnRadius > 0 ? b.ride->turnRadius : kTurnRadiusDefault);
		}
		for (uint8_t d = 0; d < 2; ++d)
			if (widest[d] <= 0) widest[d] = present[d] > 0 ? present[d] : widest[1 - d] > 0 ? widest[1 - d]
																							: input.roads[r].trafficHalfWidth;
		DetectNarrows(input.roads[r], input.blockers ? &input.blockers[r] : nullptr, widest[0], widest[1], kLockLargest > 0 ? kLockLargest : lock, narrows);
		Divide(input.roads[r], input.blockers ? &input.blockers[r] : nullptr, present[0], present[1], dividers[r]);
		ReferenceReconcile(state, r, input.roads[r], narrows);
		UpdateLeases(state, r, bodies[r], dt);
	}
	for (uint32_t i = 0; i < input.rideCount; ++i) {
		const Ride& ride = input.rides[i];
		if (!ride.controlled || ride.road >= input.roadCount || !input.roads[ride.road].ready) continue;
		RideState* rs = Slot(state, ride.id);
		if (!rs) continue;
		Plan plan;
		PlanRide(state, input, bodies, ride, *rs, dt, plan, dividers[ride.road]);
		out.push_back(plan);
	}
}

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
	Check(!Prepare(road), "straight road prepares");
	return road;
}

static Road Narrowed(float length, float from, float to)
{
	return Straight(length, [&](float y, float& l, float& r) { l = r = y >= from && y <= to ? 150.0f : 300.0f; });
}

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
	for (int i = 0; i < 40; ++i) {
		add();
		y += 100;
	}
	for (uint32_t i = 0; i < nodes; ++i) {
		add();
		heading += turn / nodes;
		x += std::sin(heading) * 100;
		y += std::cos(heading) * 100;
	}
	for (int i = 0; i < 40; ++i) {
		add();
		x += std::sin(heading) * 100;
		y += std::cos(heading) * 100;
	}
	Check(!Prepare(road), "bent road prepares");
	return road;
}

static Road Load(const char* name)
{
	std::ifstream file(std::string("config/drivables/patrols/falloutnv_esm-0DA726/") + name);
	Check(file.good(), "road file opens, run from the repo root");
	std::stringstream text;
	text << file.rdbuf();
	Road road;
	Check(Parse(text.str().c_str(), road) && !Prepare(road), "road file parses");
	return road;
}

static Ride Make(const Road& road, uint32_t id, uint32_t onRoad, uint8_t direction, float along, float speed, bool controlled = true)
{
	Ride ride;
	ride.id = id;
	ride.road = onRoad;
	ride.direction = direction;
	ride.along = along;
	ride.across = Lane(road, along, direction, ride.halfWidth);
	ride.speed = speed;
	ride.cruise = 6;
	ride.controlled = controlled;
	ride.kind = KindOf(ride.halfWidth, false);
	return ride;
}

static Blocker Wall(float begin, float end, float low, float high, uint32_t ref)
{
	Blocker b;
	b.begin = begin;
	b.end = end;
	b.low = low;
	b.high = high;
	b.ref = ref;
	return b;
}

//every key input on its own: the same inputs keep the narrows, any one changed detects again, and what comes back is
//always what detection gives
static void TestKey()
{
	Road road = Narrowed(8000, 3000, 3600);
	std::vector<Blocker> blockers{Wall(5700, 5900, -40, 300, 7)};
	RoadNarrows kept;
	std::vector<Narrow> fresh;
	auto expect = [&](const Road& r, const std::vector<Blocker>* b, float w0, float w1, float lock, uint32_t detections, const char* what) {
		const std::vector<Narrow>& got = Narrows(kept, r, b, w0, w1, lock);
		DetectNarrows(r, b, w0, w1, lock, fresh);
		Check(SameNarrows(got, fresh), what);
		Check(kept.detections == detections, what);
	};
	expect(road, &blockers, 90, 90, 1265, 1, "first call detects");
	Check(kept.narrows.size() == 2, "a width narrow and a blocker narrow");
	expect(road, &blockers, 90, 90, 1265, 1, "same inputs keep");
	std::vector<Blocker> copy = blockers;
	expect(road, &copy, 90, 90, 1265, 1, "an equal blocker list keeps");
	copy[0].high = 280;
	expect(road, &copy, 90, 90, 1265, 2, "a blocker's across detects");
	copy[0].ref = 8;
	expect(road, &copy, 90, 90, 1265, 3, "a blocker's ref detects");
	copy.push_back(Wall(6500, 6600, 0, 300, 9));
	expect(road, &copy, 90, 90, 1265, 4, "an added blocker detects");
	expect(road, &copy, 120, 90, 1265, 5, "way 0's widest detects");
	expect(road, &copy, 120, 110, 1265, 6, "way 1's widest detects");
	expect(road, &copy, 120, 110, 720, 7, "the lock detects");
	std::vector<Blocker> empty;
	expect(road, &empty, 120, 110, 720, 8, "an emptied list detects");
	expect(road, nullptr, 120, 110, 720, 8, "no blockers keep an empty list's narrows");
	Road moved = road;
	expect(moved, nullptr, 120, 110, 720, 8, "an equal road elsewhere keeps");
	moved.nodes[40].left = 120;
	Check(!Prepare(moved), "moved road prepares");
	expect(moved, nullptr, 120, 110, 720, 9, "a node's reach detects");
	Road paved = moved;
	paved.nodes[40].pavedLeft = 100;
	Check(!Prepare(paved), "repaved road prepares");
	expect(paved, nullptr, 120, 110, 720, 10, "a node's left carriageway detects");
	paved.nodes[41].pavedRight = 100;
	Check(!Prepare(paved), "repaved road prepares");
	expect(paved, nullptr, 120, 110, 720, 11, "a node's right carriageway detects");
	Road bent = Bent(1.05f, 450);
	expect(bent, nullptr, 120, 110, 720, 12, "another road detects");
	expect(bent, nullptr, 120, 110, -0.0f, 13, "a lock of minus zero is not zero");
	expect(bent, nullptr, 120, 110, 0.0f, 14, "zero after minus zero detects");
	puts("narrow key: every input detects alone, equal inputs keep");
}

struct Run {
	std::vector<Road> roads;
	std::vector<std::vector<Blocker>> blockers;
	std::vector<Ride> rides;
	State cached, reference;
	NarrowCache cache;
	std::vector<Plan> cachedPlans, referencePlans;
	uint32_t seen[2] = {};

	Input Inputs(float dt)
	{
		Input in;
		in.roads = roads.data();
		in.roadCount = uint32_t(roads.size());
		in.blockers = blockers.data();
		in.rides = rides.data();
		in.rideCount = uint32_t(rides.size());
		in.dt = dt;
		return in;
	}

	//one frame through both, then the rides move as the reference planned
	void Frame(int frame, const bool detect[2])
	{
		const float dt = 1.0f / 30;
		const Input in = Inputs(dt);
		ReferenceStep(reference, in, referencePlans);
		Step(cached, in, cache, cachedPlans);
		Compare(cached, reference, cachedPlans, referencePlans, frame);
		for (uint32_t r = 0; r < 2; ++r) {
			const uint32_t now = cache.roads[r].detections;
			if (now - seen[r] != (detect[r] ? 1u : 0u)) {
				std::fprintf(stderr, "road %u detected %u times on frame %d, %u expected\n", r, now - seen[r], frame, detect[r] ? 1 : 0);
				Check(false, "detection runs exactly on the frames whose inputs changed", frame);
			}
			seen[r] = now;
		}
		for (Ride& ride : rides) {
			const Plan* p = Find(referencePlans, ride.id);
			if (!ride.controlled || !p) continue;
			if (p->reverse) ride.speed = (std::max)(-kReversePace, ride.speed - ride.braking * dt);
			else ride.speed += (std::max)(-ride.braking * dt, (std::min)(ride.accel * dt, p->speed - ride.speed));
			const Road& road = roads[ride.road];
			ride.along = (std::max)(0.0f, (std::min)(road.length, ride.along + (ride.direction ? -1 : 1) * ride.speed * dt * kUnitsPerMetre));
			float t = (std::min)(1.0f, std::fabs(ride.speed) * dt * kUnitsPerMetre / (std::max)(1.0f, p->profileStep));
			ride.across = p->lateral[0] + (p->lateral[1] - p->lateral[0]) * t;
		}
	}

	Ride* Get(uint32_t id)
	{
		for (Ride& r : rides)
			if (r.id == id) return &r;
		return nullptr;
	}
};

//two roads, a narrowed straight with an oncoming pair meeting at its narrow and a bend, through every change of input
static void TestScript()
{
	Run run;
	run.roads = {Narrowed(9000, 4000, 4800), Bent(1.05f, 450)};
	run.blockers.assign(2, {});
	const Road& straight = run.roads[0];
	const Road& bend = run.roads[1];
	run.rides.push_back(Make(straight, 1, 0, 0, 2600, 6));
	run.rides.push_back(Make(straight, 2, 0, 1, 6200, 6));
	run.rides.push_back(Make(straight, 3, 0, 0, 1200, 6));
	run.rides.push_back(Make(straight, 4, 0, 1, 8600, 0, false));
	run.rides.push_back(Make(bend, 5, 1, 0, 2000, 6));
	run.rides.push_back(Make(bend, 6, 1, 1, 6000, 6));
	uint32_t leases = 0, holds = 0, waits = 0;
	Ride parkedOnBend = run.rides.back();
	for (int frame = 0; frame < 1200; ++frame) {
		bool detect[2] = {frame == 0, frame == 0};
		//road 0's blockers: a wall added then taken away
		if (frame == 150) {
			run.blockers[0].push_back(Wall(7000, 7300, 20, 300, 0x51));
			detect[0] = true;
		}
		if (frame == 300) {
			run.blockers[0].clear();
			detect[0] = true;
		}
		//the parked ride on road 0 widens past the rest of its way
		if (frame == 360) {
			run.Get(4)->halfWidth = 120;
			detect[0] = true;
		}
		//a lock bound ride's lock changes, the lock passed is the fleet's largest so nothing does
		if (frame == 420) run.Get(1)->turnRadius = 900;
		//road 0 replaced in place by another geometry, then by an equal copy of itself in a fresh buffer
		if (frame == 480) {
			run.roads[0] = Narrowed(9000, 4400, 5600);
			detect[0] = true;
		}
		if (frame == 540) {
			Road copy = run.roads[0];
			run.roads[0] = std::move(copy);
		}
		//road 1 emptied of bodies, then refilled with what it had, then with a wider ride
		if (frame == 600)
			run.rides.erase(std::remove_if(run.rides.begin(), run.rides.end(), [](const Ride& r) { return r.road == 1; }), run.rides.end());
		if (frame == 700) {
			parkedOnBend.speed = 0;
			parkedOnBend.controlled = false;
			run.rides.push_back(parkedOnBend);
		}
		if (frame == 800) {
			run.Get(6)->halfWidth = 110;
			detect[1] = true;
		}
		//a blocker on road 1 the same frame road 0's parked ride narrows back
		if (frame == 900) {
			run.blockers[1].push_back(Wall(1000, 1100, 100, 400, 0x52));
			run.Get(4)->halfWidth = 90;
			detect[0] = detect[1] = true;
		}
		run.Frame(frame, detect);
		for (const Section& s : run.cached.sections) {
			leases += s.held < 2;
			waits += s.waiting[0] > 0 || s.waiting[1] > 0;
		}
		for (const Plan& p : run.cachedPlans) holds += p.wait == Wait::Oncoming;
		if (frame == 650) {
			for (const Section& s : run.cached.sections) Check(s.road != 1, "an emptied road keeps no sections", frame);
		}
	}
	//the run is only a proof if leases were taken and rides held for them
	Check(leases > 0 && holds > 0, "the script exercises leases and holds");
	Check(run.cache.roads[0].detections == 6 && run.cache.roads[1].detections == 3, "detection totals");
	printf("narrow script: 1200 frames over 2 roads match detection every frame bit for bit, %u lease frames, %u hold plans, %u waiting frames, "
		   "detected %u and %u times\n",
		leases, holds, waits, run.cache.roads[0].detections, run.cache.roads[1].detections);
}

//the open road case that cost a millisecond: one horse alone on the longest road, cached against detection every frame
static void Timing()
{
	Run run;
	run.roads = {Load("crimson-188.txt")};
	run.blockers.assign(1, {});
	Ride horse = Make(run.roads[0], 1, 0, 0, 1000, 8);
	horse.livingMount = true;
	horse.halfWidth = 40;
	horse.kind = KindOf(horse.halfWidth, true);
	run.rides.push_back(horse);
	const Input in = run.Inputs(1.0f / 30);
	double cachedMs = 0, referenceMs = 0;
	for (int frame = 0; frame < 300; ++frame) {
		auto began = std::chrono::steady_clock::now();
		ReferenceStep(run.reference, in, run.referencePlans);
		auto mid = std::chrono::steady_clock::now();
		Step(run.cached, in, run.cache, run.cachedPlans);
		auto done = std::chrono::steady_clock::now();
		if (frame) {
			referenceMs += std::chrono::duration<double, std::milli>(mid - began).count();
			cachedMs += std::chrono::duration<double, std::milli>(done - mid).count();
		}
		Compare(run.cached, run.reference, run.cachedPlans, run.referencePlans, frame);
	}
	Check(run.cache.roads[0].detections == 1, "one detection for an unchanged road");
	printf("narrow timing: one horse on a %u node road, %.3f ms a step detecting every frame, %.3f ms with kept narrows\n", uint32_t(run.roads[0].nodes.size()),
		referenceMs / 299, cachedMs / 299);
}

int main()
{
	TestKey();
	TestScript();
	Timing();
	puts("lane narrow cache passed");
}

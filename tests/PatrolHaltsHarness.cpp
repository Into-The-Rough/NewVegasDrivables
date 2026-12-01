#include "drivables/PatrolHalts.h"
#include "dynamics/DriverModel.h"
#include "src/LaneDrive.h"
#include <cassert>
#include <cstdio>

using namespace Drivables::PatrolHalts;

static Group Column(float seconds, std::initializer_list<float> alongs, uint8_t way = 0)
{
	Group g;
	g.seconds = seconds;
	g.way = way;
	for (float along : alongs) {
		Member& m = g.members[g.count++];
		m.vehicle = 0x100 + g.count;
		m.present = true;
		m.along = along;
		m.direction = way;
	}
	return g;
}

static Events Tick(Group& g, float dt, bool arrived = false, bool opposing = false, double roll = .5)
{
	Seen seen;
	seen.headArrived = arrived;
	seen.opposing = opposing;
	return Step(g, seen, dt, roll);
}

//runs the halt out to its first departure, which is the first in its order and alone
static void RunToDeparture(Group& g)
{
	uint32_t departed = 0;
	for (int i = 0; i < 100000 && !departed; ++i) {
		departed = Tick(g, 1).departed;
		assert(g.phase != Phase::Riding);
	}
	assert(departed == 1u << g.order[0] && g.members[g.order[0]].stage == Stage::Leaving);
}

static void TestLength()
{
	assert(!Halts(0) && !Halts(-5) && !Halts(NAN) && !Halts(INFINITY) && Halts(.5f));
	assert(Length(0, .5) == 0 && Length(-1, .5) == 0);
	for (double roll = 0; roll <= 1; roll += .05) {
		float length = Length(90, roll);
		assert(length >= 90 && length <= 180);
	}
	assert(Length(90, 0) == 90 && Length(90, 1) == 180 && Length(90, -3) == 90 && Length(90, 7) == 180 && Length(90, NAN) == 90);
}

static void TestNoHaltBeforeArrival()
{
	Group g = Column(60, {9000, 8300, 7600});
	for (int i = 0; i < 300; ++i) {
		Events ev = Tick(g, 1);
		assert(!ev.halted && !ev.departed && g.phase == Phase::Riding);
	}
	for (uint32_t i = 0; i < g.count; ++i) assert(g.members[i].stage == Stage::Riding);
}

static void TestHaltTogether()
{
	Group g = Column(60, {9000, 8300, 7600});
	Events ev = Tick(g, 1, true, false, .25);
	assert(ev.halted && !ev.departed && g.phase == Phase::Halted && g.length == 75);
	for (uint32_t i = 0; i < g.count; ++i) assert(g.members[i].stage == Stage::Halted);
	assert(g.ordered == 3 && g.order[0] == 0 && g.order[1] == 1 && g.order[2] == 2);
	//a follower that passed another stands nearer the end and sets off before it, the leader always first
	Group passed = Column(60, {8000, 8300, 8800});
	Tick(passed, 1, true);
	assert(passed.order[0] == 0 && passed.order[1] == 2 && passed.order[2] == 1);
	//the other way the end lies at the low along
	Group back = Column(60, {1000, 1700, 1200}, 1);
	Tick(back, 1, true);
	assert(back.order[0] == 0 && back.order[1] == 2 && back.order[2] == 1);
	//a member riding the other way when its group halts is not part of the halt
	Group other = Column(60, {9000, 8300, 7600});
	other.members[2].direction = 1;
	Tick(other, 1, true);
	assert(other.members[2].stage == Stage::Riding && other.ordered == 2);
}

static void TestLeaveAfterLength()
{
	Group g = Column(60, {9000, 8300, 7600});
	Tick(g, 1, true, false, 0);
	assert(g.length == 60);
	for (int s = 0; s < 59; ++s) assert(!Tick(g, 1).departed && g.phase == Phase::Halted);
	Events ev = Tick(g, 1);
	assert(ev.departed == 1u && g.phase == Phase::Leaving && g.members[0].from == 0);
	assert(g.members[1].stage == Stage::Halted && g.members[2].stage == Stage::Halted);
}

static void TestOpposingHold()
{
	Group g = Column(30, {9000, 8300});
	Tick(g, 1, true, false, 0);
	for (int s = 0; s < 30 + 200; ++s) assert(!Tick(g, 1, false, true).departed);
	//the road clearing lets it go at once
	assert(Tick(g, 1, false, false).departed == 1u);
	//a road that never clears holds it for the patience and no longer
	Group stuck = Column(30, {9000, 8300});
	Tick(stuck, 1, true, false, 0);
	float held = 0;
	while (!(Tick(stuck, 1, false, true).departed & 1)) held += 1;
	assert(held >= 30 + kOpposingPatience - 2 && held <= 30 + kOpposingPatience + 2);
}

static void TestColumnOrder()
{
	Group g = Column(30, {9000, 8300, 7600});
	Tick(g, 1, true, false, 0);
	RunToDeparture(g);
	//the follower waits while the leader turns
	for (int s = 0; s < 20; ++s) assert(!Tick(g, 1).departed);
	g.members[0].direction = 1;
	Tick(g, 1);
	assert(g.members[0].stage == Stage::Riding);
	//and while the leader rides back toward it, until it is a gap past
	g.members[0].along = 8300 - kPassedBy + 1;
	assert(!Tick(g, 1).departed);
	g.members[0].along = 8300 - kPassedBy;
	Events ev = Tick(g, 1);
	assert(ev.departed == 2u && !ev.late && g.members[1].stage == Stage::Leaving);
	//the last follower waits on the one before it, not on the leader that is long gone
	g.members[0].along = 0;
	assert(!Tick(g, 1).departed);
	g.members[1].direction = 1;
	g.members[1].along = 7600 - kPassedBy;
	ev = Tick(g, 1);
	assert(ev.departed == 4u && !ev.rideOn);
	g.members[2].direction = 1;
	ev = Tick(g, 1);
	assert(ev.rideOn && g.phase == Phase::Riding && g.way == 1);
	for (uint32_t i = 0; i < g.count; ++i) assert(g.members[i].stage == Stage::Riding);
	//and it halts again at the other end, nearest that end first
	g.members[0].along = 300;
	g.members[1].along = 900;
	g.members[2].along = 600;
	ev = Tick(g, 1, true);
	assert(ev.halted && g.order[0] == 0 && g.order[1] == 2 && g.order[2] == 1);
}

static void TestPatience()
{
	Group g = Column(30, {9000, 8300});
	Tick(g, 1, true, false, 0);
	RunToDeparture(g);
	//a leader that never turns round lets its follower go after the patience
	float waited = 0;
	Events ev;
	while (!((ev = Tick(g, 1)).departed & 2)) waited += 1;
	assert(waited >= kSetOffPatience - 2 && waited <= kSetOffPatience + 1 && (ev.late & 2));
	//and a group never waits for ever on a rider that set off and never turned
	g.members[1].direction = 1;
	float riding = 0;
	while (!Tick(g, 1).rideOn) riding += 1, assert(riding < kLeavePatience + 5);
	assert(g.phase == Phase::Riding && g.members[0].stage == Stage::Leaving && Head(g) == 1);
	//the late rider is no head, the one that rides on is
	assert(g.way == 1);
}

static void TestAbsent()
{
	//a leader gone before its group arrives hands the head to the next rider
	Group g = Column(30, {9000, 8300, 7600});
	g.members[0].present = false;
	assert(Head(g) == 1);
	Events ev = Tick(g, 1, true, false, 0);
	assert(ev.halted && g.ordered == 2 && g.order[0] == 1 && g.order[1] == 2);
	RunToDeparture(g);
	assert(g.members[1].stage == Stage::Leaving);
	//a follower gone mid halt is stepped over, the next waits on the one before it that is still there
	Group h = Column(30, {9000, 8300, 7600});
	Tick(h, 1, true, false, 0);
	RunToDeparture(h);
	h.members[1].present = false;
	h.members[0].direction = 1;
	h.members[0].along = 7600 - kPassedBy;
	ev = Tick(h, 1);
	assert(ev.departed == 4u);
	//every rider gone, nothing moves
	Group none = Column(30, {9000});
	none.members[0].present = false;
	assert(Head(none) < 0 && !Tick(none, 1, true).halted);
}

static void TestDropped()
{
	Group g = Column(30, {9000, 8300});
	g.members[1].mayReturn = false;
	Events ev = Tick(g, 1, true);
	assert(ev.dropped && !ev.halted && g.members[0].stage == Stage::Riding && g.members[1].stage == Stage::Riding);
}

static void TestTurnRequest()
{
	using namespace Lanes;
	Road road;
	for (float y = 0; y <= 6000.5f; y += 100) {
		Node node;
		node.point = {0, y, 0};
		node.left = node.right = 300;
		road.nodes.push_back(node);
	}
	assert(!Prepare(road));
	auto plan = [&](bool turn, Kind kind) {
		State state;
		Ride ride;
		ride.id = 7;
		ride.along = 3000;
		ride.across = Lane(road, 3000, 0, ride.halfWidth);
		ride.cruise = 8;
		ride.kind = kind;
		ride.turnRound = turn;
		std::vector<Blocker> blockers;
		Input in;
		in.roads = &road;
		in.roadCount = 1;
		in.blockers = &blockers;
		in.rides = &ride;
		in.rideCount = 1;
		in.dt = 1 / 30.0f;
		std::vector<Plan> plans;
		Step(state, in, plans);
		const Plan* p = Find(plans, 7);
		assert(p);
		return *p;
	};
	const Plan asked = plan(true, Kind::Car);
	assert(asked.recovery == Recovery::TurnBack);
	assert(plan(false, Kind::Car).recovery == Recovery::None);
	assert(plan(true, Kind::Combination).recovery != Recovery::TurnBack);
	//the drive takes a turn back as the three point turn round
	DriveState drive;
	Station station = At(road, 3000);
	station.across = Lane(road, 3000, 0, 90);
	Pose pose{{station.centre.x + station.across, station.centre.y, 0}, station.heading};
	Command command = Drive(drive, road, 0, asked, station, pose, 0, Vehicle{}, kFar, 1 / 30.0f);
	assert(command.turn == Turn::Turning);
}

int main()
{
	TestLength();
	TestNoHaltBeforeArrival();
	TestHaltTogether();
	TestLeaveAfterLength();
	TestOpposingHold();
	TestColumnOrder();
	TestPatience();
	TestAbsent();
	TestDropped();
	TestTurnRequest();
	puts("patrol halts: halts at its head's arrival, a drawn watch, the road clear, leader first then column order, patience, the lane turn asked");
	return 0;
}

#define main NavigationMain
#include "tests/CarNavigationHarness.cpp"
#undef main
#include "dynamics/CarRaceNavigation.h"
#include "dynamics/RaceContactPolicy.h"
//the production car grid: seven opponents in rows of two, the player last beside the seventh
constexpr unsigned kAi = 7, kPlayer = 100;
constexpr float kFront = 8000, kRow = 1200, kLane = 360;

static Car Racer(float distance, float lane, unsigned id, float speed = 0)
{
	Car car = Place(distance, lane, id);
	car.topSpeed = 33.04f;
	car.braking = 5;
	car.cornerAcceleration = 7.65f;
	car.speed = speed;
	return car;
}

static Driver Competitor(float aggression = 0)
{
	Driver driver;
	driver.personality = RaceContactPolicy::Competitor({aggression, .65f, .8f, .7f});
	return driver;
}

static Command Once(const Car& car, const Car* traffic, unsigned count, Nav::State& state, Driver& driver)
{
	World world;
	auto access = Access(world);
	access.query = ClearWorld;
	return Nav::Drive(track, state, driver, car, traffic, count, .02f, access);
}

//behind in race distance, along the route and short of our nose, and driving the route's way
static bool Behind(const Car& car, const Car& other)
{
	auto ours = At(track, car.distance), theirs = At(track, other.distance);
	float aligned = std::cos(Angle(other.heading - std::atan2(theirs.forward.x, theirs.forward.y)));
	Point nose{std::sin(car.heading), std::cos(car.heading), 0};
	return other.distance < car.distance && Dot(other.p - car.p, ours.forward) < 0 && Dot(other.p - car.p, nose) < car.halfLength
		&& aligned > .5f && other.speed * aligned > .5f;
}

//the chosen line crosses the other car's lane, or ends in it closer than we are now
static bool Across(const Car& car, float lane, const Car& other)
{
	float gap = std::fabs(lane - other.lateral);
	return (lane - other.lateral) * (car.lateral - other.lateral) < 0
		|| (gap < TrafficWidth(car, other, kTrafficFollowingMargin) && gap + 5 < std::fabs(car.lateral - other.lateral));
}

struct Field {
	Car cars[kAi], player;
	Nav::State states[kAi];
	Driver drivers[kAi];
	EscapeLease leases[kAi];
	float racks[kAi]{};
	unsigned after = kAi - 1;
};

//one frame of the field with production's lease, planner rotation and back-out wiring. the player
//floors a quicker car, about the hotrod's launch, up its grid lane at the route's pace into the cars
//ahead and passes through them, only the opponents' commands are judged. returns the frames that stopped or
//reversed for a car behind without crossing into its lane
static unsigned Step(Field& field, float time, float dt, unsigned& braked, unsigned& crossed)
{
	World world;
	Car before[kAi + 1];
	for (unsigned i = 0; i < kAi; ++i) before[i] = field.cars[i];
	before[kAi] = field.player;
	EscapeCandidate candidates[kAi];
	for (unsigned i = 0; i < kAi; ++i)
		candidates[i] = {field.cars[i].id, field.states[i].stuck >= 1.2f || field.states[i].mode == Nav::Mode::Reversing || field.states[i].pushID};
	for (unsigned i = 0; i < kAi; ++i) Nav::LocalLease(field.leases[i], field.cars[i], field.cars, candidates, kAi, time);
	unsigned planner = kAi;
	for (unsigned n = 1; n <= kAi; ++n) {
		unsigned i = (field.after + n) % kAi;
		if (field.states[i].valid && time < field.states[i].nextPlan) continue;
		planner = field.after = i;
		break;
	}
	Command commands[kAi];
	unsigned stopped = 0;
	for (unsigned i = 0; i < kAi; ++i) {
		Car traffic[kAi];
		unsigned count = 0;
		for (unsigned j = 0; j <= kAi; ++j)
			if (j != i) traffic[count++] = before[j];
		auto access = Access(world);
		access.query = ClearWorld;
		access.time = time;
		access.plan = planner == i;
		access.priority = !field.leases[i].owner || field.leases[i].owner == field.cars[i].id;
		access.hounded = kPlayer;
		for (unsigned j = 0; j < kAi; ++j)
			if (j != i && field.cars[j].id == field.leases[i].owner)
				access.yieldBack = Nav::NeedsRoom(field.states[j]) && Nav::YieldBack(field.cars[i], field.cars[j]);
		commands[i] = Nav::Drive(track, field.states[i], field.drivers[i], field.cars[i], traffic, count, dt, access);
		const Car* blocker = nullptr;
		for (unsigned j = 0; j < count; ++j)
			if (field.drivers[i].pathStop == PathStop::Vehicle && traffic[j].id == field.drivers[i].pathBlocker) blocker = traffic + j;
		if (!blocker || field.states[i].path.reverse || !Behind(field.cars[i], *blocker)) continue;
		bool stop = field.states[i].target < .2f || commands[i].reverse > 0 || field.states[i].mode == Nav::Mode::Reversing;
		if (Across(field.cars[i], field.states[i].path.lane, *blocker)) {
			crossed += stop;
			continue;
		}
		if (commands[i].brake > 0) ++braked;
		if (stop) {
			std::printf("stop for a car behind t %.2f car %u blocker %u along %.0f speed %.1f/%.1f lane %.0f/%.0f/%.0f\n", time, i, blocker->id,
				blocker->distance - field.cars[i].distance, field.cars[i].speed, blocker->speed, field.cars[i].lateral,
				field.states[i].path.lane, blocker->lateral);
			std::fflush(stdout);
			++stopped;
		}
	}
	for (unsigned i = 0; i < kAi; ++i) Step(field.cars[i], commands[i], dt, field.racks[i]);
	float speed = (std::min)(Pace(track, field.player.distance, field.player, {1, 1, 1, 1}), field.player.speed + 5 * dt);
	field.player = Racer(field.player.distance + (field.player.speed + speed) * .5f * kUnits * dt, kLane, kPlayer, speed);
	return stopped;
}

static void Grid(float dt)
{
	Field field;
	for (unsigned i = 0; i < kAi; ++i) {
		field.cars[i] = Racer(kFront - kRow * (i / 2), i % 2 ? kLane : -kLane, i + 1);
		field.drivers[i] = Competitor(std::fmod(.3f + i * .15f, 1.0f));
		if (!i) field.drivers[i].personality = {1, 1, 1, 1};
		field.drivers[i].lane = field.drivers[i].laneTarget = field.cars[i].lateral;
	}
	field.player = Racer(kFront - kRow * (kAi / 2), kLane, kPlayer);
	unsigned stops[3]{}, braked = 0, crossed = 0;
	float marks[3] = {2, 4, 10};
	for (float time = 0; time < 12; time += dt) {
		unsigned stopped = Step(field, time, dt, braked, crossed);
		for (unsigned m = 0; m < 3; ++m)
			if (time < marks[m]) stops[m] += stopped;
		assert(!stopped);
	}
	std::printf("grid dt %.3f: stops for a car behind by 2 s %u, by 4 s %u, by 10 s %u, frames braking for one %u, stops crossing into its lane %u, player at %.0f leader at %.0f\n",
		dt, stops[0], stops[1], stops[2], braked, crossed, field.player.distance, field.cars[0].distance);
}

static void Bumper()
{
	//a road too narrow to pass on, the player right on the opponent's bumper and much quicker
	float wide = track.halfWidth;
	track.halfWidth = 170;
	for (float speed : {0.0f, 3.0f, 8.0f}) {
		Car car = Racer(kFront, 0, 1, speed);
		Car player = Racer(kFront - 2 * car.halfLength - 20, 0, kPlayer, speed + 8);
		Nav::State state;
		Driver driver = Competitor();
		Command cmd = Once(car, &player, 1, state, driver);
		assert(cmd.throttle > .95f && !cmd.brake && driver.pathBlocker != kPlayer && state.hit.id != kPlayer);
	}
	//two opponents nose to tail: the front one drives on, the one behind follows it and sheds a
	//dangerous closing speed itself
	for (float closing : {3.0f, 12.0f}) {
		Car front = Racer(kFront, 0, 1, 6), back = Racer(kFront - 2 * front.halfLength - 30, 0, 2, 6 + closing);
		Nav::State frontState, backState;
		Driver frontDriver = Competitor(), backDriver = Competitor();
		Command ahead = Once(front, &back, 1, frontState, frontDriver);
		Command behind = Once(back, &front, 1, backState, backDriver);
		assert(ahead.throttle > .95f && !ahead.brake && frontDriver.pathBlocker != 2);
		assert(backDriver.pathBlocker == 1 && std::fabs(backState.lead - 6) < .01f);
		if (closing > 10) assert(behind.brake > .95f && !behind.throttle);
	}
	track.halfWidth = wide;
	std::puts("PASS a quicker car on the bumper never stops the car ahead of it, the following car follows and brakes instead");
}

static void Ahead()
{
	float wide = track.halfWidth;
	track.halfWidth = 170;
	Car car = Racer(kFront, 0, 1, 8);
	//stopped and slower cars ahead are braked for as before
	for (float speed : {0.0f, 2.0f}) {
		Car other = Racer(kFront + 2 * car.halfLength + 150, 0, 2, speed);
		Nav::State state;
		Driver driver = Competitor();
		Command cmd = Once(car, &other, 1, state, driver);
		assert(driver.pathBlocker == 2 && cmd.brake > 0 && !cmd.throttle);
	}
	//behind in race distance but physically ahead, a lapped car or one counted from an old sample
	Car lapped = Racer(kFront + 2 * car.halfLength + 150, 0, 2);
	lapped.distance = kFront - 5000;
	Nav::State state;
	Driver driver = Competitor();
	Command cmd = Once(car, &lapped, 1, state, driver);
	assert(driver.pathBlocker == 2 && cmd.brake > 0 && !cmd.throttle);
	//spun round behind us and driving away, or slower than us: it never reaches our path
	for (float heading : {0.0f, kPi}) {
		Car spun = Racer(kFront - 2 * car.halfLength - 200, 0, 2, heading ? 8.0f : 4.0f);
		spun.heading = Angle(spun.heading + heading);
		Nav::State state;
		Driver driver = Competitor();
		Command cmd = Once(car, &spun, 1, state, driver);
		assert(cmd.throttle > .95f && !cmd.brake && driver.pathBlocker != 2);
	}
	track.halfWidth = wide;
	std::puts("PASS stopped, slower and physically ahead cars are still braked for, a spun or slower car behind is not");
}

static void Across()
{
	//a car closing from behind in the other lane: holding our lane ignores it, moving across into
	//its lane is still our collision to avoid
	Car car = Racer(kFront, -150, 1, 8);
	Car other = Racer(kFront - 600, 150, 2, 16);
	for (float lane : {-150.0f, 150.0f}) {
		Nav::Path path = Nav::Build(track, car, lane, 2500);
		Nav::Hit hit = Nav::TrafficRoom(track, path, &other, 1);
		if (lane < 0) assert(hit.stop == PathStop::Clear);
		else assert(hit.stop == PathStop::Vehicle && hit.id == 2);
	}
	//crossing right through its lane to the far side is ours to avoid as well
	Car middle = Racer(kFront - 600, 0, 2, 16);
	assert(Nav::TrafficRoom(track, Nav::Build(track, car, 300, 2500), &middle, 1).id == 2);
	assert(Nav::TrafficRoom(track, Nav::Build(track, car, -300, 2500), &middle, 1).stop == PathStop::Clear);
	//backing out toward it is always ours to avoid
	Car close = Racer(kFront - 2 * car.halfLength - 100, -150, 2, 3);
	Nav::Path back = Nav::Build(track, car, -150, 600, true);
	assert(Nav::TrafficRoom(track, back, &close, 1).id == 2);
	std::puts("PASS a lane change across into a closing car's lane and a back-out toward it are still avoided");
}

//a rounded rectangle turning right, the long straight first, evenly spaced like the route files
static Point Circuit(float s)
{
	constexpr float kLong = 24000, kShort = 8000, kRadius = 3000, kArc = kPi / 2 * kRadius;
	Point corner{0, 0, 0};
	float heading = 0;
	for (unsigned side = 0; side < 4; ++side) {
		float straight = side % 2 ? kShort : kLong;
		Point forward{std::sin(heading), std::cos(heading), 0}, right{forward.y, -forward.x, 0};
		if (s <= straight) return corner + forward * s;
		corner = corner + forward * straight;
		s -= straight;
		Point centre = corner + right * kRadius;
		float turn = (std::min)(s, kArc) / kRadius;
		if (s <= kArc) return centre - right * (kRadius * std::cos(turn)) + forward * (kRadius * std::sin(turn));
		corner = centre - right * (kRadius * std::cos(kPi / 2)) + forward * kRadius;
		s -= kArc;
		heading += kPi / 2;
	}
	return corner;
}

static void Edge()
{
	//a slow kart out beyond the lane limit, beside the rail, with a much quicker kart closing in the
	//lane inside it. it holds its line while the quicker one passes, is not hit and comes back in after
	float wide = track.halfWidth;
	track.halfWidth = 360;
	for (float dt : {.02f, 1.0f / 30}) {
		auto kart = [](Car car) {
			car.halfWidth = 65.52f;
			car.halfLength = 86;
			car.wheelbase = 92;
			car.topSpeed = 25;
			car.cornerAcceleration = 12.9f;
			return car;
		};
		Car car = kart(Racer(kFront, -290, 1, 5)), quick = kart(Racer(kFront - 1200, -120, 2, 22));
		car.topSpeed = 15;
		float limit = track.halfWidth - std::hypot(car.halfWidth, car.halfLength) - Nav::kRailTrackingMargin;
		Nav::State state;
		Driver driver = Competitor();
		driver.lane = driver.laneTarget = car.lateral;
		World world;
		float rack = 0, slowest = car.speed, back = -1;
		for (float time = 0; time < 12; time += dt) {
			auto access = Access(world);
			access.query = ClearWorld;
			access.time = time;
			Command cmd = Nav::Drive(track, state, driver, car, &quick, 1, dt, access);
			bool behind = quick.distance < car.distance + car.halfLength + quick.halfLength;
			if (behind) {
				if (state.target < .2f || cmd.reverse > 0) {
					std::printf("edge stop t %.2f lateral %.0f lane %.0f speed %.2f blocker %u\n", time, car.lateral, state.path.lane, car.speed, driver.pathBlocker);
					std::fflush(stdout);
					assert(false);
				}
				slowest = (std::min)(slowest, car.speed);
			}
			Step(car, cmd, dt, rack);
			quick = kart(Racer(quick.distance + quick.speed * kUnits * dt, -120, 2, 22));
			assert(BodyGap(car, quick) > 0);
			assert(std::fabs(car.lateral) + car.halfWidth <= track.halfWidth);
			if (!behind && back < 0 && std::fabs(car.lateral) <= limit + 25) back = time;
		}
		std::printf("edge dt %.3f: slowest %.1f m/s while the quicker kart passed, back inside the lane limit at %.1f s\n", dt, slowest, back);
		assert(slowest > 3 && back > 0);
	}
	track.halfWidth = wide;
	std::puts("PASS a kart beside the rail holds its line for a quicker kart passing inside it and merges back after");
}

int main()
{
	float perimeter = 2 * (24000 + 8000) + 2 * kPi * 3000;
	track.count = (unsigned)(perimeter / 200);
	track.length = perimeter;
	track.halfWidth = 550;
	for (unsigned i = 0; i < track.count; ++i) track.points[i] = Circuit(perimeter * i / track.count);
	Bumper();
	Ahead();
	Across();
	Edge();
	for (float dt : {.02f, 1.0f / 30}) Grid(dt);
	std::puts("PASS the field races up the grid without stopping for the quicker player behind, at 2, 4 and 10 seconds");
	return 0;
}

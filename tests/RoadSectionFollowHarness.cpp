#include "../dynamics/RoadSectionFollow.h"
#include "../drivables/AiMountReins.h"
#include "../dynamics/MineKeepOut.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <string_view>

using namespace RoadSectionFollow;

static unsigned failures = 0;
static void Check(bool result, const char* name)
{
	std::printf("%s %s\n", result ? "PASS" : "FAIL", name);
	if (!result) ++failures;
}

static Route Straight(float width = 180, bool passing = true)
{
	Route route;
	for (unsigned i = 0; i <= 20; ++i)
		route.nodes.push_back({ { 0, i * 150.0f, 0 }, width, 35, 5, passing });
	Prepare(route);
	return route;
}

static Probes Open(const Frame& frame)
{
	Probes probes;
	for (auto& lane : probes.lanes) lane = { true, true, frame.range, frame.range };
	return probes;
}

static Input Start()
{
	Input input;
	input.dt = 1.0f / 60;
	return input;
}

//flat ground between two limits with one box standing on it, swept and read the way the game's queries sweep and read a lane
struct Yard {
	float left, right, near, far;
	float groundLeft, groundRight;
};

static float Gap(const Yard& yard, Point p)
{
	return std::hypot((std::max)({yard.left - p.x, 0.0f, p.x - yard.right}), (std::max)({yard.near - p.y, 0.0f, p.y - yard.far}));
}

static Clearance Sweep(const Yard& yard, const Input& in, const Course& course)
{
	Clearance lane;
	const float range = Distance(in.pose.point, course.probeTarget);
	lane.complete = true;
	lane.solid = lane.person = range;
	auto ground = [&](Point p) {
		return p.x >= yard.groundLeft && p.x <= yard.groundRight;
	};
	lane.supported = ground(course.probeMid);
	for (float side : {-in.halfWidth, in.halfWidth})
		lane.supported = lane.supported && ground({course.probeTarget.x + std::cos(course.heading) * side, course.probeTarget.y - std::sin(course.heading) * side, 0});
	Point from = in.pose.point;
	const float nearLength = Distance(in.pose.point, course.probeMid), farLength = Distance(course.probeMid, course.probeTarget);
	const float nearRange = nearLength + farLength > 0 ? range * nearLength / (nearLength + farLength) : range * .5f;
	for (unsigned part = 0; part < 2; ++part) {
		Point to = part ? course.probeTarget : course.probeMid;
		float length = Distance(from, to);
		for (float along = 0; along <= length && length > 1; along += 5) {
			Point p = Lerp(from, to, along / length);
			if (course.beyond > 0)
				for (float side : {-in.halfWidth, in.halfWidth})
					lane.supported = lane.supported && ground({p.x + (to.y - from.y) / length * side, p.y - (to.x - from.x) / length * side, 0});
			if (Gap(yard, p) < in.halfWidth) lane.solid = (std::min)(lane.solid, part ? nearRange + along / length * (range - nearRange) : along / length * nearRange);
		}
		from = to;
	}
	return lane;
}

struct Ridden {
	float seconds = 0, least = 1.0e9f, leftmost = 0, rightmost = 0, backed = 0;
	bool beside = false;
	State state;
	Input in;
};

//a ride driven by the follower's own commands through a yard, the lanes swept in the order and on the terms the game sweeps them
static Ridden Ride(const Route& road, const Yard& yard, float halfWidth, float limit)
{
	Ridden ride;
	State& state = ride.state;
	Input& in = ride.in;
	in = Start();
	in.halfWidth = halfWidth;
	in.pose.point.y = 900;
	state.progress = 900;
	for (; ride.seconds < limit && state.phase == Phase::Driving; ride.seconds += in.dt) {
		Frame frame = Plan(road, state, in);
		Probes probes;
		bool parkedPass = state.parkedPass, solid = false;
		if (frame.valid) {
			bool parked = false;
			for (unsigned i : {1u, 0u, 2u}) {
				if (i == 0 && !state.side && parked && frame.parkedCourse.allowed && !frame.searching) {
					frame.courses[0] = frame.parkedCourse;
					parkedPass = true;
				}
				if (!frame.courses[i].allowed) continue;
				bool needed = i == 1 || (state.side ? int(i) == state.side + 1 : Clear(probes.lanes[1]) ? probes.lanes[1].solid < frame.range || state.snagged >= kSnagPatience
																										: !probes.lanes[1].supported);
				if (!needed) continue;
				probes.lanes[i] = Sweep(yard, in, frame.courses[i]);
				if (i != 1 || !probes.lanes[1].supported || probes.lanes[1].solid >= frame.courses[1].range) continue;
				probes.stands = solid = true;
				for (int side : {-1, 1}) {
					Point begin = frame.courses[side + 1].probeMid, end = frame.courses[side + 1].probeTarget;
					float span = Distance(begin, end), nearest = INFINITY;
					if (span <= 1) continue;
					for (float x : {yard.left, yard.right})
						for (float y : {yard.near, yard.far})
							nearest = (std::min)(nearest, -side * ((x - begin.x) * (end.y - begin.y) - (y - begin.y) * (end.x - begin.x)) / span);
					probes.sideGap[side + 1] = nearest - in.halfWidth;
				}
				Point from = frame.parkedCourse.probeMid, to = frame.parkedCourse.probeTarget;
				float length = Distance(from, to);
				if (length <= 1) continue;
				float nearSide = INFINITY;
				for (float x : {yard.left, yard.right})
					for (float y : {yard.near, yard.far})
						nearSide = (std::min)(nearSide, ((x - from.x) * (to.y - from.y) - (y - from.y) * (to.x - from.x)) / length);
				parked = probes.parked = true;
				probes.parkedGap = nearSide - in.halfWidth;
			}
			if ((probes.parked || state.snagged >= kSnagPatience || state.backOff > 0 || (state.side && state.searched && state.solidAhead)) && std::fabs(in.speed) < 1.5f) probes.behind = 150;
			if (!state.side) state.solidAhead = solid;
			state.parkedPass = parkedPass;
		}
		Command command = Step(state, frame, in, probes);
		ride.beside = ride.beside || std::string_view(command.reason) == "going round beside the road";
		float want = command.reverse > 0 ? -kBackPace : command.throttle > 0 ? command.pace
			: command.brake > 0                                              ? 0
																			 : in.speed;
		in.speed += WanderSteer::Clamp(want - in.speed, -4 * in.dt, 3 * in.dt);
		float travel = in.speed * WanderSteer::kUnitsPerMetre * in.dt;
		if (travel < 0) ride.backed -= travel;
		in.pose.heading += std::tan(command.steer * in.steerLimit) / in.wheelbase * travel;
		in.pose.point.x += std::sin(in.pose.heading) * travel;
		in.pose.point.y += std::cos(in.pose.heading) * travel;
		ride.least = (std::min)(ride.least, Gap(yard, in.pose.point));
		ride.leftmost = (std::min)(ride.leftmost, in.pose.point.x);
		ride.rightmost = (std::max)(ride.rightmost, in.pose.point.x);
		if (in.pose.point.y > yard.far + 600 && !state.side && std::fabs(in.pose.point.x) <= 150 - halfWidth) break;
	}
	return ride;
}

//a live mine's keep-out on the same ground, its lanes cut and its box measured the way the journey controls cut and measure them
struct Minefield {
	MineKeepOut::Mine mine;
	float groundLeft, groundRight;
};

static Clearance SweepMine(const Minefield& field, const Input& in, const Course& course, MineKeepOut::Cut& cut)
{
	//the ground alone, nothing stands on it
	Clearance lane = Sweep({1.0e6f, 1.0e6f, 1.0e6f, 1.0e6f, field.groundLeft, field.groundRight}, in, course);
	cut = MineKeepOut::Nearest(in.pose.point, course.probeMid, course.probeTarget, in.halfWidth, 0, &field.mine, 1);
	if (cut.refID && cut.room < lane.solid) lane.solid = cut.room;
	return lane;
}

static Ridden RideMine(const Route& road, const Minefield& field, float halfWidth, float limit)
{
	Ridden ride;
	State& state = ride.state;
	Input& in = ride.in;
	in = Start();
	in.halfWidth = halfWidth;
	in.pose.point.y = 900;
	state.progress = 900;
	for (; ride.seconds < limit && state.phase == Phase::Driving; ride.seconds += in.dt) {
		Frame frame = Plan(road, state, in);
		Probes probes;
		bool parkedPass = state.parkedPass, solid = false;
		if (frame.valid) {
			bool parked = false;
			for (unsigned i : {1u, 0u, 2u}) {
				if (i == 0 && !state.side && parked && frame.parkedCourse.allowed && !frame.searching) {
					frame.courses[0] = frame.parkedCourse;
					parkedPass = true;
				}
				if (!frame.courses[i].allowed) continue;
				bool needed = i == 1 || (state.side ? int(i) == state.side + 1 : Clear(probes.lanes[1]) ? probes.lanes[1].solid < frame.range || state.snagged >= kSnagPatience
																										: !probes.lanes[1].supported);
				if (!needed) continue;
				MineKeepOut::Cut cut;
				probes.lanes[i] = SweepMine(field, in, frame.courses[i], cut);
				if (i != 1 || !probes.lanes[1].supported || probes.lanes[1].solid >= frame.courses[1].range || !cut.refID) continue;
				probes.stands = solid = true;
				for (int side : {-1, 1}) {
					Point begin = frame.courses[side + 1].probeMid, end = frame.courses[side + 1].probeTarget;
					float span = Distance(begin, end), nearest = INFINITY;
					if (span <= 1) continue;
					for (const auto& corner : cut.corners)
						nearest = (std::min)(nearest, -side * ((corner.x - begin.x) * (end.y - begin.y) - (corner.y - begin.y) * (end.x - begin.x)) / span);
					probes.sideGap[side + 1] = nearest - in.halfWidth;
				}
				Point from = frame.parkedCourse.probeMid, to = frame.parkedCourse.probeTarget;
				float length = Distance(from, to);
				if (length <= 1) continue;
				float nearSide = INFINITY;
				for (const auto& corner : cut.corners)
					nearSide = (std::min)(nearSide, ((corner.x - from.x) * (to.y - from.y) - (corner.y - from.y) * (to.x - from.x)) / length);
				parked = probes.parked = true;
				probes.parkedGap = nearSide - in.halfWidth;
			}
			if ((probes.parked || state.snagged >= kSnagPatience || state.backOff > 0 || (state.side && state.searched && state.solidAhead)) && std::fabs(in.speed) < 1.5f) probes.behind = 150;
			if (!state.side) state.solidAhead = solid;
			state.parkedPass = parkedPass;
		}
		Command command = Step(state, frame, in, probes);
		ride.beside = ride.beside || std::string_view(command.reason) == "going round beside the road";
		float want = command.reverse > 0 ? -kBackPace : command.throttle > 0 ? command.pace
			: command.brake > 0                                              ? 0
																			 : in.speed;
		in.speed += WanderSteer::Clamp(want - in.speed, -4 * in.dt, 3 * in.dt);
		float travel = in.speed * WanderSteer::kUnitsPerMetre * in.dt;
		if (travel < 0) ride.backed -= travel;
		in.pose.heading += std::tan(command.steer * in.steerLimit) / in.wheelbase * travel;
		in.pose.point.x += std::sin(in.pose.heading) * travel;
		in.pose.point.y += std::cos(in.pose.heading) * travel;
		//how near the ride's middle comes to the mine
		ride.least = (std::min)(ride.least, std::hypot(in.pose.point.x - field.mine.x, in.pose.point.y - field.mine.y));
		ride.leftmost = (std::min)(ride.leftmost, in.pose.point.x);
		ride.rightmost = (std::max)(ride.rightmost, in.pose.point.x);
		if (in.pose.point.y > field.mine.y + field.mine.radius + 600 && !state.side && std::fabs(in.pose.point.x) <= 150 - halfWidth) break;
	}
	return ride;
}

//a horse reined by the follower along a winding road, how many times it swung one way and back within four seconds
static unsigned Swings(bool reined, bool& arrived)
{
	Route road;
	//its width changes from point to point as a built road's does, so the lane it keeps to steps sideways under it
	for (unsigned i = 0; i <= 80; ++i) road.nodes.push_back({{250 * std::sin(i * 100 / 350.0f), i * 100.0f, 0}, 150 + 40 * std::sin(i * 1.7f), 35, 5, true});
	road.keepRight = true;
	Prepare(road);
	State state;
	Input in = Start();
	in.halfWidth = 62.5f;
	in.wheelbase = 210;
	in.cruise = 3;
	if (reined) in.turn = ReinLaw::Mount(true, 75, .5f);
	in.pose.point = road.nodes[0].point;
	in.pose.heading = std::atan2(road.nodes[1].point.x - road.nodes[0].point.x, road.nodes[1].point.y - road.nodes[0].point.y);
	LivingMount::State horse{};
	horse.heading = in.pose.heading;
	LivingMount::Params params{708.75f, 91.875f, 183.75f, 75, 216.7685f, 140, 0, 0, 0, 0, 84.375f, .8f, .5f, 0, 0, 0, .5f, .3f};
	float turned[3] = {-100, -100, -100}, last = 0, reported = -100;
	unsigned swings = 0;
	for (float t = 0; t < 600 && state.phase == Phase::Driving; t += in.dt) {
		Frame frame = Plan(road, state, in);
		Probes probes;
		for (unsigned i = 0; i < 3; ++i) probes.lanes[i] = {true, true, frame.courses[i].range, frame.courses[i].range};
		Command command = Step(state, frame, in, probes);
		LivingMount::Output moved = LivingMount::Step(horse, params, AiMountReins::Reins({command.throttle, command.reverse, command.brake, command.steer, in.cruise, false, command.pace}), 91.875f, in.dt);
		in.pose.point.x += moved.worldX * in.dt;
		in.pose.point.y += moved.worldY * in.dt;
		in.pose.heading = horse.heading;
		in.speed = horse.speed / WanderSteer::kUnitsPerMetre;
		if (std::fabs(horse.yawRate) > 15) {
			float way = horse.yawRate > 0 ? 1.0f : -1.0f;
			if (last && way != last) {
				turned[0] = turned[1];
				turned[1] = turned[2];
				turned[2] = t;
			}
			last = way;
		}
		if (t - turned[0] <= 4 && t - reported > 6) {
			reported = t;
			++swings;
		}
	}
	arrived = state.phase == Phase::Arrived;
	return swings;
}

//a horse reined along a built road where its nodes crowd round a sharp bend as the strip narrows, how far short of the end it stops
static float Crowded(float& lost)
{
	Route road;
	road.nodes = {
		{{0.0f, 0.0f, 0.0f}, 226.65f, 80, 4, true}, {{36.8f, 147.1f, 0.5f}, 225.39f, 80, 4, true}, {{74.7f, 298.7f, 1.1f}, 224.22f, 80, 4, true},
		{{112.3f, 449.4f, 1.6f}, 224.22f, 80, 4, true}, {{149.1f, 596.4f, 2.1f}, 253.57f, 80, 4, true},
		{{187.9f, 751.7f, 2.7f}, 279.61f, 80, 4, true}, {{206.0f, 813.8f, 2.9f}, 284.71f, 80, 4, true},
		{{242.4f, 902.5f, 3.7f}, 284.71f, 80, 4, true}, {{281.1f, 970.1f, 3.9f}, 298.96f, 80, 4, true},
		{{330.7f, 1032.0f, 3.9f}, 308.99f, 80, 4, true}, {{397.1f, 1095.2f, 4.1f}, 272.00f, 80, 4, true},
		{{458.1f, 1135.9f, 4.3f}, 265.20f, 80, 4, true}, {{526.1f, 1169.0f, 4.5f}, 265.20f, 80, 4, true},
		{{598.9f, 1197.8f, 4.6f}, 467.81f, 80, 4, false}, {{678.3f, 1216.1f, 1.6f}, 500.00f, 80, 4, false},
		{{744.0f, 1218.0f, -4.6f}, 500.00f, 80, 4, false}, {{808.2f, 1218.0f, -9.8f}, 500.00f, 80, 4, false},
		{{824.0f, 1213.0f, -6.3f}, 472.21f, 80, 4, false}, {{959.2f, 1199.2f, -17.4f}, 472.21f, 80, 4, false},
		{{992.6f, 1192.6f, -17.4f}, 435.90f, 80, 4, false}, {{1009.2f, 1197.5f, -22.0f}, 74.78f, 80, 4, false},
		{{1024.8f, 1199.9f, -40.4f}, 74.78f, 80, 4, false}, {{1038.7f, 1196.0f, -40.4f}, 74.78f, 80, 4, false},
		{{1040.8f, 1179.2f, -40.6f}, 74.78f, 80, 4, false}, {{1068.8f, 1160.1f, -40.6f}, 80.05f, 80, 4, false},
		{{1111.4f, 1132.2f, -39.4f}, 80.05f, 80, 4, false}, {{1232.7f, 1046.8f, -30.3f}, 120.49f, 80, 4, false},
		{{1255.5f, 1031.1f, -27.2f}, 228.11f, 80, 4, false}, {{1322.5f, 1000.3f, -22.7f}, 218.27f, 80, 4, false},
		{{1399.9f, 977.1f, -21.5f}, 218.27f, 80, 4, true}, {{1498.8f, 956.9f, -24.4f}, 160.07f, 80, 4, false},
		{{1618.7f, 938.8f, -22.3f}, 128.27f, 80, 4, false}, {{1775.8f, 932.3f, -20.2f}, 128.27f, 80, 4, false},
		{{1932.9f, 925.7f, -18.2f}, 140.49f, 80, 4, false}, {{2090.9f, 931.6f, -17.2f}, 143.99f, 80, 4, false},
		{{2248.9f, 937.4f, -16.3f}, 210.91f, 80, 4, false}, {{2402.5f, 946.4f, -14.4f}, 288.81f, 80, 4, false},
		{{2556.0f, 955.5f, -12.6f}, 281.10f, 80, 4, false}, {{2711.6f, 961.7f, -8.9f}, 281.03f, 80, 4, false},
		{{2867.8f, 964.8f, -5.2f}, 281.03f, 80, 4, false}, {{3025.9f, 959.0f, -1.6f}, 261.73f, 80, 4, false},
		{{3184.1f, 953.2f, 2.0f}, 128.31f, 80, 4, false}};
	road.keepRight = true;
	Prepare(road);
	State state;
	Input in = Start();
	in.halfWidth = 62.5f;
	in.wheelbase = 210;
	in.cruise = 4;
	in.turn = ReinLaw::Mount(true, 75, .5f);
	in.pose.point = road.nodes[0].point;
	in.pose.heading = std::atan2(road.nodes[1].point.x - road.nodes[0].point.x, road.nodes[1].point.y - road.nodes[0].point.y);
	LivingMount::State horse{};
	horse.heading = in.pose.heading;
	LivingMount::Params params{708.75f, 91.875f, 183.75f, 75, 216.7685f, 140, 0, 0, 0, 0, 84.375f, .8f, .5f, 0, 0, 0, .5f, .3f};
	lost = 0;
	for (float t = 0; t < 600 && state.phase == Phase::Driving; t += in.dt) {
		Frame frame = Plan(road, state, in);
		if (!frame.valid) lost += in.dt;
		Probes probes;
		for (unsigned i = 0; i < 3; ++i) probes.lanes[i] = {true, true, frame.courses[i].range, frame.courses[i].range};
		Command command = Step(state, frame, in, probes);
		LivingMount::Output moved = LivingMount::Step(horse, params, AiMountReins::Reins({command.throttle, command.reverse, command.brake, command.steer, in.cruise, false, command.pace}), 91.875f, in.dt);
		in.pose.point.x += moved.worldX * in.dt;
		in.pose.point.y += moved.worldY * in.dt;
		in.pose.heading = horse.heading;
		in.speed = horse.speed / WanderSteer::kUnitsPerMetre;
	}
	return state.phase == Phase::Arrived ? 0 : road.distance.back() - state.progress;
}

int main()
{
	Route road = Straight();
	Check(road.ready && road.distance.back() == 3000, "recorded road prepares with measured length");
	Route bad = road;
	bad.nodes[1].point.y = 0;
	Check(Prepare(bad) != nullptr && !bad.ready, "duplicate points refuse the route");
	bad = road;
	bad.nodes[3].point.z = std::numeric_limits<float>::quiet_NaN();
	Check(Prepare(bad) != nullptr && !bad.ready, "invalid coordinate refuses the route");
	bad = road;
	bad.nodes[3].point.y += 5000;
	Check(Prepare(bad) != nullptr, "recording gap cannot become a desert shortcut");

	State state;
	Input in = Start();
	Frame frame = Plan(road, state, in);
	Check(frame.valid && frame.courses[0].allowed && frame.courses[2].allowed,
		"wide approved strip permits both modest passes");
	Command command = Step(state, frame, in, Open(frame));
	Check(command.throttle > 0 && command.brake == 0 && command.pace < .1f,
		"clear departure starts with a bounded speed increase");
	for (unsigned i = 0; i < 60; ++i) command = Step(state, frame, in, Open(frame));
	Check(state.phase == Phase::Driving && command.pace > 0 && command.pace <= kPaceRise * 61 * in.dt + .001f, "acceleration stays smooth across frames");
	state = {};
	command = Step(state, frame, in, {});
	Check(command.brake == 1 && command.throttle == 0, "unavailable sensing means stop");
	Probes probes = Open(frame);
	for (auto& p : probes.lanes) p.supported = false;
	command = Step(state, frame, in, probes);
	Check(command.brake == 1 && command.throttle == 0, "missing road support means stop");
	for (unsigned i = 0; i < 1900; ++i) Step(state, frame, in, {});
	Check(state.phase == Phase::Blocked, "persistent query failure ends stopped instead of stranding a seated rider");
	state = {};
	in.pose.point.z = -200;
	Check(!Plan(road, state, in).valid, "road under a bridge is not the recorded bridge");
	in.pose.point = { 250, 0, 0 };
	frame = Plan(road, state, in);
	Check(frame.valid && frame.rejoining && frame.speedLimit <= kRejoinPace
			&& !frame.courses[0].allowed && !frame.courses[2].allowed,
		"a ride shoved off the strip has a checked centre-only course back");
	{
		State shoved;
		Command back = Step(shoved, frame, in, Open(frame));
		Check(back.throttle > 0 && back.steer < 0 && back.brake == 0, "a ride off the strip steers back to the road");
		back = Step(shoved, frame, in, {});
		Check(back.throttle == 0 && back.brake == 1, "the way back still requires live clearance and ground support");
	}
	in.pose.point = {250, 0, -200};
	Check(!Plan(road, state, in).valid, "ground far below the road beside it is not the road's own verge");
	in.pose.point = {250, 0, 40};
	Check(Plan(road, state, in).valid, "a verge may stand off the road's level where the way back meets the road within its tolerance");
	in.pose.point = {250, 900, 0};
	Check(!Plan(road, state, in).valid, "a ride off the strip is never drawn back to a leg it stands past the end of");
	in.pose.point = {180 + kRejoinReach + 50, 0, 0};
	Check(!Plan(road, state, in).valid, "outside corridor does not seek across the desert");
	in.pose.point = { 0, 2000, 0 };
	Check(!Plan(road, state, in).valid, "relocated bike needs an explicit restored progress value");
	state.progress = 2000;
	Check(Plan(road, state, in).valid, "saved progress admits the same road location");
	in.pose.point = {147,2000,0};
	frame = Plan(road, state, in);
	Check(frame.valid && frame.rejoining && frame.speedLimit <= kRejoinPace
			&& !frame.courses[0].allowed && !frame.courses[2].allowed,
		"small clearance-margin overshoot has a slow checked centre-only return");
	command = Step(state, frame, in, Open(frame));
	Check(command.throttle > 0 && command.steer < 0 && command.brake == 0,
		"edge correction keeps steering instead of permanently applying the brake");
	command = Step(state, frame, in, {});
	Check(command.throttle == 0 && command.brake == 1,
		"edge correction still requires live clearance and ground support");
	in.pose.point.x = 181;
	frame = Plan(road, state, in);
	Check(frame.valid && frame.rejoining && !frame.courses[0].allowed && !frame.courses[2].allowed,
		"a ride just past the edge is steered back like one just inside it");

	in = Start();
	state = {};
	frame = Plan(road, state, in);
	probes = Open(frame);
	probes.lanes[1].person = 103;
	command = Step(state, frame, in, probes);
	Check(command.throttle == 0 && command.brake == 1, "room too short for a creep is a stand, not a crawl");

	in = Start();
	state = {};
	frame = Plan(road, state, in);
	probes = Open(frame);
	probes.lanes[1].supported = false;
	command = Step(state, frame, in, probes);
	Check(state.side != 0 && command.brake < 1, "a lane with no ground under it is left for a side lane that has");

	in = Start(); state = {};
	frame = Plan(road, state, in); probes = Open(frame);
	probes.lanes[1].person = 90;
	Step(state, frame, in, probes);
	Check(state.side == 0, "a person ahead is given time to walk on");
	for (float waited = 0; waited < kPersonPatience; waited += in.dt) Step(state, frame, in, probes);
	int firstSide = state.side;
	Check(firstSide != 0, "person ahead selects a modest pass");
	probes.lanes[firstSide + 1].solid = 0;
	bool heldSide = true, stopped = true;
	for (unsigned i = 0; i < 120; ++i) {
		command = Step(state, frame, in, probes);
		heldSide &= state.side == firstSide;
		stopped &= command.throttle == 0 && command.brake == 1;
	}
	Check(heldSide && stopped, "blocked passing side holds and brakes instead of alternating");
	probes = Open(frame);
	probes.lanes[firstSide + 1].solid = 0;
	state.passTime = 0;
	command = Step(state, frame, in, probes);
	Check(!state.side && state.progress < state.passUntil && command.throttle > 0,
		"a blocked pass short of its end returns to a clear centre");

	Route narrow = Straight(65);
	state = {}; frame = Plan(narrow, state, in); probes = Open(frame);
	probes.lanes[1].person = 80;
	bool waited = true;
	for (unsigned i = 0; i < 540; ++i) {
		command = Step(state, frame, in, probes);
		waited &= command.brake == 1 && !state.side && !state.squeezing && state.phase == Phase::Driving;
	}
	Check(waited, "narrow lane waits for a person through the ride's patience");
	for (unsigned i = 0; i < 120; ++i) command = Step(state, frame, in, probes);
	Check(state.squeezing && !state.side && state.phase == Phase::Driving && command.brake == 0 && command.pace > 0 && command.pace <= kSqueezePace,
		"a person who has not moved is then squeezed past at a creep");
	probes.lanes[1].person = frame.range;
	Step(state, frame, in, probes);
	Check(!state.squeezing, "the squeeze ends once the person is behind the ride");
	state = {}; probes = Open(frame);
	for (auto& p : probes.lanes) p.solid = 80;
	for (unsigned i = 0; i < 1860; ++i) command = Step(state, frame, in, probes);
	Check(state.phase == Phase::Blocked && command.brake == 1 && command.throttle == 0,
		"persistent wall ends in a stop without a reverse burst");
	state = {}; in.held = true;
	for (unsigned i = 0; i < 2400; ++i) Step(state, frame, in, probes);
	Check(state.stalled == 0 && state.phase == Phase::Driving, "seat hold does not consume the stall budget");
	in.held = false;
	Route noPassing = Straight(180, false);
	frame = Plan(noPassing, {}, in);
	Check(frame.valid && !frame.courses[0].allowed && !frame.courses[2].allowed,
		"route permission forbids passing even on a wide road");
	state = {}; state.side = 1; state.passTime = 2; state.passUntil = 500;
	command = Step(state, frame, in, Open(frame));
	Check(state.side == 0 && command.throttle > 0,
		"ending the passing strip rejoins a clear centre without waiting beyond the restriction");
	state = {}; state.side = 1; state.passTime = 2; state.passUntil = 500;
	probes = Open(frame); probes.lanes[1].solid = 300;
	command = Step(state, frame, in, probes);
	Check(state.side == 0 && command.throttle > 0,
		"farther obstacle does not strand the rider when a passing section ends");
	state = {}; state.side = 1; state.passTime = 2; state.passUntil = 500;
	probes.lanes[1].solid = 50;
	command = Step(state, frame, in, probes);
	Check(command.brake == 1 && command.throttle == 0,
		"passing section ending still waits when the centre is blocked nearby");
	state.side = 7;
	command = Step(state, frame, in, Open(frame));
	Check(command.brake == 1 && command.throttle == 0, "invalid saved control state fails stopped");

	Route corner;
	corner.nodes = { {{0,0,0},65,35,5,false}, {{0,150,0},65,35,5,false},
		{{0,300,0},65,35,5,false}, {{150,300,0},65,35,5,false}, {{300,300,0},65,35,5,false} };
	Prepare(corner);
	state = {}; state.progress = 150;
	in = Start(); in.pose.point.y = 150; in.speed = 5;
	frame = Plan(corner, state, in);
	Check(frame.valid && frame.courses[1].target.x <= 30,
		"narrow right angle shortens lookahead before the inside corner");
	Check(frame.speedLimit < 2, "braking plan sees the bend beyond shortened steering lookahead");
	state = {}; in = Start();
	bool cornerSafe = true;
	for (unsigned tick = 0; tick < 10000 && state.phase == Phase::Driving; ++tick) {
		frame = Plan(corner, state, in);
		command = Step(state, frame, in, Open(frame));
		cornerSafe &= frame.valid;
		in.speed = std::max(0.0f, in.speed + (command.throttle * 3 - command.brake * in.brakeDecel) * in.dt);
		in.pose.heading += command.steer * 1.5f * in.dt;
		in.pose.point.x += std::sin(in.pose.heading) * in.speed * 70 * in.dt;
		in.pose.point.y += std::cos(in.pose.heading) * in.speed * 70 * in.dt;
	}
	Check(cornerSafe && state.phase == Phase::Arrived,
		"feedback trajectory negotiates a narrow corner within the approved strip");
	if (!cornerSafe || state.phase != Phase::Arrived)
		std::printf("corner: safe %u phase %u at %.1f/%.1f progress %.1f reason %s\n",
			cornerSafe, (unsigned)state.phase, in.pose.point.x, in.pose.point.y, state.progress, command.reason);

	state = {}; in = Start();
	bool safe = true;
	for (unsigned tick = 0; tick < 10000 && state.phase == Phase::Driving; ++tick) {
		frame = Plan(road, state, in);
		command = Step(state, frame, in, Open(frame));
		safe &= frame.valid && command.throttle >= 0 && command.throttle <= 1
			&& command.brake >= 0 && command.brake <= 1 && command.pace <= in.cruise;
		float accel = command.throttle * 3 - command.brake * in.brakeDecel;
		in.speed = std::max(0.0f, in.speed + accel * in.dt);
		in.pose.point.y += in.speed * 70 * in.dt;
	}
	Check(safe && state.phase == Phase::Arrived && in.pose.point.y >= 2955 && in.pose.point.y <= 3045,
		"followed trip decelerates and arrives at its actual endpoint");
	if (!safe || state.phase != Phase::Arrived)
		std::printf("trip: safe %u phase %u y %.1f speed %.2f progress %.1f reason %s\n",
			safe, (unsigned)state.phase, in.pose.point.y, in.speed, state.progress, command.reason);

	//a ride standing past the end of a wide section, beside where the road narrows, keeps the section it is on
	Route necking;
	necking.nodes = {{{-480, -20, 0}, 464, 80, 20, true}, {{-240, 0, 0}, 500, 80, 20, true}, {{0, 0, 0}, 368, 80, 20, true},
		{{25, 14, 0}, 220, 80, 20, true}, {{169, 110, 0}, 220, 80, 20, true}, {{194, 414, 0}, 432, 80, 20, true},
		{{220, 571, 0}, 500, 80, 20, true}, {{260, 900, 0}, 500, 80, 20, true}};
	Prepare(necking);
	in = Start();
	in.pose.point = {160, -191, 0};
	in.pose.heading = .42f;
	state = {};
	state.progress = state.progressAnchor = necking.distance[1] + 60;
	frame = Plan(necking, state, in);
	state.progress = state.progressAnchor = frame.progress;
	Frame next = Plan(necking, state, in);
	Check(frame.valid && frame.progress == necking.distance[2] && next.valid && next.progress == frame.progress,
		"a ride past a wide section's end is not dropped by the narrower section after it");
	if (!next.valid) std::printf("necking: first %d at %.1f, next rejected (%s)\n", frame.valid, frame.progress, next.rejection);

	state = {}; in = Start(); frame = Plan(road, state, in);
	probes = Open(frame); in.speed = 4;
	for (auto& p : probes.lanes) p.solid = 100;
	command = Step(state, frame, in, probes);
	Check(command.brake == 1 && command.throttle == 0 && command.pace == 0,
		"emergency stop is not delayed by pace smoothing");
	in.dt = std::numeric_limits<float>::quiet_NaN();
	command = Step(state, frame, in, probes);
	Check(command.brake == 1 && command.throttle == 0, "invalid time fails stopped");
	{
		//each lane clear to its own horizon, the way the casts report an open road
		auto open = [](const Frame& f) {
			Probes p;
			for (unsigned i = 0; i < 3; ++i) p.lanes[i] = {true, true, f.courses[i].range, f.courses[i].range};
			return p;
		};
		auto ride = [&](const Route& route, float speed, float seconds, const char** reason = nullptr) {
			State snag;
			Input pedal = Start();
			pedal.pose.point = {0, 300, 0};
			pedal.speed = speed;
			snag.progress = snag.progressAnchor = 300;
			for (float t = 0; t < seconds; t += pedal.dt) {
				Frame f = Plan(route, snag, pedal);
				Command c = Step(snag, f, pedal, open(f));
				if (reason) *reason = c.reason;
			}
			return snag;
		};
		const char* reason = "";
		Check(ride(road, 0, kSnagPatience - .2f).side == 0, "a ride ordered on is given time to get under way");
		State stuck = ride(road, 0, kSnagPatience + .2f);
		Check(stuck.side != 0 && stuck.snagged < kSnagPatience, "a ride that makes no headway in a clear lane takes a clear side lane");
		Check(ride(road, 2, 3 * kSnagPatience).side == 0, "a moving ride in a clear lane keeps it");
		{
			//with room behind it a pinned ride first rolls back off what holds its wheel, then takes a line to the side and not straight on
			State pinned;
			Input pedal = Start();
			pedal.pose.point = {0, 300, 0};
			pedal.speed = 0;
			pinned.progress = pinned.progressAnchor = 300;
			Command c;
			auto run = [&](float seconds, float behind) {
				for (float t = 0; t < seconds; t += pedal.dt) {
					Frame f = Plan(road, pinned, pedal);
					Probes p = open(f);
					p.behind = behind;
					c = Step(pinned, f, pedal, p);
				}
			};
			run(kSnagPatience + .2f, 100);
			Check(c.reverse > 0 && c.throttle == 0 && pinned.side == 0 && std::string_view(c.reason) == "backing off a snag", "a pinned ride with room behind rolls back off the snag");
			run(kBackOff + .2f, 100);
			Check(c.reverse == 0 && pinned.side != 0, "then takes a line to the side, not the lane it was pinned in");
			State walled;
			walled.progress = walled.progressAnchor = 300;
			pinned = walled;
			run(kSnagPatience + .2f, 0);
			Check(c.reverse == 0 && pinned.backOff == 0, "with nothing clear behind it does not back");
		}
		{
			Route bank = Straight(180, true);
			State beside;
			beside.progress = beside.progressAnchor = 300;
			Input knocked = Start();
			knocked.pose.point = {230, 300, 80};
			Frame down = Plan(bank, beside, knocked);
			Check(down.valid && down.rejoining, "a ride on a bank beside the road has a course back down to it");
			knocked.pose.point = {100, 300, 80};
			Check(!Plan(bank, beside, knocked).valid, "a ride standing above the road inside its width is on another level");
		}
		State held = ride(Straight(180, false), 0, kSnagPatience + 1, &reason);
		Check(held.side == 0 && held.snagged >= kSnagPatience && std::string_view(reason) == "no headway in a clear lane",
			"a snagged ride on a no-passing stretch keeps its lane and says why");
	}
	{
		Route slow = Straight();
		for (auto& node : slow.nodes) node.speedLimit = 2;
		Prepare(slow);
		State paced;
		Input fast = Start();
		fast.cruise = 12;
		fast.limitScale = 3;
		Frame scaled = Plan(slow, paced, fast);
		Check(scaled.valid && std::fabs(scaled.speedLimit - 6) < .01f, "a road's limit scales with the pace of the ride on it");
		fast.limitScale = 1;
		scaled = Plan(slow, paced, fast);
		Check(scaled.valid && std::fabs(scaled.speedLimit - 2) < .01f, "an unscaled limit stands as written");

		Route hairpin;
		hairpin.nodes = {{{0, 0, 0}, 65, 35, 1.5f, false}, {{0, 150, 0}, 65, 35, 1.5f, false},
			{{0, 300, 0}, 65, 35, 1.5f, false}, {{150, 300, 0}, 65, 35, 1.5f, false}, {{300, 300, 0}, 65, 35, 1.5f, false}};
		Prepare(hairpin);
		paced = {};
		paced.progress = 150;
		fast = Start();
		fast.pose.point.y = 150;
		fast.cruise = 5.4f;
		fast.limitScale = 1.35f;
		scaled = Plan(hairpin, paced, fast);
		Check(scaled.valid && scaled.speedLimit > 1.2f && scaled.speedLimit < 1.5f,
			"a bend on a slow stretch slows a ride against its own pace, not the road's limit again");
	}
	{
		Route road = Straight();
		State holding;
		Input in = Start();
		in.cruise = 5;
		Frame frame = Plan(road, holding, in);
		Command command;
		for (unsigned i = 0; i < 120; ++i) command = Step(holding, frame, in, Open(frame));
		in.speed = holding.pace - .5f;
		for (unsigned i = 0; i < 300; ++i) command = Step(holding, frame, in, Open(frame));
		Check(command.brake == 0 && command.throttle > .6f, "a ride held short of its pace is given more throttle until it holds it");
		in.speed = holding.pace + .1f;
		command = Step(holding, frame, in, Open(frame));
		Check(command.brake == 0 && command.throttle > 0, "a ride a little over its pace coasts on its held throttle");
	}
	{
		Route road = Straight();
		State arriving;
		arriving.progress = 2700;
		Input in = Start();
		in.pose.point.y = 2700;
		Frame frame = Plan(road, arriving, in);
		Probes probes = Open(frame);
		probes.lanes[1].solid = 150;
		Command command = Step(arriving, frame, in, probes);
		Check(frame.valid && arriving.phase == Phase::Driving, "a thing in the lane near the stop that does not stand there is waited on");
		probes.stands = true;
		command = Step(arriving, frame, in, probes);
		Check(arriving.phase == Phase::Driving && arriving.beside && !arriving.side && command.brake == 0, "a ride that finds its stop taken rides on up to what stands there");
		probes.lanes[1].solid = 70;
		command = Step(arriving, frame, in, probes);
		Check(arriving.phase == Phase::Arrived && command.brake == 1, "out of room behind what has its stop the ride has arrived");
		Route lanes = Straight();
		lanes.keepRight = true;
		State centre, edge;
		centre.progress = edge.progress = 2700;
		edge.beside = true;
		Frame closing = Plan(lanes, centre, in), out = Plan(lanes, edge, in);
		Check(closing.valid && out.valid && closing.courses[1].offset < 20 && out.courses[1].offset >= 100,
			"the lanes close on the stop at the road's end, a ride whose stop is taken keeps out at the edge to park beside it");
		State early;
		early.progress = 1500;
		in.pose.point.y = 1500;
		frame = Plan(road, early, in);
		probes = Open(frame);
		probes.lanes[1].solid = 150;
		probes.stands = true;
		command = Step(early, frame, in, probes);
		Check(early.phase == Phase::Driving, "what stands in the lane far from the stop is no arrival");
		State near;
		near.progress = 2500;
		in.pose.point.y = 2500;
		frame = Plan(road, near, in);
		probes = Open(frame);
		probes.lanes[1].solid = 150;
		probes.stands = probes.parked = true;
		probes.parkedGap = 40;
		probes.behind = 150;
		command = Step(near, frame, in, probes);
		Check(frame.valid && frame.remaining > kLaneApproach && near.phase == Phase::Driving && !near.side && !near.backing && command.reverse == 0,
			"what stands inside the approach to the stop is neither gone round nor backed from by a ride still short of the approach");
		near.progress = 2580;
		in.pose.point.y = 2580;
		frame = Plan(road, near, in);
		probes.lanes[1].solid = 70;
		command = Step(near, frame, in, probes);
		Check(frame.remaining > kLaneApproach && near.phase == Phase::Arrived && command.brake == 1, "a ride come to a stand behind it has arrived");
	}
	{
		Route road = Straight();
		Input in = Start();
		in.pose.point.y = 600;
		State shortSide;
		shortSide.progress = 600;
		Frame frame = Plan(road, shortSide, in);
		Probes probes = Open(frame);
		for (unsigned i = 0; i < 3; ++i) probes.lanes[i].solid = probes.lanes[i].person = frame.courses[i].range;
		probes.lanes[1].solid = frame.courses[2].range - 50;
		probes.lanes[0].solid = frame.courses[2].range - 30;
		Step(shortSide, frame, in, probes);
		Check(frame.courses[0].allowed && frame.courses[2].allowed && shortSide.side == 1,
			"a side clear to its own horizon is a way round though the horizon ends short of the room asked past the blocker");
		State fed;
		fed.progress = 600;
		frame = Plan(road, fed, in);
		probes.lanes[1].solid = 150;
		probes.lanes[0].solid = 120;
		probes.lanes[2].solid = 200;
		for (unsigned i = 0; i < 60; ++i) Step(fed, frame, in, probes);
		Check(!fed.side && fed.phase == Phase::Driving, "a side with a little more room than the centre is not taken at once");
		unsigned ticks = 60;
		for (; ticks < 900 && !fed.side; ++ticks) Step(fed, frame, in, probes);
		Check(fed.side == 1 && fed.phase == Phase::Driving && ticks > 300 && ticks <= 660, "held behind what blocks its lane a ride comes to take the side with more room than the centre");
		Route lanes = Straight();
		lanes.keepRight = true;
		State tight;
		tight.progress = 600;
		tight.parkedPass = tight.solidAhead = true;
		frame = Plan(lanes, tight, in);
		probes = Open(frame);
		for (unsigned i = 0; i < 3; ++i) probes.lanes[i].solid = probes.lanes[i].person = frame.courses[i].range;
		probes.lanes[1].solid = 150;
		probes.lanes[2].solid = 100;
		probes.stands = probes.parked = true;
		probes.parkedGap = 40;
		probes.behind = 150;
		Command command = Step(tight, frame, in, probes);
		Check(frame.parkedRoom && !tight.side && tight.backing && command.reverse > 0, "too near what stands ahead to swing into the other half a ride first backs for the room");
		for (ticks = 0; ticks < 900 && !tight.side; ++ticks) {
			tight.parkedPass = true;
			command = Step(tight, frame, in, probes);
		}
		Check(tight.side == -1 && tight.parkedPass && command.reverse == 0 && ticks > 200 && ticks <= 360, "held there it stops backing and creeps into the other half");
		Input beside = Start();
		beside.pose.point = {140, 2990, 0};
		State ending;
		ending.progress = 2990;
		frame = Plan(road, ending, beside);
		Step(ending, frame, beside, Open(frame));
		Check(frame.valid && frame.endDistance > kParkingSlack && frame.endInsideTurn && ending.phase == Phase::Arrived, "a ride whose road has run out with the stop inside its turning circle has arrived");
		beside.pose.heading = -1.5707963f;
		State turning;
		turning.progress = 2990;
		frame = Plan(road, turning, beside);
		Step(turning, frame, beside, Open(frame));
		Check(!frame.endInsideTurn && turning.phase != Phase::Arrived, "a stop still ahead of its steering is driven to");
	}
	{
		Route road = Straight();
		Input in = Start();
		in.pose.point.y = 1500;
		in.dt = 1.0f / 60;
		State stuck;
		stuck.progress = 1500;
		Frame frame = Plan(road, stuck, in);
		Probes shut = Open(frame);
		for (auto& lane : shut.lanes) lane.solid = 60;
		for (unsigned i = 0; i < 120; ++i) Step(stuck, frame, in, shut);
		Check(frame.valid && !stuck.side && stuck.held > 1.5f, "a ride shut in on every side grows frustrated where it stands");
		Probes right = shut;
		right.lanes[2].solid = frame.courses[2].range;
		Step(stuck, frame, in, right);
		Check(stuck.side == 1 && stuck.held > 1.5f, "taking a side lane does not ease its frustration, it has made no headway");
		in.pose.point.y = 1540;
		frame = Plan(road, stuck, in);
		Step(stuck, frame, in, Open(frame));
		Check(stuck.held == 0, "headway along the road does");
		State meeting;
		meeting.progress = 1500;
		in.pose.point.y = 1500;
		frame = Plan(road, meeting, in);
		Probes afoot = Open(frame);
		afoot.lanes[1].person = 150;
		Step(meeting, frame, in, afoot);
		Check(frame.valid && !meeting.side, "a person in the lane is given a moment to walk on");
		State passing;
		passing.progress = 1500;
		afoot.afoot = true;
		Step(passing, frame, in, afoot);
		Check(passing.side != 0, "one of traffic's own on foot is gone round at once");
	}
	for (bool keepRight : {true, false}) {
		Route wide = Straight();
		wide.keepRight = keepRight;
		Input in = Start();
		in.pose.point.y = 600;
		State search;
		search.progress = 600;
		search.held = kSearchAfter + .1f;
		search.heldAnchor = search.progress;
		bool searching = true;
		float shift = 0;
		unsigned ticks = 0;
		for (; ticks < 8 && !search.side; ++ticks) {
			Frame frame = Plan(wide, search, in);
			searching = searching && frame.searching;
			Probes probes = Open(frame);
			for (unsigned i = 0; i < 3; ++i) probes.lanes[i].solid = probes.lanes[i].person = frame.courses[i].range;
			probes.lanes[1].solid = 120;
			//a wreck lies from the right edge to 80 left of the middle, only a course further left passes it
			for (int lane : {0, 2})
				if (frame.courses[lane].offset > -80) probes.lanes[lane].solid = 110;
			shift = frame.courses[0].shift;
			Step(search, frame, in, probes);
		}
		Check(searching && ticks > 1 && search.side == -1 && search.searched && search.shift == shift && search.phase == Phase::Driving,
			keepRight ? "held behind a wreck across its half a ride searches out to the far edge and takes the course that passes" : "a ride on an unlaned road searches the same way");
		Frame riding = Plan(wide, search, in);
		Check(riding.valid && riding.courses[0].allowed && riding.courses[0].shift == search.shift && riding.courses[0].offset <= -80, "the course a search found is ridden as it was swept");
	}
	{
		Route road = Straight();
		Input in = Start();
		in.pose.point.y = 2700;
		State queue;
		queue.progress = 2700;
		Frame frame = Plan(road, queue, in);
		Probes probes = Open(frame);
		probes.lanes[1].person = 150;
		Step(queue, frame, in, probes);
		Check(frame.valid && queue.phase == Phase::Driving && queue.beside && queue.personWait < kPersonPatience, "a person in the lane at the stop has it at once, the ride waits for nobody there");
		probes.lanes[1].person = 70;
		Step(queue, frame, in, probes);
		Check(queue.phase == Phase::Arrived, "it parks as near behind them as its room lets it");
	}
	{
		Route road = Straight();
		Input in = Start();
		in.pose.point.y = 600;
		in.speed = 0;
		State pass;
		pass.progress = 600;
		pass.side = 1;
		Frame frame = Plan(road, pass, in);
		Probes probes = Open(frame);
		probes.lanes[1].solid = 0;
		probes.lanes[2].person = 50;
		unsigned ticks = 0;
		for (; ticks < 600 && pass.side == 1; ++ticks) Step(pass, frame, in, probes);
		Check(frame.valid && frame.courses[2].allowed && pass.side == -1 && ticks * in.dt >= kSearchAfter && ticks * in.dt < kSearchAfter + 1 && pass.phase == Phase::Driving,
			"a ride stood in a side lane behind a person, its own lane shut too, gives up the pass and takes the side left open");
		State moving;
		moving.progress = 600;
		moving.side = 1;
		moving.passTime = 4;
		in.speed = 2;
		for (ticks = 0; ticks < 200; ++ticks) Step(moving, frame, in, probes);
		Check(moving.side == 1, "a ride still rolling in its side lane keeps the pass");
	}
	{
		Route road = Straight();
		Input in = Start();
		in.pose.point.y = 600;
		in.speed = 0;
		State near;
		near.progress = 600;
		Frame frame = Plan(road, near, in);
		//a ride beside its lane on a bend is left a horizon this short
		frame.range = frame.courses[1].range = 20;
		Probes probes = Open(frame);
		Command command;
		for (unsigned i = 0; i < 120; ++i) command = Step(near, frame, in, probes);
		Check(frame.valid && command.pace >= kArrivalCreep && command.throttle > 0 && command.brake == 0, "a short horizon swept clear is ridden toward at a creep");
		probes.lanes[1].solid = 19;
		for (unsigned i = 0; i < 120; ++i) command = Step(near, frame, in, probes);
		Check(command.pace == 0 && command.brake == 1, "something inside that horizon still stops the ride");
	}
	{
		Route road = Straight();
		Input in = Start();
		in.pose.point.y = 600;
		in.pose.heading = 2.9f;
		in.speed = 0;
		State about;
		about.progress = 600;
		Frame frame = Plan(road, about, in);
		Probes probes = Open(frame);
		Command command;
		for (unsigned i = 0; i < 120; ++i) command = Step(about, frame, in, probes);
		Check(frame.valid && command.steer <= -.99f && command.pace > 0 && command.pace <= in.cruise * .26f,
			"a ride facing back down its road turns onto it at full lock and a tight bend's pace");
	}
	{
		//two rides on a stretch too narrow to pass, the first snagged: the one pulling up behind it leaves it the room to back off
		Route narrow = Straight(180, false);
		auto lanes = [](const Frame& f, float gap, bool ride) {
			Probes p;
			for (unsigned i = 0; i < 3; ++i) {
				float range = f.courses[i].range;
				p.lanes[i] = {true, true, (std::min)(gap, range), range, ride && gap < range};
			}
			return p;
		};
		//where a ride riding up from 600 short of the rear of the one ahead comes to a stand
		auto queue = [&](bool ride) {
			State follower;
			Input in = Start();
			in.pose.point.y = follower.progress = follower.progressAnchor = 300;
			const float ahead = 900;
			for (unsigned tick = 0; tick < 1200; ++tick) {
				Frame f = Plan(narrow, follower, in);
				Step(follower, f, in, lanes(f, ahead - in.pose.point.y, ride));
				in.speed = follower.pace;
				in.pose.point.y += in.speed * WanderSteer::kUnitsPerMetre * in.dt;
			}
			return follower.phase == Phase::Driving && !follower.side && in.speed == 0 ? ahead - in.pose.point.y : -1.0f;
		};
		//seconds the snagged ride ahead rolls back with this much room behind it, the room shrinking as it goes
		auto backing = [&](float gap) {
			State leader;
			Input in = Start();
			in.pose.point.y = leader.progress = leader.progressAnchor = 1200;
			float backed = 0, seconds = 0;
			for (float t = 0; t < kSnagPatience + kBackOff + .5f; t += in.dt) {
				Frame f = Plan(narrow, leader, in);
				Probes p = lanes(f, f.courses[1].range, false);
				p.behind = (std::min)(150.0f, gap - backed);
				Command c = Step(leader, f, in, p);
				if (c.reverse <= 0) continue;
				seconds += in.dt;
				backed += kBackPace * c.reverse * WanderSteer::kUnitsPerMetre * in.dt;
			}
			return seconds;
		};
		float behindRide = queue(true), behindThing = queue(false);
		Check(behindRide >= kBackRoom && behindRide < kBackRoom + 40, "a ride pulling up behind another stops the room for a back off short of it");
		Check(behindThing > 0 && behindThing < kBackRoom, "behind what is no ride it closes to its standoff");
		Check(backing(behindRide) >= kBackOff - .05f, "the snagged ride ahead backs off for the whole of its back off");
		Check(backing(behindThing) < kBackOff - .2f, "at the standoff alone its back off would be cut short");
	}
	for (bool keepRight : {true, false})
		for (float halfWidth : {35.0f, 62.5f}) {
			Route road = Straight(150);
			road.keepRight = keepRight;
			//a truck from edge to edge of the road, open ground either side of it
			Ridden round = Ride(road, {-130, 130, 1500, 1750, -700, 700}, halfWidth, 120);
			Check(round.state.phase == Phase::Driving && round.seconds < 90 && round.in.pose.point.y > 2350 && !round.state.side && std::fabs(round.in.pose.point.x) <= 150 - halfWidth,
				"a ride whose road is blocked from edge to edge goes round beside it and comes back onto the road");
			Check(round.beside && round.least >= halfWidth - 2 && (std::max)(-round.leftmost, round.rightmost) <= 150 + kBeyondReach,
				"it touches nothing on the way and rides no further out than its reach beyond the edge");
			Check(round.backed > 0, "stopped at its standoff it backs away for the room to swing out");
			//the ground ends at the road's right edge
			Ridden left = Ride(road, {-130, 130, 1500, 1750, -700, 150}, halfWidth, 120);
			Check(left.state.phase == Phase::Driving && left.in.pose.point.y > 2350 && left.beside && left.leftmost < -150 && left.rightmost <= 150 - halfWidth + 5 && left.least >= halfWidth - 2,
				"with no ground beyond one edge it goes round by the other");
			//no ground beyond either edge
			Ridden shut = Ride(road, {-130, 130, 1500, 1750, -150, 150}, halfWidth, 120);
			Check(shut.state.phase == Phase::Blocked && shut.seconds >= 30 && !shut.beside && (std::max)(-shut.leftmost, shut.rightmost) <= 150 - halfWidth + 5 && shut.least >= halfWidth - 2,
				"with none beyond either it keeps to the road and gives the road up as blocked");
			//a thing in its own half alone is passed on the road as before
			Ridden half = Ride(road, {10, 130, 1500, 1750, -700, 700}, 35, 120);
			Check(half.state.phase == Phase::Driving && half.in.pose.point.y > 2350 && !half.beside && half.leftmost >= -150 && half.least >= 35 - 2,
				"what leaves room on the road is passed on the road");
		}
	for (bool keepRight : {true, false})
		for (float halfWidth : {35.0f, 62.5f}) {
			Route road = Straight(150);
			road.keepRight = keepRight;
			State at;
			at.progress = 900;
			Input from = Start();
			from.halfWidth = halfWidth;
			from.pose.point.y = 900;
			//a mine on the ride's own lane line, its keep-out the engine's reach outdoors
			const float line = Plan(road, at, from).courses[1].offset;
			Ridden round = RideMine(road, {{1, 0, line, 1600, 0, 160}, -700, 700}, halfWidth, 120);
			Check(round.state.phase == Phase::Driving && round.in.pose.point.y > 2300 && !round.state.side && std::fabs(round.in.pose.point.x) <= 150 - halfWidth && round.least >= 160 + halfWidth - 2,
				"a ride goes round a mine on its own lane line, its width never entering the keep-out");
			//a keep-out in the middle wider than the road
			Ridden beside = RideMine(road, {{2, 0, 0, 1600, 0, 200}, -700, 700}, halfWidth, 120);
			Check(beside.state.phase == Phase::Driving && beside.in.pose.point.y > 2300 && beside.beside && beside.least >= 200 + halfWidth - 2
					&& (std::max)(-beside.leftmost, beside.rightmost) <= 150 + kBeyondReach,
				"one wider than the road is gone round beside it where there is ground");
			Ridden shut = RideMine(road, {{2, 0, 0, 1600, 0, 200}, -150, 150}, halfWidth, 120);
			Check(shut.state.phase == Phase::Blocked && !shut.beside && shut.least >= 200 + halfWidth - 2 && (std::max)(-shut.leftmost, shut.rightmost) <= 150 - halfWidth + 5,
				"where there is none the road is given up, the keep-out never entered");
			std::printf("mine keep-out %s half width %.1f: nearest %.1f round, %.1f beside, %.1f shut\n", keepRight ? "laned" : "unlaned", halfWidth, round.least, beside.least, shut.least);
		}
	{
		bool arrived = false, wheeled = false;
		unsigned reined = Swings(true, arrived), asWheel = Swings(false, wheeled);
		Check(arrived && !reined, "a horse reined for the turn it can shed rides a winding road without swinging to and fro");
		Check(asWheel > 0, "steered as a wheel is, the same horse swings");
		float lost = 0, shortBy = Crowded(lost);
		Check(shortBy == 0 && lost == 0, "a horse keeps its place where a built road's nodes crowd round a bend as the strip narrows");
		std::printf("crowded bend: %.0f short of the end, %.1f s without a course\n", shortBy, lost);
	}
	{
		Input tiny = Start();
		float pulled = PullOut(tiny, 0.001f, 150.0f, 20.0f, 300.0f);
		Check(std::isinf(pulled) || pulled >= 0, "PullOut terminates when look is tiny and ahead is large");
		tiny.steerLimit = 10.0f;
		float clamped = PullOut(tiny, 100.0f, 80.0f, 20.0f, 100.0f);
		Check(std::isinf(clamped) || clamped >= 0, "PullOut handles oversized steerLimit without hanging");
	}
	return failures ? 1 : 0;
}

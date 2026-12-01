#include "../dynamics/WanderSteer.h"
#include "../dynamics/AiSteering.h"
#include "../dynamics/FormationFollow.h"
#include "../drivables/AiMountReins.h"
#include "../drivables/HorseGaitPolicy.h"
#include "../drivables/RideBraking.h"
#include "../dynamics/DriverModel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

struct Drive { float throttle = 0, brake = 0, reverse = 0, steer = 0; };

//the shipped saddle horse profile
static const LivingMount::Params kHorse = { 708.75f, 91.875f, 183.75f, 75.0f, 216.7685f, 140.0f,
	708.75f, 620.0f, 336.0f, 260.0f, 84.375f, 0.8f, 0.5f, 0.65f, 507.2f, 420.0f };
constexpr float kDt = 1.0f / 60.0f;

//heading change a horse makes on the reins the adapter builds from car-convention commands
static float HorseYaw(const std::function<Drive(float heading, float speedMS)>& control,
	float seconds, bool adapter = true)
{
	LivingMount::State state = {};
	for (float t = 0; t < seconds; t += kDt) {
		Drive d = control(state.heading, state.speed / 70.0f);
		AiMountReins::Actions a;
		a.throttle = d.throttle; a.reverse = d.reverse; a.brake = d.brake; a.steer = d.steer;
		LivingMount::Input in = adapter ? AiMountReins::Reins(a)
			: LivingMount::Input{ d.throttle, d.reverse, d.brake, d.steer, false, false };
		LivingMount::Step(state, kHorse, in, 91.875f, kDt);
	}
	return state.heading;
}

//a kinematic car, the yaw follows the wheel times the signed travel
static float CarYaw(const std::function<Drive(float heading, float speedMS)>& control, float seconds)
{
	float heading = 0, speed = 0;
	for (float t = 0; t < seconds; t += kDt) {
		Drive d = control(heading, speed);
		float target = d.throttle * 10.0f - d.reverse * 3.0f;
		if (d.brake > 0) target = 0;
		float step = 6.0f * kDt;
		speed += target > speed ? std::fmin(step, target - speed) : -std::fmin(step, speed - target);
		heading += speed * 70.0f / 120.0f * std::tan(d.steer * 0.5f) * kDt;
	}
	return heading;
}

static Drive FromWander(WanderSteer::State& s, float heading, float speedMS)
{
	WanderSteer::Inputs in;
	in.heading = heading; in.speedMS = speedMS; in.dt = kDt; in.cruise = 5.0f;
	WanderSteer::Command c = WanderSteer::Step(s, in);
	Drive d;
	d.throttle = c.reverse ? 0 : c.throttle; d.reverse = c.reverse ? c.throttle : 0;
	d.brake = c.brake; d.steer = c.steer;
	return d;
}

static WanderSteer::State BackingOff(float side)
{
	WanderSteer::State s;
	s.reverseTime = WanderSteer::kBackOffMax;
	s.escapeSide = side;
	s.escapeHeading = side * WanderSteer::kEscapeTurn;
	return s;
}

static void ReverseConvention()
{
	for (float side : { 1.0f, -1.0f }) {
		WanderSteer::State horse = BackingOff(side), car = BackingOff(side), raw = BackingOff(side);
		float horseYaw = HorseYaw([&](float h, float v) { return FromWander(horse, h, v); },
			WanderSteer::kBackOffMax - 0.05f);
		float carYaw = CarYaw([&](float h, float v) { return FromWander(car, h, v); },
			WanderSteer::kBackOffMax - 0.05f);
		float rawYaw = HorseYaw([&](float h, float v) { return FromWander(raw, h, v); },
			WanderSteer::kBackOffMax - 0.05f, false);
		std::printf("wander back-off side %+.0f: horse %+.2f car %+.2f unadapted horse %+.2f\n",
			side, horseYaw, carYaw, rawYaw);
		Check(carYaw * side > 0.2f, "a backing car swings its nose to the escape side");
		Check(horseYaw * side > 0.2f, "a backing horse swings its nose to the escape side");
		Check(rawYaw * side < 0, "unadapted reins turn the horse away from the escape side");
	}

	//route and chase reverse with the opposite of the last forward steer, the nose keeps
	//turning the way the rider wanted
	for (float last : { 0.8f, -0.8f }) {
		auto route = [&]() {
			AiSteering::State s;
			s.phase = AiSteering::kReversing;
			s.reverseTime = 1.6f;
			s.lastSteer = last;
			s.route = { { 0, 1000.0f, 0 }, { 0, 3000.0f, 0 } };
			return s;
		};
		AiSteering::State rh = route(), rc = route();
		auto routeDrive = [](AiSteering::State& s, float h, float v) {
			AiSteering::Command c = AiSteering::Step(s, 0, 0, h, v, 5.0f, kDt);
			return Drive{ c.throttle, c.brake, c.reverse, c.steer };
		};
		float horse = HorseYaw([&](float h, float v) { return routeDrive(rh, h, v); }, 1.6f);
		float car = CarYaw([&](float h, float v) { return routeDrive(rc, h, v); }, 1.6f);
		Check(horse * last > 0.1f && car * last > 0.1f, "route reverse turns horse and car the same way");

		auto chase = [&]() {
			AiSteering::PursuitState s;
			s.phase = AiSteering::kReversing;
			s.reverseTime = 1.4f;
			s.lastSteer = last;
			return s;
		};
		AiSteering::PursuitState ph = chase(), pc = chase();
		AiSteering::PursuitTarget target;
		target.valid = true;
		target.y = 1500.0f;
		AiSteering::PursuitTuning tuning;
		AiSteering::PursuitFeelers blind;
		auto chaseDrive = [&](AiSteering::PursuitState& s, float h, float v) {
			AiSteering::Command c = AiSteering::Pursue(s, 0, 0, h, v, target, blind, tuning, kDt);
			return Drive{ c.throttle, c.brake, c.reverse, c.steer };
		};
		horse = HorseYaw([&](float h, float v) { return chaseDrive(ph, h, v); }, 1.4f);
		car = CarYaw([&](float h, float v) { return chaseDrive(pc, h, v); }, 1.4f);
		Check(horse * last > 0.1f && car * last > 0.1f, "chase reverse turns horse and car the same way");

		auto follow = [&]() {
			FormationFollow::State s;
			s.phase = FormationFollow::kReversing;
			s.reverseTime = 1.5f;
			s.reverseSteer = -last;
			return s;
		};
		FormationFollow::State fh = follow(), fc = follow();
		FormationFollow::Target slot;
		slot.valid = true;
		slot.y = 1500.0f;
		auto followDrive = [&](FormationFollow::State& s, float h, float v) {
			FormationFollow::Command c = FormationFollow::Step(s, 0, 0, h, v, 5.0f, slot,
				FormationFollow::Feelers(), FormationFollow::Tuning(), kDt);
			return Drive{ c.throttle, c.brake, c.reverse, c.steer };
		};
		horse = HorseYaw([&](float h, float v) { return followDrive(fh, h, v); }, 1.5f);
		car = CarYaw([&](float h, float v) { return followDrive(fc, h, v); }, 1.5f);
		Check(horse * last > 0.1f && car * last > 0.1f, "formation reverse turns horse and car the same way");
	}

	AiMountReins::Actions forward;
	forward.throttle = 0.7f; forward.steer = 0.4f;
	Check(AiMountReins::Reins(forward).steer == 0.4f, "forward travel keeps the wheel's sign");
	AiMountReins::Actions rolling = forward;
	rolling.throttle = 0; rolling.brake = 1.0f;
	Check(AiMountReins::Reins(rolling).steer == 0.4f,
		"a roll backwards on the brake with no reverse rein keeps the wheel's sign");
	AiMountReins::Actions standing = forward;
	standing.throttle = 0; standing.reverse = 0.8f;
	Check(AiMountReins::Reins(standing).steer == -0.4f, "a reverse rein at a standstill flips the pivot");
	AiMountReins::Actions pivot = standing;
	pivot.reverse = 0; pivot.brake = 1.0f;
	Check(AiMountReins::Reins(pivot).steer == 0.4f, "a braked pivot keeps the wheel's sign");
}

static Drivables::Config HorseProfile()
{
	Drivables::Config c;
	c.livingMount = true;
	c.topSpeed = 708.75f; c.reverseMax = 91.875f; c.animSpeedBase = 91.875f;
	c.mountAccel = 183.75f; c.mountTurnRate = 75.0f;
	c.mountRunAnimSpeed = 216.7685f; c.mountRunThreshold = 140.0f;
	c.mountSprintAnimSpeed = 708.75f; c.mountSprintThreshold = 620.0f;
	c.mountCanterAnimSpeed = 336.0f; c.mountCanterThreshold = 260.0f;
	c.mountGallopAnimSpeed = 507.2f; c.mountGallopThreshold = 420.0f;
	return c;
}

//PaceDropsBrake replays an adapter that let the pace override a governor brake
enum class Reins { Pace, CruiseCapOnly, Uncapped, PaceDropsBrake };

struct Ride
{
	LivingMount::State horse = {};
	WanderSteer::State wander;
	float x = 0, y = 0;
	float minSpeed = 1e9f, maxSpeed = 0;
	bool everCantered = false;
};

//a traffic horse on the wander controller, the slowest horse stat as the session sees it
static void RideFor(Ride& r, float seconds, float cruise, Reins mode,
	const std::function<void(WanderSteer::Inputs&, const Ride&)>& world = nullptr)
{
	LivingMount::Params params = kHorse;
	params.topSpeed *= 0.85f;
	params.acceleration *= 0.85f;
	Drivables::Config profile = HorseProfile();
	for (float t = 0; t < seconds; t += kDt) {
		WanderSteer::Inputs in;
		in.x = r.x; in.y = r.y; in.heading = r.horse.heading;
		in.speedMS = r.horse.speed / 70.0f;
		in.dt = kDt;
		in.cruise = cruise;
		in.brakeDecel = Drivables::PlanningBraking(profile);
		in.feelerRange = WanderSteer::FeelerRange(std::fmax(std::fabs(in.speedMS), cruise), in.brakeDecel);
		WanderSteer::Probe open;
		open.valid = true;
		WanderSteer::Probe ground = open;
		ground.roadLike = true;
		in.feelerLeft = in.feelerCentre = in.feelerRight = open;
		in.groundLeft = in.groundCentre = in.groundRight = ground;
		in.nearLeft = in.nearCentre = in.nearRight = ground;
		if (world) world(in, r);
		WanderSteer::Command c = WanderSteer::Step(r.wander, in);
		AiMountReins::Actions a;
		a.throttle = c.reverse ? 0 : c.throttle;
		a.reverse = c.reverse ? c.throttle : 0;
		a.brake = c.brake;
		a.steer = c.steer;
		a.cruise = mode == Reins::Uncapped ? 0 : cruise;
		a.pace = mode == Reins::Pace || mode == Reins::PaceDropsBrake ? c.pace : 0;
		if (mode == Reins::PaceDropsBrake && a.pace > 0) a.brake = 0;
		LivingMount::Output out = LivingMount::Step(r.horse, params, AiMountReins::Reins(a), 91.875f, kDt);
		r.x += out.worldX * kDt;
		r.y += out.worldY * kDt;
		r.everCantered |= r.horse.cantering;
	}
}

static void Pace()
{
	Drivables::Config profile = HorseProfile();
	float canter = HorseGaitPolicy::CruiseMS(profile, 2, true);
	Check(std::fabs(canter * 70.0f - 403.2f) < 0.1f, "the canter rung cruises at 1.2 x the canter clip");
	Check(std::fabs(HorseGaitPolicy::CruiseMS(profile, 1, true) * 70.0f - 250.0f) < 0.1f,
		"the trot rung stays under the canter threshold");
	Check(HorseGaitPolicy::CruiseMS(profile, 4, true) == 0, "an unknown rung has no cruise");

	//the stamina's free top decides what a cruise may ask, a sprint request drains a traffic horse
	auto free = [](const Drivables::Config& c, unsigned rung) {
		float cap = HorseGaitPolicy::CruiseMS(c, rung, c.horseGaitLadder) * 70.0f;
		return cap > 0 && !(cap > HorseGaitPolicy::FreeTop(c, c.horseGaitLadder) + 1);
	};
	Check(std::fabs(HorseGaitPolicy::CruiseMS(profile, 3, true) - canter) < 0.001f && free(profile, 3),
		"a gallop rung under the ladder holds the canter, the free gait");
	Drivables::Config flat = profile;
	flat.horseGaitLadder = false;
	for (unsigned rung : { 1u, 2u, 3u })
		Check(std::fabs(HorseGaitPolicy::CruiseMS(flat, rung, false) * 70.0f - flat.mountRunAnimSpeed) < 0.1f
			&& free(flat, rung), "without the ladder every rung from the trot holds the trot clip");
	Check(std::fabs(HorseGaitPolicy::CruiseMS(flat, 0, false) * 70.0f - flat.animSpeedBase) < 0.1f && free(flat, 0),
		"the walk rung walks either way");
	Drivables::Config tireless = profile;
	tireless.mountStamina = 0;
	Check(std::fabs(HorseGaitPolicy::CruiseMS(tireless, 3, true) * 70.0f - 608.64f) < 0.1f,
		"with stamina off the gallop rung gallops");
	Drivables::Config noGallop = tireless;
	noGallop.mountGallopAnimSpeed = 0;
	Check(std::fabs(HorseGaitPolicy::CruiseMS(noGallop, 3, true) * 70.0f - 403.2f) < 0.1f,
		"a profile without a gallop clip falls to the canter rung");
	noGallop.mountCanterAnimSpeed = 0;
	Check(std::fabs(HorseGaitPolicy::CruiseMS(noGallop, 3, true) * 70.0f - 250.0f) < 0.1f,
		"and without a canter clip to the trot rung");
	Drivables::Config stale = profile;
	stale.horseGaitLadder = false;
	Check(std::fabs(HorseGaitPolicy::CruiseMS(stale, 2, true) - canter) < 0.001f
		&& std::fabs(HorseGaitPolicy::CruiseMS(profile, 2, false) * 70.0f - profile.mountRunAnimSpeed) < 0.1f,
		"the cruise reads the ladder it is given, never a profile copy's flag");

	Ride paced, capped, uncapped;
	RideFor(paced, 20.0f, canter, Reins::Pace);
	RideFor(capped, 20.0f, canter, Reins::CruiseCapOnly);
	RideFor(uncapped, 20.0f, canter, Reins::Uncapped);
	std::printf("straight: paced %.0f u/s canter %u, cruise cap only %.0f, uncapped %.0f\n",
		paced.horse.speed, paced.horse.cantering ? 1u : 0u, capped.horse.speed, uncapped.horse.speed);
	Check(std::fabs(paced.horse.speed - canter * 70.0f) < 3.0f && paced.horse.cantering
		&& !paced.horse.galloping, "a paced traffic horse holds a canter on a straight");
	Check(capped.horse.speed < canter * 70.0f - 50.0f,
		"the throttle rein under a cruise cap settles well short of the cruise");
	Check(uncapped.horse.speed < 217.0f, "without a cap the throttle rein stays in the trot");

	//a destination square off the nose, the wander governor halves the pace in the turn
	Ride bend;
	RideFor(bend, 10.0f, canter, Reins::Pace);
	float turnStart = bend.horse.speed, turnLow = turnStart;
	bool leftCanter = false;
	float destX = bend.x + 3000.0f, destY = bend.y - 500.0f;
	RideFor(bend, 4.0f, canter, Reins::Pace, [&](WanderSteer::Inputs& in, const Ride& r) {
		in.destValid = true;
		in.destX = destX;
		in.destY = destY;
		in.arriveRadius = 300.0f;
		turnLow = std::fmin(turnLow, r.horse.speed);
		leftCanter |= !r.horse.cantering;
	});
	std::printf("bend: from %.0f down to %.0f u/s, left the canter %u, after %.0f\n", turnStart,
		turnLow, leftCanter ? 1u : 0u, bend.horse.speed);
	Check(turnLow < turnStart - 100.0f, "a hard bend slows the horse");
	Check(bend.horse.speed > turnLow + 50.0f, "the horse picks the pace back up out of the bend");

	//a wall across the road ahead, the feelers see it and the horse stops short
	Ride wall;
	RideFor(wall, 10.0f, canter, Reins::Pace);
	float wallY = wall.y + 1500.0f;
	float closest = 1e9f;
	bool stopped = false;
	RideFor(wall, 6.0f, canter, Reins::Pace, [&](WanderSteer::Inputs& in, const Ride& r) {
		float ahead = wallY - r.y;
		closest = std::fmin(closest, ahead);
		stopped |= ahead < 400.0f && std::fabs(r.horse.speed) < 5.0f;
		in.feelerCentre.obstacleFrac = ahead < in.feelerRange ? std::fmax(ahead, 0.0f) / in.feelerRange : 1.0f;
	});
	std::printf("wall: closest %.0f units, stopped %u\n", closest, stopped ? 1u : 0u);
	Check(stopped && closest > 40.0f, "a paced horse stops short of a wall it sees");

	//an obstacle first seen 400 units off the nose at a canter, the governor brakes hard
	for (Reins mode : { Reins::Pace, Reins::PaceDropsBrake }) {
		Ride late;
		RideFor(late, 10.0f, canter, mode);
		//the feeler starts ten units past the nose, a gap under twenty is the chest on the obstacle
		float lateY = late.y + 1000.0f, lateClosest = 1e9f, impact = 0;
		bool seen = false, stopped = false;
		RideFor(late, 6.0f, canter, mode, [&](WanderSteer::Inputs& in, const Ride& r) {
			float ahead = lateY - r.y;
			if (ahead <= 20.0f && impact == 0 && !stopped) impact = r.horse.speed;
			stopped |= seen && impact == 0 && std::fabs(r.horse.speed) < 5.0f;
			lateClosest = std::fmin(lateClosest, ahead);
			seen |= ahead < 400.0f;
			if (seen) in.feelerCentre.obstacleFrac = std::fmax(ahead, 0.0f) / in.feelerRange;
		});
		std::printf("late obstacle (%s): closest %.0f units, contact at %.0f u/s\n",
			mode == Reins::Pace ? "brake reaches the mount" : "pace drops the brake", lateClosest, impact);
		if (mode == Reins::Pace)
			Check(stopped && impact == 0 && lateClosest > 20.0f,
				"a cantering horse stops short of an obstacle it sees late");
		else Check(impact > 20.0f, "dropping the governor brake runs the horse into it");
	}
}

//people on foot fold into a wandering ride's inputs by position, as RideNavigation feeds them
static void People()
{
	WanderSteer::Inputs in;
	in.feelerRange = 800.0f;
	WanderSteer::FoldPerson(in, 600.0f, 10.0f, 130.0f, 110.0f, 35.0f);
	Check(std::fabs(in.personAheadFrac - 445.0f / 800.0f) < 0.001f && in.feelerCentre.obstacleFrac == 1.0f
		&& in.feelerRight.obstacleFrac == in.personAheadFrac && in.feelerLeft.obstacleFrac == 1.0f,
		"a person in the path bounds the pace and leans the feeler on their side, the centre feeler stays the world's");
	WanderSteer::Inputs aside;
	aside.feelerRange = 800.0f;
	WanderSteer::FoldPerson(aside, 600.0f, -100.0f, 130.0f, 110.0f, 35.0f);
	WanderSteer::FoldPerson(aside, -300.0f, 0, 130.0f, 110.0f, 35.0f);
	WanderSteer::FoldPerson(aside, 1200.0f, 0, 130.0f, 110.0f, 35.0f);
	Check(aside.feelerLeft.obstacleFrac == 1.0f && aside.feelerCentre.obstacleFrac == 1.0f
		&& aside.personAheadFrac == 1.0f && std::fabs(aside.personBehind - 165.0f) < 0.001f,
		"people clear of the path or beyond the feelers leave them clear, one behind bounds a back off");

	float canter = HorseGaitPolicy::CruiseMS(HorseProfile(), 2, true);
	constexpr float kNose = 130.0f, kTail = 110.0f, kHalf = 35.0f;
	//one person, a group across the path and a person well beside it
	struct Case { const char* name; float offsets[3]; unsigned count; };
	const Case cases[] = { { "one person in the path", { 0 }, 1 },
		{ "a group across the path", { -70.0f, 0, 70.0f }, 3 },
		{ "a person beside the path", { 300.0f }, 1 } };
	for (const Case& k : cases) {
		Ride ride;
		RideFor(ride, 10.0f, canter, Reins::Pace);
		Ride control = ride;
		RideFor(control, 8.0f, canter, Reins::Pace);
		float s0 = std::sin(ride.horse.heading), c0 = std::cos(ride.horse.heading), x0 = ride.x, y0 = ride.y;
		float closest = 1e9f, slowest = 1e9f, startHeading = ride.horse.heading, swing = 0;
		bool stopped = false;
		RideFor(ride, 8.0f, canter, Reins::Pace, [&](WanderSteer::Inputs& feed, const Ride& r) {
			float s = std::sin(r.horse.heading), c = std::cos(r.horse.heading);
			for (unsigned i = 0; i < k.count; i++) {
				float px = x0 + s0 * 1500.0f + c0 * k.offsets[i];
				float py = y0 + c0 * 1500.0f - s0 * k.offsets[i];
				float dx = px - r.x, dy = py - r.y;
				closest = std::fmin(closest, std::sqrt(dx * dx + dy * dy));
				WanderSteer::FoldPerson(feed, dx * s + dy * c, dx * c - dy * s, kNose, kTail, kHalf);
			}
			slowest = std::fmin(slowest, r.horse.speed);
			stopped |= std::fabs(r.horse.speed) < 5.0f;
			swing = std::fmax(swing, std::fabs(r.horse.heading - startHeading));
		});
		std::printf("%s: closest %.0f units, slowest %.0f u/s, stopped %u, swing %.2f\n",
			k.name, closest, slowest, stopped ? 1u : 0u, swing);
		bool clear = closest > kHalf + WanderSteer::kPersonRadius;
		if (k.count == 3)
			Check(closest > kNose + WanderSteer::kPersonRadius && !stopped && swing > .2f,
				"a cantering horse passes a group with room to spare, without stopping");
		else if (k.offsets[0] == 0)
			Check(clear && !stopped && swing > .2f,
				"a cantering horse passes a person before needing to stop, never touching them");
		else Check(clear && control.x == ride.x && control.y == ride.y && control.horse.speed == ride.horse.speed,
			"a person well beside the path leaves the ride exactly as it was");
	}
}

struct RouteRide
{
	LivingMount::State horse = {};
	AiSteering::State route;
	float x = 0, y = 0;
};

//a canter along a route with a right-angle bend, the horse as the session drives it
static void RouteFor(RouteRide& r, float seconds, float cruise, Reins mode,
	const std::function<void(const RouteRide&, const AiSteering::Command&)>& watch)
{
	LivingMount::Params params = kHorse;
	params.topSpeed *= 0.85f;
	params.acceleration *= 0.85f;
	for (float t = 0; t < seconds && r.route.phase == AiSteering::kDriving; t += kDt) {
		AiSteering::Command c = AiSteering::Step(r.route, r.x, r.y, r.horse.heading,
			r.horse.speed / 70.0f, cruise, kDt);
		AiMountReins::Actions a;
		a.throttle = c.throttle; a.reverse = c.reverse; a.brake = c.brake; a.steer = c.steer;
		a.cruise = cruise;
		a.pace = c.pace;
		if (mode == Reins::PaceDropsBrake && a.pace > 0) a.brake = 0;
		LivingMount::Output out = LivingMount::Step(r.horse, params, AiMountReins::Reins(a), 91.875f, kDt);
		r.x += out.worldX * kDt;
		r.y += out.worldY * kDt;
		watch(r, c);
	}
}

static void RouteBend()
{
	float canter = HorseGaitPolicy::CruiseMS(HorseProfile(), 2, true);
	float wide[2] = {}, cornerSpeed[2] = {};
	bool braked[2] = {};
	for (int i = 0; i < 2; i++) {
		RouteRide r;
		r.route.phase = AiSteering::kDriving;
		for (float y = 0; y <= 3000.0f; y += 500.0f) r.route.route.push_back({ 0, y, 0 });
		for (float x = 500.0f; x <= 3000.0f; x += 500.0f) r.route.route.push_back({ x, 3000.0f, 0 });
		RouteFor(r, 30.0f, canter, i ? Reins::PaceDropsBrake : Reins::Pace,
			[&](const RouteRide& ride, const AiSteering::Command& c) {
				braked[i] |= c.brake > 0;
				if (ride.y > 2600.0f && ride.x < 300.0f && cornerSpeed[i] == 0 && ride.y > 2900.0f)
					cornerSpeed[i] = ride.horse.speed;
				wide[i] = std::fmax(wide[i], ride.y - 3000.0f);
			});
	}
	std::printf("route bend at a canter: corner %.0f u/s overshoot %.0f units, dropped brake corner %.0f u/s overshoot %.0f units\n",
		cornerSpeed[0], wide[0], cornerSpeed[1], wide[1]);
	Check(braked[0], "the route governor brakes into a right-angle bend at a canter");
	Check(cornerSpeed[0] > 0 && cornerSpeed[0] < 3.5f * 70.0f && wide[0] < 100.0f,
		"a cantering horse takes a right-angle bend at the governed pace");

	//whenever a governor brakes, the brake reaches the mount and the pace waits
	AiSteering::State over;
	over.phase = AiSteering::kDriving;
	for (float y = 0; y <= 3000.0f; y += 500.0f) over.route.push_back({ 0, y, 0 });
	AiSteering::Command c = AiSteering::Step(over, 0, 0, 0, canter + 2.0f, canter, kDt);
	AiMountReins::Actions a;
	a.throttle = c.throttle; a.brake = c.brake; a.steer = c.steer;
	a.cruise = canter; a.pace = c.pace;
	LivingMount::Input in = AiMountReins::Reins(a);
	Check(c.brake > 0 && c.pace > 0 && in.brake == c.brake && in.forward == 0,
		"an over-speed route brake reaches the mount, the pace never overrides it");
	a.brake = 0; a.throttle = 0.3f;
	in = AiMountReins::Reins(a);
	Check(in.brake == 0 && in.forward == 1.0f && in.cap == c.pace * 70.0f, "with no brake the rein asks for the pace");
}

//a companion wedged nose-on with only its right feeler clear steers right, stalls and backs
//off. the backing nose swings to the clear side as a car's does, the raw rein swung it into the
//blocked side
static void CompanionEscape()
{
	for (bool adapter : { true, false }) {
		FormationFollow::State s;
		LivingMount::State horse = {};
		FormationFollow::Target slot;
		slot.valid = true;
		slot.y = 1500.0f;
		FormationFollow::Feelers wedged;
		wedged.valid = true;
		wedged.left = 0.1f; wedged.centre = 0.1f; wedged.right = 1.0f;
		float startHeading = 0, endHeading = 0;
		bool reversing = false, done = false;
		for (float t = 0; t < 8.0f && !done; t += kDt) {
			FormationFollow::Command c = FormationFollow::Step(s, 0, 0, horse.heading, 0, 5.0f, slot,
				wedged, FormationFollow::Tuning(), kDt);
			if (!reversing && s.phase == FormationFollow::kReversing) {
				reversing = true;
				startHeading = horse.heading;
				Check(s.reverseSteer < -0.15f, "the wedged companion's last steer was to the clear right");
			}
			AiMountReins::Actions a;
			a.throttle = c.throttle; a.reverse = c.reverse; a.brake = c.brake; a.steer = c.steer; a.cruise = 5.0f;
			LivingMount::Input in = adapter ? AiMountReins::Reins(a)
				: LivingMount::Input{ c.throttle, c.reverse, c.brake, c.steer, false, false, 0, 350.0f };
			//nose on to the obstacle, the horse goes nowhere until it backs
			if (!reversing) horse.speed = 0, horse.heading = 0, horse.yawRate = 0;
			LivingMount::Step(horse, kHorse, in, 91.875f, kDt);
			if (reversing && s.phase == FormationFollow::kFollowing) {
				endHeading = horse.heading;
				done = true;
			}
		}
		float swing = endHeading - startHeading;
		std::printf("companion escape (%s): backing swing %+.2f rad\n", adapter ? "adapter" : "raw rein", swing);
		if (adapter) Check(done && swing > 0.1f, "a backing companion swings its nose to the clear side");
		else Check(done && swing < -0.1f, "the raw rein swung a backing companion into the blocked side");
	}
}

static const ReinLaw::Turn kReined = ReinLaw::Mount(true, kHorse.turnRateDegrees, kHorse.turnReleaseSeconds);

//a horse's yaw turning one way and back three times inside four seconds is a swing, counted once in six seconds
struct Swings {
	float turned[3] = {-100, -100, -100}, way = 0, counted = -100;
	unsigned count = 0;

	void Step(float t, float yawRate)
	{
		if (std::fabs(yawRate) > 15) {
			float now = yawRate > 0 ? 1.0f : -1.0f;
			if (way && now != way) {
				turned[0] = turned[1];
				turned[1] = turned[2];
				turned[2] = t;
			}
			way = now;
		}
		if (t - turned[0] <= 4 && t - counted > 6) {
			counted = t;
			++count;
		}
	}
};

static LivingMount::Output Rein(LivingMount::State& horse, float throttle, float reverse, float brake, float steer, float cruise, float pace)
{
	AiMountReins::Actions a;
	a.throttle = throttle;
	a.reverse = reverse;
	a.brake = brake;
	a.steer = steer;
	a.cruise = cruise;
	a.pace = pace;
	return LivingMount::Step(horse, kHorse, AiMountReins::Reins(a), 91.875f, kDt);
}

//a trail 400 wide winding gently, found only by the road fan and the ground probes as RideNavigation feeds them
static bool OnTrail(float x, float y) { return std::fabs(x - 400 * std::sin(y / 1500)) < 200; }

static unsigned WanderSwings(bool reined, float& reached)
{
	WanderSteer::State s;
	s.rng = 12345;
	LivingMount::State horse = {};
	horse.heading = std::atan2(400.0f / 1500, 1.0f);
	float x = 0, y = 0;
	Swings swings;
	for (float t = 0; t < 120; t += kDt) {
		WanderSteer::Inputs in;
		in.x = x;
		in.y = y;
		in.heading = horse.heading;
		in.speedMS = horse.speed / 70;
		in.dt = kDt;
		in.cruise = 3;
		if (reined) in.turn = kReined;
		in.brakeDecel = 3;
		in.feelerRange = WanderSteer::FeelerRange(std::fmax(in.speedMS, in.cruise), in.brakeDecel);
		WanderSteer::Probe open;
		open.valid = true;
		in.feelerLeft = in.feelerCentre = in.feelerRight = open;
		auto ground = [&](float bearing, float reach) {
			WanderSteer::Probe p = open;
			p.roadLike = OnTrail(x + std::sin(bearing) * reach, y + std::cos(bearing) * reach);
			return p;
		};
		in.groundLeft = ground(horse.heading - .35f, 500);
		in.groundCentre = ground(horse.heading, 500);
		in.groundRight = ground(horse.heading + .35f, 500);
		in.nearLeft = ground(horse.heading - .35f, 150);
		in.nearCentre = ground(horse.heading, 150);
		in.nearRight = ground(horse.heading + .35f, 150);
		float bearing = WanderSteer::RoadFanBearing(s, horse.heading), reach = WanderSteer::RoadFanDistance(in.speedMS);
		in.roadSample = {true, WanderSteer::RoadFanSlot(s), bearing, OnTrail(x + std::sin(bearing) * reach, y + std::cos(bearing) * reach)};
		in.onRoad = OnTrail(x, y);
		WanderSteer::Command c = WanderSteer::Step(s, in);
		LivingMount::Output out = Rein(horse, c.reverse ? 0 : c.throttle, c.reverse ? c.throttle : 0, c.brake, c.steer, in.cruise, c.pace);
		x += out.worldX * kDt;
		y += out.worldY * kDt;
		swings.Step(t, horse.yawRate);
	}
	reached = OnTrail(x, y) ? y : 0;
	return swings.count;
}

//a recorded route, a point every 250 units as the recorder lays them, scattered 80 either side of a gently winding line
static AiSteering::State Recorded()
{
	AiSteering::State s;
	s.phase = AiSteering::kDriving;
	std::uint32_t rng = 7;
	for (int i = 0; i < 120; ++i) s.route.push_back({250 * std::sin(i * 250 / 2000.0f) + 80 * WanderSteer::Noise(rng), i * 250.0f, 0});
	return s;
}

static unsigned RouteSwings(bool reined, bool& arrived)
{
	AiSteering::State s = Recorded();
	LivingMount::State horse = {};
	horse.heading = std::atan2(250.0f / 2000, 1.0f);
	float x = 0, y = 0;
	Swings swings;
	for (float t = 0; t < 240 && s.phase == AiSteering::kDriving; t += kDt) {
		AiSteering::Command c = AiSteering::Step(s, x, y, horse.heading, horse.speed / 70, 3, kDt, false, reined ? kReined : ReinLaw::Turn{});
		LivingMount::Output out = Rein(horse, c.throttle, c.reverse, c.brake, c.steer, 3, c.pace);
		x += out.worldX * kDt;
		y += out.worldY * kDt;
		swings.Step(t, horse.yawRate);
	}
	arrived = s.phase == AiSteering::kDone;
	return swings.count;
}

//a leader trotting a winding path with its follower's slot 300 behind, the worst the follower falls from it
static float FollowGap(bool reined)
{
	FormationFollow::State s;
	FormationFollow::Tuning tuning;
	if (reined) tuning.turn = kReined;
	LivingMount::State horse = {};
	float x = 0, y = -300, ahead = 0, worst = 0;
	for (float t = 0; t < 90; t += kDt) {
		ahead += 3.5f * 70 * kDt;
		float heading = std::atan2(400.0f / 600 * std::cos(ahead / 600), 1.0f);
		FormationFollow::Target slot;
		slot.valid = true;
		slot.x = 400 * std::sin(ahead / 600) - std::sin(heading) * 300;
		slot.y = ahead - std::cos(heading) * 300;
		slot.velX = std::sin(heading) * 3.5f * 70;
		slot.velY = std::cos(heading) * 3.5f * 70;
		FormationFollow::Command c = FormationFollow::Step(s, x, y, horse.heading, horse.speed / 70, 8, slot, FormationFollow::Feelers(), tuning, kDt);
		LivingMount::Output out = Rein(horse, c.throttle, c.reverse, c.brake, c.steer, 8, c.pace);
		x += out.worldX * kDt;
		y += out.worldY * kDt;
		worst = std::fmax(worst, std::hypot(slot.x - x, slot.y - y));
	}
	return worst;
}

//a hunter after someone jogging a winding course, how near it comes
static float ChaseClosest(bool reined)
{
	AiSteering::PursuitState s;
	s.phase = AiSteering::kDriving;
	AiSteering::PursuitTuning tuning;
	if (reined) tuning.turn = kReined;
	LivingMount::State horse = {};
	float x = 0, y = 0, ahead = 800, closest = 1e9f;
	for (float t = 0; t < 60 && s.phase == AiSteering::kDriving; t += kDt) {
		ahead += 2 * 70 * kDt;
		float heading = std::atan2(300.0f / 1500 * std::cos(ahead / 1500), 1.0f);
		AiSteering::PursuitTarget target;
		target.valid = true;
		target.x = 300 * std::sin(ahead / 1500);
		target.y = ahead;
		target.velX = std::sin(heading) * 2 * 70;
		target.velY = std::cos(heading) * 2 * 70;
		AiSteering::Command c = AiSteering::Pursue(s, x, y, horse.heading, horse.speed / 70, target, AiSteering::PursuitFeelers(), tuning, kDt);
		LivingMount::Output out = Rein(horse, c.throttle, c.reverse, c.brake, c.steer, 0, c.pace);
		x += out.worldX * kDt;
		y += out.worldY * kDt;
		closest = std::fmin(closest, std::hypot(target.x - x, target.y - y));
	}
	return closest;
}

static Lanes::Road SteppingRoad()
{
	Lanes::Road road;
	//a straight road whose edges step in and out from point to point as a built road's do
	for (unsigned i = 0; i <= 120; ++i) {
		Lanes::Node node;
		node.point = {0, i * 100.0f, 0};
		node.left = node.right = 150 + 40 * std::sin(i * 1.7f);
		road.nodes.push_back(node);
	}
	Lanes::Prepare(road);
	return road;
}

static Lanes::Road InstalledRoad(const char* name)
{
	std::ifstream file(std::string("config/drivables/patrols/falloutnv_esm-0DA726/") + name);
	std::stringstream text;
	text << file.rdbuf();
	Lanes::Road road;
	if (!file.good() || !Lanes::Parse(text.str().c_str(), road) || Lanes::Prepare(road)) road = {};
	return road;
}

static Lanes::Vehicle LaneHorse(bool reined)
{
	Lanes::Vehicle vehicle;
	vehicle.halfWidth = 40;
	vehicle.front = 107;
	vehicle.rear = 57;
	vehicle.wheelbase = vehicle.front + vehicle.rear;
	vehicle.braking = 3;
	vehicle.accel = 2.2f;
	if (reined) vehicle.turn = kReined;
	return vehicle;
}

//a patrol horse on its lane as LaneRuntime drives it, the plan from the lane model, until it is near the road's end
static unsigned LaneSwings(const Lanes::Road& road, bool reined, float cruise, float& travelled)
{
	Lanes::Vehicle vehicle = LaneHorse(reined);
	Lanes::Ride ride;
	ride.id = 1;
	ride.cruise = cruise;
	ride.halfWidth = vehicle.halfWidth;
	ride.front = vehicle.front;
	ride.rear = vehicle.rear;
	ride.wheelbase = vehicle.wheelbase;
	ride.livingMount = true;
	ride.kind = Lanes::KindOf(ride.halfWidth, true);
	float along = 200;
	Lanes::Pose pose;
	pose.point = Lanes::Place(road, along, Lanes::Lane(road, along, 0, ride.halfWidth));
	pose.heading = Lanes::At(road, along).heading;
	LivingMount::State horse = {};
	horse.heading = pose.heading;
	Lanes::State traffic;
	Lanes::DriveState drive;
	std::vector<Lanes::Plan> plans;
	Swings swings;
	travelled = 0;
	for (float t = 0; t < 150; t += kDt) {
		Lanes::Station at;
		if (!Lanes::Locate(road, pose.point, along, 600, at) || at.along > road.length - 400) break;
		along = at.along;
		travelled = along - 200;
		pose.point.z = at.centre.z;
		ride.along = at.along;
		ride.across = at.across;
		ride.speed = horse.speed / 70;
		ride.yaw = std::remainder(pose.heading - at.heading, 6.28318531f);
		ride.onRoad = at.across <= at.right && at.across >= -at.left;
		Lanes::Input in;
		in.roads = &road;
		in.roadCount = 1;
		in.rides = &ride;
		in.rideCount = 1;
		in.dt = kDt;
		Lanes::Step(traffic, in, plans);
		Lanes::Command c = Lanes::Drive(drive, road, 0, *Lanes::Find(plans, 1), at, pose, horse.speed / 70, vehicle, Lanes::kFar, kDt);
		LivingMount::Output out = Rein(horse, c.throttle, c.reverse, c.brake, c.steer, cruise, c.pace);
		pose.point.x += out.worldX * kDt;
		pose.point.y += out.worldY * kDt;
		pose.heading = horse.heading;
		swings.Step(t, horse.yawRate);
	}
	return swings.count;
}

//a patrol horse told to back while yawed off its road, the yaw it is left with
static float LaneBacking(bool reined, float yaw)
{
	Lanes::Road road = SteppingRoad();
	Lanes::Vehicle vehicle = LaneHorse(reined);
	Lanes::Plan plan;
	plan.id = 1;
	plan.reverse = true;
	float along = 3000;
	Lanes::Pose pose;
	pose.point = Lanes::Place(road, along, 0);
	pose.heading = yaw;
	LivingMount::State horse = {};
	horse.heading = yaw;
	Lanes::DriveState drive;
	for (float t = 0; t < 4; t += kDt) {
		Lanes::Station at;
		if (!Lanes::Locate(road, pose.point, along, 600, at)) break;
		along = at.along;
		float speed = horse.speed / 70;
		Lanes::Command c = Lanes::Drive(drive, road, 0, plan, at, pose, speed, vehicle, Lanes::kFar, kDt);
		LivingMount::Output out = Rein(horse, c.throttle, c.reverse, c.brake, c.steer, 0, 0);
		pose.point.x += out.worldX * kDt;
		pose.point.y += out.worldY * kDt;
		pose.heading = horse.heading;
	}
	return std::remainder(pose.heading, 6.28318531f);
}

static void Reined()
{
	float reined = 0, wheeled = 0;
	unsigned swings[2] = {WanderSwings(true, reined), WanderSwings(false, wheeled)};
	std::printf("wander on a trail found by the fan at a trot: swings reined %u, as a wheel %u, reined rode %.0f units\n", swings[0], swings[1], reined);
	Check(!swings[0] && reined > 20000, "a horse reined for the turn it can shed wanders a winding trail without swinging to and fro");
	Check(swings[1] > 0, "steered as a wheel is, the same wandering horse swings");

	bool routeReined = false, routeWheeled = false;
	swings[0] = RouteSwings(true, routeReined);
	swings[1] = RouteSwings(false, routeWheeled);
	std::printf("recorded route at a trot: swings reined %u, as a wheel %u\n", swings[0], swings[1]);
	Check(routeReined && !swings[0], "a horse reined for the turn it can shed rides a scattered recorded route without swinging to and fro");
	Check(swings[1] > 0, "steered as a wheel is, the same route horse swings");

	float gapReined = FollowGap(true), gapWheeled = FollowGap(false);
	std::printf("follow a trotting leader on a winding path: worst gap reined %.0f, as a wheel %.0f\n", gapReined, gapWheeled);
	Check(gapReined < gapWheeled * 1.25f, "a reined companion keeps its slot behind a winding leader near as well as a wheel");

	float chaseReined = ChaseClosest(true), chaseWheeled = ChaseClosest(false);
	std::printf("hunt someone jogging a winding course: closest reined %.0f, as a wheel %.0f\n", chaseReined, chaseWheeled);
	Check(chaseReined < 50, "a reined hunter rides down someone jogging a winding course");

	float laneReined = 0, laneWheeled = 0;
	Lanes::Road stepping = SteppingRoad();
	for (float cruise : {3.0f, 5.76f}) {
		swings[0] = LaneSwings(stepping, true, cruise, laneReined);
		swings[1] = LaneSwings(stepping, false, cruise, laneWheeled);
		std::printf("patrol lane whose edges step at %.1f m/s: swings reined %u, as a wheel %u, reined rode %.0f units\n", cruise, swings[0], swings[1], laneReined);
		Check(!swings[0] && laneReined > 10000, "a patrol horse reined for the turn it can shed keeps a lane whose edges step without swinging to and fro");
		//at a canter the horse's own short body holds a wheel's pursuit too, the trot shows the swing the rein sheds
		if (cruise == 3.0f) Check(swings[1] > 0, "steered as a wheel is, the same patrol horse swings at a trot");
	}
	Lanes::Road sloan = InstalledRoad("goodsprings-sloan.txt");
	Check(sloan.ready, "the installed Goodsprings to Sloan patrol road loads");
	if (sloan.ready) {
		swings[0] = LaneSwings(sloan, true, 5.76f, laneReined);
		swings[1] = LaneSwings(sloan, false, 5.76f, laneWheeled);
		std::printf("Goodsprings to Sloan patrol road at a canter: swings reined %u, as a wheel %u, reined rode %.0f units\n", swings[0], swings[1], laneReined);
		Check(swings[0] < swings[1] && laneReined > 50000, "a cantering patrol horse reined for the turn its way asks rides the whole of Goodsprings to Sloan and swings less than one steered as a wheel");
		Check(swings[1] > 0, "steered as a wheel is, the same cantering patrol horse swings there");
	}
	for (float yaw : {.3f, -.3f}) {
		float left = LaneBacking(true, yaw);
		std::printf("a reined patrol horse backing yawed %+.2f off its road is left at %+.2f\n", yaw, left);
		Check(std::fabs(left) < std::fabs(yaw) * .5f, "a reined patrol horse backing along its road turns its nose back onto the road's line");
	}

	//the wheel's own law is untouched: the steer is the heading error over the band, the pursuit gain or the rack over the lock
	WanderSteer::Inputs in;
	in.heading = .1f;
	in.dt = kDt;
	in.cruise = 3;
	in.destValid = true;
	in.destX = 1000;
	in.destY = 5000;
	in.arriveRadius = 300;
	WanderSteer::State wander;
	float error = WanderSteer::WrapPi(std::atan2(in.destX, in.destY) - in.heading);
	bool wheel = WanderSteer::Step(wander, in).steer == WanderSteer::Clamp(error / in.steerBand, -1, 1);
	in.turn = kReined;
	wander = {};
	bool rein = WanderSteer::Step(wander, in).steer == ReinLaw::Steer(kReined, error);
	Check(wheel && rein, "a wandering ride steers the heading error over its band, a horse's rein asks for the turn it can shed");

	AiSteering::State route;
	route.phase = AiSteering::kDriving;
	route.route = {{0, 0, 0}, {100, 800, 0}, {200, 1600, 0}};
	AiSteering::State reinedRoute = route;
	AiSteering::Point near = AiSteering::Ahead(route, 0, 0, 300);
	error = AiSteering::WrapPi(std::atan2(near.x, near.y) - .05f);
	wheel = AiSteering::Step(route, 0, 0, .05f, 0, 3, kDt).steer == AiSteering::Clamp(error / 0.35f, -1, 1);
	rein = AiSteering::Step(reinedRoute, 0, 0, .05f, 0, 3, kDt, false, kReined).steer == ReinLaw::Steer(kReined, error);
	Check(wheel && rein, "a route ride steers the heading error over its band, a horse's rein asks for the turn it can shed");

	FormationFollow::State follow, reinedFollow;
	FormationFollow::Target slot;
	slot.valid = true;
	slot.x = 120;
	slot.y = 600;
	FormationFollow::Tuning tuning, reinedTuning;
	reinedTuning.turn = kReined;
	error = FormationFollow::WrapPi(std::atan2(slot.x, slot.y));
	float farMix = FormationFollow::Clamp((std::hypot(slot.x, slot.y) - tuning.settleGap) / (tuning.farGap - tuning.settleGap), 0, 1);
	float gain = tuning.steerGain * (1 + (tuning.steerGainFarScale - 1) * farMix);
	wheel = FormationFollow::Step(follow, 0, 0, 0, 0, 5, slot, FormationFollow::Feelers(), tuning, kDt).steer == FormationFollow::Clamp(error * gain, -1, 1);
	rein = FormationFollow::Step(reinedFollow, 0, 0, 0, 0, 5, slot, FormationFollow::Feelers(), reinedTuning, kDt).steer == ReinLaw::Steer(kReined, error);
	Check(wheel && rein, "a follower steers the heading error times its gain, a horse's rein asks for the turn it can shed");

	AiSteering::PursuitState chase, reinedChase;
	chase.phase = reinedChase.phase = AiSteering::kDriving;
	AiSteering::PursuitTarget quarry;
	quarry.valid = true;
	quarry.x = 100;
	quarry.y = 300;
	AiSteering::PursuitTuning pursuit, reinedPursuit;
	reinedPursuit.turn = kReined;
	error = AiSteering::WrapPi(std::atan2(quarry.x, quarry.y));
	wheel = AiSteering::Pursue(chase, 0, 0, 0, 0, quarry, AiSteering::PursuitFeelers(), pursuit, kDt).steer == AiSteering::Clamp(error * pursuit.steerGain, -1, 1);
	rein = AiSteering::Pursue(reinedChase, 0, 0, 0, 0, quarry, AiSteering::PursuitFeelers(), reinedPursuit, kDt).steer == ReinLaw::Steer(kReined, error);
	Check(wheel && rein, "a hunter steers the heading error times its gain, a horse's rein asks for the turn it can shed");

	Lanes::Road straight = SteppingRoad();
	Lanes::Plan plan;
	plan.id = 1;
	plan.speed = 3;
	Lanes::Pose pose;
	pose.point = Lanes::Place(straight, 1000, -60);
	pose.heading = .1f;
	Lanes::Station at;
	Lanes::Locate(straight, pose.point, 1000, 600, at);
	Lanes::Vehicle car;
	Lanes::DriveState carDrive, horseDrive;
	Lanes::Command wound = Lanes::Drive(carDrive, straight, 0, plan, at, pose, 0, car, Lanes::kFar, kDt);
	Lanes::Command reinedLane = Lanes::Drive(horseDrive, straight, 0, plan, at, pose, 0, LaneHorse(true), Lanes::kFar, kDt);
	auto towards = [&](const Lanes::Command& c) {
		float dx = c.target.x - pose.point.x, dy = c.target.y - pose.point.y;
		return std::make_pair(std::remainder(std::atan2(dx, dy) - pose.heading, 2 * 3.14159265358979f), std::hypot(dx, dy));
	};
	auto [carError, carReach] = towards(wound);
	float rack = std::clamp(std::atan(2 * car.wheelbase * std::sin(carError) / carReach) / car.steerLimit, -1.0f, 1.0f);
	wheel = wound.steer == std::clamp(rack, -Lanes::kSteerRate * kDt, Lanes::kSteerRate * kDt);
	rein = reinedLane.steer == ReinLaw::Steer(kReined, towards(reinedLane).first) && reinedLane.steer != 0;
	Check(wheel && rein, "a patrol ride winds its wheel toward the rack, a horse's rein asks at once for the turn it can shed");
}

int main()
{
	ReverseConvention();
	CompanionEscape();
	Pace();
	RouteBend();
	People();
	Reined();
	std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}

#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/LaneRuntime.h"
#include "internal/havok.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/FlightQuery.h"
#include "drivables/LaneBlockers.h"
#include "drivables/LaneRounds.h"
#include "drivables/LaneSweep.h"
#include "drivables/Log.h"
#include "drivables/MineHazards.h"
#include "drivables/PatrolDetour.h"
#include "drivables/PatrolRoads.h"
#include "drivables/ProfileConfig.h"
#include "drivables/RideBraking.h"
#include "drivables/RideContinuation.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficDraw.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/HorseGaitPolicy.h"
#include "drivables/HorseAnimTrace.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/DriverModel.h"
#include "src/LaneDrive.h"
#include "src/RoadTrafficAccess.h"
#include "src/BuildMode.h"
#include "RoadWetness.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace Drivables::LaneRuntime {
	constexpr float kPi = 3.14159265f;
	constexpr float kLocateWindow = 600.0f;
	constexpr float kFindReach = 1500.0f; //a bound ride lost from its window is looked for this near its road
	constexpr float kForeignReach = 800.0f; //an unbound ride is looked for this near a road's centre line
	constexpr float kLearnAfter = 2.0f; //seconds a ride stands held by what its sweep meets before the lanes learn it
	constexpr float kLearnFlicker = 1.0f; //seconds the sweep may lose a hit while the ride stands before it is a different hold
	constexpr float kPressAfter = 5.0f; //seconds stood behind a living thing, hooted at, before the ride presses on and the push moves it
	constexpr float kPushPace = 1.5f; //m/s it presses on at, under the speed the push does harm
	constexpr float kStill = .3f;
	constexpr float kMoving = .5f;
	//the sweep looks no further than this, and gives up a chord that strays further than this from the lane
	constexpr float kSweepReach = 3000.0f, kSweepStep = 150.0f, kSweepStray = 60.0f;
	constexpr float kStandingAfter = 5.0f; //the lanes' own stuck and parked times before a ride is passed
	constexpr float kKnownReach = 3000.0f; //rides the sweep passes through, this near
	constexpr uint32_t kMaxEntries = 16;
	constexpr float kPeakTorqueShare = .35f; //of the idle to redline span, where DrivingDynamics::TorqueCurve peaks
	constexpr float kGravity = 9.81f;
	constexpr float kMostAccel = 10.0f;

	struct Entry {
		uint32_t vehicle = 0, serial = 0, lastControl = 0;
		Lanes::DriveState drive;
		Lanes::Station station;
		float vx = 0, vy = 0, bodyHalfWidth = 0;
		//its launch acceleration, 0 until its first control update reads its profile
		float accel = 0;
		Outcome outcome;
		//held stood by its sweep, and the reference the hold names when it names one
		bool held = false;
		uint32_t hit = 0;
		float hitFor = 0, hitAge = 0, personFor = 0, telemetry = 0;
		Lanes::Wait loggedWait = Lanes::Wait::None;
		Lanes::Recovery loggedRecovery = Lanes::Recovery::None;
		bool located = false;
	};

	struct Box {
		float minX = 0, maxX = 0, minY = 0, maxY = 0;
	};

	static Lanes::State s_state;
	//the patrol roads as the lanes read them, a road grown beside a shut stretch standing in for the plain one
	static std::vector<Lanes::Road> s_view;
	static Lanes::NarrowCache s_narrows;
	static std::vector<Lanes::Ride> s_rides;
	static std::vector<Lanes::Point> s_points;
	static std::vector<Lanes::Plan> s_plans;
	static std::vector<Lanes::Section> s_logged;
	static std::vector<uint8_t> s_ridden;
	static std::vector<Box> s_boxes;
	static Entry s_entries[kMaxEntries];
	static uint32_t s_frame = 0, s_generation = 0;

	static Entry* Lookup(uint32_t vehicle)
	{
		for (Entry& e : s_entries)
			if (vehicle && e.vehicle == vehicle) return &e;
		return nullptr;
	}

	static Entry* Track(uint32_t vehicle, uint32_t serial)
	{
		Entry* e = Lookup(vehicle);
		if (e && e->serial == serial) return e;
		if (!e)
			for (Entry& free : s_entries)
				if (!free.vehicle) {
					e = &free;
					break;
				}
		if (!e) return nullptr;
		*e = {};
		e->vehicle = vehicle;
		e->serial = serial;
		e->lastControl = s_frame;
		return e;
	}

	//what holds a ride stood by its sweep holds it whether or not it names a reference, through a moment's flicker of the sweep
	static void Hold(Entry& e, bool bySweep, uint32_t ref, bool stood, float dt)
	{
		if (bySweep && e.held && ref == e.hit) {
			e.hitFor += dt;
			e.hitAge = 0;
		} else if (bySweep) {
			e.held = true;
			e.hit = ref;
			e.hitFor = dt;
			e.hitAge = 0;
		} else if (e.held && stood && e.hitAge < kLearnFlicker) {
			e.hitAge += dt;
			e.hitFor += dt;
		} else {
			e.held = false;
			e.hit = 0;
			e.hitFor = 0;
			e.hitAge = 0;
		}
	}

	static float Across(const Lanes::Station& s, Lanes::Point at)
	{
		return (at.x - s.centre.x) * std::cos(s.heading) - (at.y - s.centre.y) * std::sin(s.heading);
	}

	//on its road near its last place, else anywhere on it facing its way, else its last place with how far it stands off
	static bool Place(const Lanes::Road& road, Lanes::Point at, float hint, float heading, Lanes::Station& out)
	{
		uint8_t direction = 0;
		if (Lanes::Locate(road, at, hint, kLocateWindow, out) || Lanes::Find(road, at, heading, kFindReach, out, direction)) return true;
		out = Lanes::At(road, hint);
		out.across = Across(out, at);
		return false;
	}

	static float OwnHeading(const Lanes::Station& s, uint8_t direction) { return direction ? s.heading + kPi : s.heading; }

	static void Fill(Lanes::Ride& ride, const RoadTrafficAccess::Snapshot& snapshot, const Lanes::Station& s, uint8_t direction)
	{
		float heading = OwnHeading(s, direction);
		ride.direction = direction;
		ride.along = s.along;
		ride.across = s.across;
		ride.speed = snapshot.vx * std::sin(heading) + snapshot.vy * std::cos(heading);
		ride.yaw = std::remainder(snapshot.pose.heading - heading, 2 * kPi);
		ride.halfWidth = snapshot.halfWidth;
		ride.front = snapshot.front;
		ride.rear = snapshot.rear;
		ride.braking = snapshot.braking;
		ride.cruise = snapshot.cruise;
		ride.turnRadius = snapshot.turnRadius;
		ride.lateralAccel = snapshot.lateralAccel;
		ride.wheelbase = snapshot.front + snapshot.rear;
		ride.livingMount = snapshot.horse;
		ride.kind = Lanes::KindOf(snapshot.halfWidth, snapshot.horse, snapshot.towing);
		ride.onRoad = s.across <= s.right && s.across >= -s.left;
	}

	static void Bounds(const std::vector<Lanes::Road>& roads)
	{
		s_boxes.assign(roads.size(), {});
		for (uint32_t r = 0; r < roads.size(); ++r) {
			Box& box = s_boxes[r];
			box.minX = box.minY = Lanes::kFar;
			box.maxX = box.maxY = -Lanes::kFar;
			for (const auto& node : roads[r].nodes) {
				float reach = (std::max)(node.left, node.right) + kForeignReach;
				box.minX = (std::min)(box.minX, node.point.x - reach);
				box.maxX = (std::max)(box.maxX, node.point.x + reach);
				box.minY = (std::min)(box.minY, node.point.y - reach);
				box.maxY = (std::max)(box.maxY, node.point.y + reach);
			}
		}
	}

	//an unbound ride counts on the road its body overlaps, nearest its centre line
	//where each foreign ride was last placed, searched near first
	struct ForeignPlace {
		uint32_t vehicle = 0, road = 0, frame = 0;
		float along = 0;
	};
	static ForeignPlace s_foreign[Lanes::kMaxRides];

	static void AddForeign(const std::vector<Lanes::Road>& roads, uint32_t vehicle)
	{
		if (!vehicle || s_rides.size() >= Lanes::kMaxRides) return;
		for (const auto& ride : s_rides)
			if (ride.id == vehicle) return;
		const auto snapshot = RoadTrafficAccess::Read(vehicle);
		if (!snapshot.valid) return;
		Lanes::Point at{snapshot.pose.x, snapshot.pose.y, snapshot.pose.z};
		Lanes::Station best;
		uint8_t bestDirection = 0;
		int32_t bestRoad = -1;
		ForeignPlace* place = nullptr;
		for (auto& p : s_foreign)
			if (p.vehicle == vehicle || (!place && p.frame + 1 < s_frame)) place = &p;
		if (place && place->vehicle == vehicle && place->frame + 1 >= s_frame && place->road < roads.size() && roads[place->road].ready
			&& Lanes::Locate(roads[place->road], at, place->along, kLocateWindow, best)
			&& !(best.across - snapshot.halfWidth > best.right || best.across + snapshot.halfWidth < -best.left)) {
			float own = std::remainder(snapshot.pose.heading - best.heading, 2 * kPi);
			bestDirection = std::fabs(own) <= kPi * .5f ? 0 : 1;
			bestRoad = int32_t(place->road);
		}
		const bool cached = bestRoad >= 0;
		for (uint32_t r = 0; r < roads.size() && !cached; ++r) {
			const Box& box = s_boxes[r];
			if (!roads[r].ready || at.x < box.minX || at.x > box.maxX || at.y < box.minY || at.y > box.maxY) continue;
			Lanes::Station s;
			uint8_t direction = 0;
			if (!Lanes::Find(roads[r], at, snapshot.pose.heading, kForeignReach, s, direction)) continue;
			if (s.across - snapshot.halfWidth > s.right || s.across + snapshot.halfWidth < -s.left) continue;
			if (bestRoad >= 0 && std::fabs(s.across) >= std::fabs(best.across)) continue;
			best = s;
			bestDirection = direction;
			bestRoad = int32_t(r);
		}
		if (place) *place = {};
		if (bestRoad < 0) return;
		if (place) *place = {vehicle, uint32_t(bestRoad), s_frame, best.along};
		Lanes::Ride ride;
		ride.id = vehicle;
		ride.road = uint32_t(bestRoad);
		Fill(ride, snapshot, best, bestDirection);
		ride.controlled = false;
		s_rides.push_back(ride);
		s_points.push_back(at);
	}

	static void LogSections()
	{
		if constexpr (BuildMode::Logging) {
			for (const auto& sec : s_state.sections) {
				const Lanes::Section* old = nullptr;
				for (const auto& logged : s_logged)
					if (logged.id == sec.id) old = &logged;
				if (old && old->held == sec.held && old->grantee == sec.grantee && old->conflict == sec.conflict) continue;
				Log("lanes: section %u on %s %.0f to %.0f%s, held %u grantee %08X%s, waiting %.1f/%.1f admitted %u priority %u", sec.id,
					PatrolRoads::RoadName(sec.road), sec.begin, sec.end, sec.baked ? " baked" : "", sec.held, sec.grantee,
					sec.conflict ? " conflict" : "", sec.waiting[0], sec.waiting[1], sec.admitted, sec.priority);
			}
			s_logged = s_state.sections;
		}
	}

	//what the lanes cost the frame, in microseconds, logged every kCostEvery seconds
	struct Cost {
		double total = 0, worst = 0;
		uint32_t count = 0;
	};
	constexpr float kCostEvery = 5.0f;
	static Cost s_frameCost, s_foreignCost, s_blockersCost, s_stepCost, s_controlsCost, s_sweepCost;
	static float s_costIn = kCostEvery;

	struct Timed {
		Cost& cost;
		std::chrono::steady_clock::time_point began = BuildMode::Logging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
		~Timed()
		{
			if constexpr (!BuildMode::Logging) return;
			double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - began).count();
#if DRIVABLES_BUILD_MODE == 0
			if (&cost == &s_frameCost || &cost == &s_blockersCost) {
				if (auto* frame = HorseAnimTrace::Current()) {
					if (&cost == &s_frameCost) frame->laneMs += us / 1000;
					else frame->blockerMs += us / 1000;
				}
			}
#endif
			cost.total += us;
			cost.worst = (std::max)(cost.worst, us);
			++cost.count;
		}
	};

	static void LogCost(float dt)
	{
		if ((s_costIn -= dt) > 0) return;
		s_costIn = kCostEvery;
		auto line = [](const Cost& c) {
			static char text[4][64];
			static uint32_t next = 0;
			char* out = text[next++ % 4];
			snprintf(out, 64, "%.0f us x%u (worst %.0f)", c.count ? c.total / c.count : 0.0, c.count, c.worst);
			return out;
		};
		Log("lanes: cost per call over %.0fs, frame %s, foreign %s, blockers %s", kCostEvery, line(s_frameCost), line(s_foreignCost),
			line(s_blockersCost));
		Log("lanes: cost per call over %.0fs, step %s, controls %s, sweep %s", kCostEvery, line(s_stepCost), line(s_controlsCost),
			line(s_sweepCost));
		s_frameCost = s_foreignCost = s_blockersCost = s_stepCost = s_controlsCost = s_sweepCost = {};
	}

	void BeginFrame(float dt)
	{
		if constexpr (BuildMode::Logging) LogCost(dt);
		Timed frameTimer{s_frameCost};
		++s_frame;
		PatrolDetour::Update(dt);
		const uint32_t generation = PatrolRoads::Generation();
		const auto& plain = PatrolRoads::Roads();
		if (generation != s_generation || s_boxes.size() != plain.size() || s_view.size() != plain.size()) {
			Lanes::Reset(s_state);
			s_narrows = {};
			for (Entry& e : s_entries) e = {};
			s_logged.clear();
			LaneBlockers::Reset();
			LaneRounds::Reset();
			s_view = plain;
			Bounds(s_view);
			s_generation = generation;
		} else if (LaneRounds::Update(plain, s_view, s_rides, s_plans, dt))
			Bounds(s_view);
		s_rides.clear();
		s_points.clear();
		s_plans.clear();
		const auto& roads = s_view;
		if (roads.empty()) {
			MineHazards::Release(MineHazards::kPilot);
			return;
		}
		s_ridden.assign(roads.size(), 0);
		PatrolRoads::Bound bound[kMaxEntries];
		uint32_t count = PatrolRoads::Bindings(bound, kMaxEntries);
		bool piloted = false;
		for (uint32_t i = 0; i < count; ++i)
			if (bound[i].road < roads.size() && roads[bound[i].road].ready && bound[i].away) piloted = true;
		for (uint32_t i = 0; i < count && s_rides.size() < Lanes::kMaxRides; ++i) {
			const auto& b = bound[i];
			//a ride on its way round is off its lane, the lanes see it as they see any ride not theirs
			if (b.road >= roads.size() || !roads[b.road].ready || b.away) continue;
			const auto snapshot = RoadTrafficAccess::Read(b.vehID);
			if (generation != PatrolRoads::Generation()) return;
			Entry* e = Track(b.vehID, b.serial);
			if (!snapshot.valid || !e) continue;
			const Lanes::Road& road = roads[b.road];
			Lanes::Point at{snapshot.pose.x, snapshot.pose.y, snapshot.pose.z};
			Lanes::Ride ride;
			ride.id = b.vehID;
			ride.road = b.road;
			e->located = Place(road, at, b.along, snapshot.pose.heading, e->station);
			Fill(ride, snapshot, e->station, b.direction);
			if (TESForm* form = LookupForm(b.vehID); form && form->GetIsReference()) {
				const Config* config = ProfileForVehicle(static_cast<TESObjectREFR*>(form));
				ride.mayTurn = PatrolRoads::MayTurn(b.road, b.direction, config && config->routeClass ? config->routeClass : RouteAccess::kUnclassified);
			}
			ride.halfWidth = (std::max)(ride.halfWidth, e->bodyHalfWidth);
			if (e->accel > 0) ride.accel = (std::min)(ride.accel, e->accel);
			if (b.cruise >= 0) ride.cruise = b.cruise;
			if (Traffic::UnderFireResponse(b.vehID) == UnderFire::kFlee)
				if (const auto* bank = SessionForVehicle(b.vehID))
					ride.cruise = UnderFire::Pace(ride.cruise, bank->cfg.topSpeed / 70.0f,
						HorseGaitPolicy::Rung(bank->cfg.mountGallopAnimSpeed, bank->cfg.mountSprintThreshold) / 70.0f, snapshot.horse);
			ride.leader = snapshot.leader;
			ride.controlled = !b.held && e->lastControl + 1 >= s_frame;
			ride.givingWay = ride.controlled ? e->outcome.givingWay : 0;
			ride.located = e->located;
			ride.blockedAhead = e->held;
			ride.blockedOn = e->hit;
			ride.groundPending = LaneRounds::Pending(b.road, b.vehID, ride.along);
			ride.mayAsk = PatrolDetour::MayAsk(b.vehID, b.serial, Lanes::Own(road, b.direction, ride.along));
			ride.turnRound = b.turnRound;
			e->vx = snapshot.vx;
			e->vy = snapshot.vy;
			if (e->located) PatrolRoads::Placed(b.vehID, b.serial, e->station.along, ride.halfWidth);
			s_ridden[b.road] = 1;
			s_rides.push_back(ride);
			s_points.push_back(at);
		}
		if (piloted) MineHazards::Gather(dt, MineHazards::kPilot);
		else MineHazards::Release(MineHazards::kPilot);
		for (Entry& e : s_entries) {
			bool kept = false;
			for (uint32_t i = 0; i < count && !kept; ++i) kept = bound[i].vehID == e.vehicle && bound[i].serial == e.serial;
			if (!kept) e = {};
		}
		{
			Timed timer{s_foreignCost};
			if (s_playerSession.driveActive) AddForeign(roads, s_playerSession.vehRefID);
			for (const auto& bank : s_aiSessions)
				if (bank.driveActive) AddForeign(roads, bank.vehRefID);
		}
		if (generation != PatrolRoads::Generation()) return;
		{
			Timed timer{s_blockersCost};
			LaneBlockers::Update(roads, s_ridden, generation, dt, PatrolRoads::ObstacleIndices());
		}
		if (generation != PatrolRoads::Generation()) return;
		Lanes::Input input;
		input.roads = roads.data();
		input.roadCount = uint32_t(roads.size());
		input.blockers = LaneBlockers::Blockers();
		input.rides = s_rides.data();
		input.rideCount = uint32_t(s_rides.size());
		input.dt = dt;
		const auto& links = PatrolRoads::Links();
		input.links = links.data();
		input.linkCount = uint32_t(links.size());
		{
			Timed timer{s_stepCost};
			Lanes::Step(s_state, input, s_narrows, s_plans);
		}
		LogSections();
		if constexpr (BuildMode::Logging) {
			if (s_state.unexplained) Log("lanes: %u rides told to stand with no cause named, a fault in the lanes", s_state.unexplained);
		}
	}

	//the placed rides nearest the vehicle, the sweep passes through them. the lanes keep rides apart along the road, so one on
	//the same road far along it yet close on the ground, on another leg of a hairpin, is not known: the sweep sees it
	static uint32_t Known(uint32_t vehicle, Lanes::Point at, uint32_t* out, uint32_t max)
	{
		std::pair<float, uint32_t> nearby[Lanes::kMaxRides];
		uint32_t count = 0;
		const Lanes::Ride* self = nullptr;
		for (const Lanes::Ride& r : s_rides)
			if (r.id == vehicle) self = &r;
		for (size_t i = 0; i < s_rides.size() && count < Lanes::kMaxRides; ++i) {
			float d = std::hypot(s_points[i].x - at.x, s_points[i].y - at.y);
			const bool sameRoadFar = self && s_rides[i].road == self->road && std::fabs(s_rides[i].along - self->along) > kKnownReach;
			if (s_rides[i].id != vehicle && d <= kKnownReach && !sameRoadFar) nearby[count++] = {d, s_rides[i].id};
		}
		std::sort(nearby, nearby + count);
		count = (std::min)(count, max);
		for (uint32_t i = 0; i < count; ++i) out[i] = nearby[i].second;
		return count;
	}

	static bool Stopping(Lanes::Wait wait)
	{
		return wait == Lanes::Wait::Leader || wait == Lanes::Wait::Oncoming || wait == Lanes::Wait::Exit || wait == Lanes::Wait::Closed
			|| wait == Lanes::Wait::Person;
	}

	static const char* RecoveryName(Lanes::Recovery recovery)
	{
		return recovery == Lanes::Recovery::Reverse ? "reverse" : recovery == Lanes::Recovery::TurnBack ? "turn back"
			: recovery == Lanes::Recovery::GiveUp                                                       ? "give up"
																										: "none";
	}

	//the lane point as far along its travel as the ride needs to stop from its speed, at the plan's lateral there, brought
	//nearer while the chord to it from the end of the near chord strays from the lane. backing, it is the lane behind
	static bool FarPoint(const Lanes::Road& road, uint8_t direction, const Lanes::Plan& plan, const Lanes::Station& station,
		float speed, const Lanes::Vehicle& vehicle, float nearRun, const Lanes::Point& from, bool backward, Lanes::Point& out)
	{
		if (backward) speed = (std::max)(std::fabs(speed), Lanes::kReversePace);
		float stopping = speed * speed / (2 * (std::max)(vehicle.braking, .5f)) * Lanes::kUnitsPerMetre + Lanes::kStandoff
			+ (backward ? vehicle.rear : vehicle.front);
		float reach = (std::min)(kSweepReach, stopping) - nearRun;
		if (!(reach > kSweepStep)) return false;
		const float own = Lanes::Own(road, direction, station.along);
		auto lateral = [&](float ahead) {
			if (backward) return plan.lateral[0];
			float k = (std::max)(0.0f, ahead / (std::max)(plan.profileStep, 1.0f));
			uint32_t i = (std::min)((uint32_t)k, Lanes::kProfile - 2);
			float t = (std::min)(1.0f, k - i);
			return plan.lateral[i] + (plan.lateral[i + 1] - plan.lateral[i]) * t;
		};
		auto at = [&](float ahead) {
			float travelled = backward ? (std::max)(0.0f, own - ahead) : (std::min)(road.length, own + ahead);
			return Lanes::Place(road, Lanes::Forward(road, direction, travelled), lateral(ahead));
		};
		for (uint32_t tries = 0; tries < 4 && reach > kSweepStep; ++tries, reach *= .5f) {
			Lanes::Point end = at(nearRun + reach), mid = at(nearRun + reach * .5f);
			float cx = (from.x + end.x) * .5f - mid.x, cy = (from.y + end.y) * .5f - mid.y;
			if (std::hypot(cx, cy) > kSweepStray) continue;
			out = end;
			return true;
		}
		return false;
	}

	//m/s² at full throttle on flat ground from a stand. a horse gains its gait speed at its mount acceleration, as
	//LivingMount steps it, scaled the way PlanningBraking scales it. a wheeled ride gets first gear at peak torque through
	//its driveline, held to what its driven tyres grip, less rolling resistance
	static float LaunchAccel(const Config& config)
	{
		float accel = 0;
		if (config.livingMount) accel = config.mountAccel * HorseExperiencePolicy::Speed({}) / Lanes::kUnitsPerMetre;
		else {
			const DrivingDynamics::Parameters p = BuildDynamicsParameters(config);
			float rpm = p.engineIdleRPM + kPeakTorqueShare * (p.engineMaxRPM - p.engineIdleRPM);
			float force = DrivingDynamics::TractiveForceAtRPM(p, rpm, DrivingDynamics::TransmissionRatioForGear(p, 1), 1, false);
			float wheelbase = p.frontDistance + p.rearDistance;
			float driven = p.allWheelDrive || !(wheelbase > 0) ? 1.0f : p.frontDistance / wheelbase;
			accel = (std::min)(force / p.mass, p.friction * kGravity * driven) - p.rollingResistance * kGravity;
		}
		return std::isfinite(accel) && accel > 0 ? (std::min)(accel, kMostAccel) : Lanes::Vehicle{}.accel;
	}

	Lanes::Vehicle Body(uint32_t vehicleID, const Config& config, float speed)
	{
		Lanes::Vehicle vehicle;
		vehicle.wheelbase = EffectiveDynamicsFrontDistance(config) + EffectiveDynamicsRearDistance(config);
		float grip = DrivingDynamics::Clamp(config.lateralGripScale, .5f, 1.5f) * RoadWetness::SteeringGrip(UsesTyreContact(config));
		auto envelope = DrivingDynamics::ResolveSteeringEnvelope(std::fabs(speed), config.steerLateralG * grip, config.steerHighSpeedG * grip,
			config.steerBlendStart, config.steerBlendEnd, config.steerHighSpeedRate);
		vehicle.steerLimit = DrivingDynamics::SpeedSensitiveSteeringLimit(std::fabs(speed), vehicle.wheelbase / 70, envelope.lateralG,
								 config.steerMax, config.steerMin)
			* .0174532925f;
		vehicle.halfWidth = RoadTrafficAccess::HalfWidth(vehicleID, config);
		vehicle.front = EffectiveDynamicsFrontDistance(config);
		vehicle.rear = EffectiveDynamicsRearDistance(config);
		vehicle.braking = PlanningBraking(config);
		vehicle.turn = ReinLaw::Mount(config.livingMount != 0, config.mountTurnRate, config.mountTurnRelease);
		return vehicle;
	}

	void Controls(TESObjectREFR* veh, const Config& config, const Lane& lane, float heading, float speed, float dt, bool held,
		DriveActions& out, RoadControlFilter filter, Outcome& outcome)
	{
		Timed controlsTimer{s_controlsCost};
		outcome = {};
		out = {};
		out.brake = 1;
		out.analogueSteer = true;
		const uint32_t vehicleID = veh ? veh->refID : 0;
		Entry* e = Track(vehicleID, lane.serial);
		const auto& roads = s_view;
		const Lanes::Plan* found = Lanes::Find(s_plans, vehicleID);
		if (!e) return;
		e->lastControl = s_frame;
		e->outcome.givingWay = 0;
		if (held || !found || lane.road >= roads.size() || !roads[lane.road].ready) {
			e->drive.pace = 0;
			e->held = false;
			e->hit = 0;
			outcome.waiting = held;
			outcome.located = e->located;
			e->outcome = outcome;
			return;
		}
		const Lanes::Plan plan = *found;
		const Lanes::Road& road = roads[lane.road];
		const uint32_t generation = PatrolRoads::Generation();
		const auto continuation = RideContinuation::Capture();
		auto current = [&]() {
			if (!RideContinuation::Current(continuation) || PatrolRoads::Generation() != generation || LookupForm(vehicleID) != veh
				|| PatrolRoads::Serial(vehicleID) != lane.serial) return false;
			e = Lookup(vehicleID);
			return e && e->serial == lane.serial;
		};
		auto stop = [&]() {
			out = {};
			out.brake = 1;
			out.analogueSteer = true;
		};
		Lanes::Point at{veh->position.x, veh->position.y, veh->position.z};
		Lanes::Station station;
		bool located = Place(road, at, e->station.along, heading, station);
		//the measured speed is unsigned, the frame's velocity says which way it runs
		float signedSpeed = e->vx * std::sin(heading) + e->vy * std::cos(heading) < 0 ? -std::fabs(speed) : std::fabs(speed);
		Lanes::Vehicle vehicle = Body(vehicleID, config, speed);
		vehicle.halfWidth = (std::max)(vehicle.halfWidth, e->bodyHalfWidth);
		if (!(e->accel > 0)) e->accel = LaunchAccel(config);
		vehicle.accel = e->accel;
		const Lanes::Pose pose{at, heading};
		Lanes::DriveState aimState = e->drive;
		const Lanes::Command aim = Lanes::Drive(aimState, road, lane.direction, plan, station, pose, signedSpeed, vehicle, Lanes::kFar, dt);
		LaneSweep::Hit hit;
		//ahead along the plan when driving, behind along the lane when backing, each to where the ride could still stop
		const bool backward = aim.backing;
		bool sweep = plan.recovery != Lanes::Recovery::GiveUp && (backward || aim.throttle > 0 || std::fabs(speed) > kStill);
		if (sweep) {
			Timed sweepTimer{s_sweepCost};
			//the lanes keep rides apart along their lanes, backing included: a ride turning round leaves them and sweeps every ride
			uint32_t known[FlightQuery::Params::kExcludeSlots - 1];
			uint32_t knownCount = aim.turn != Lanes::Turn::None ? 0 : Known(vehicleID, at, known, FlightQuery::Params::kExcludeSlots - 1);
			const uint32_t rider = Traffic::RiderOfRide(vehicleID);
			bool swept = LaneSweep::Cast(veh, rider, config, aim.sweepHalf, known, knownCount, nullptr, aim.target, backward, hit);
			if (!current() || !swept) {
				stop();
				return;
			}
			if (hit.halfWidth > e->bodyHalfWidth) e->bodyHalfWidth = hit.halfWidth;
			const float nearRun = std::hypot(aim.target.x - at.x, aim.target.y - at.y);
			//an unfinished cast proves nothing past the pursuit point, the ride may close on it and no further
			if (!hit.complete) hit.swept = nearRun;
			Lanes::Point beyond, reached = aim.target;
			if (hit.complete && hit.swept >= Lanes::kFar && aim.turn == Lanes::Turn::None
				&& FarPoint(road, lane.direction, plan, station, signedSpeed, vehicle, nearRun, aim.target, backward, beyond)) {
				reached = beyond;
				LaneSweep::Hit next;
				swept = LaneSweep::Cast(veh, rider, config, aim.sweepHalf, known, knownCount, &hit.end, beyond, backward, next);
				if (!current() || !swept) {
					stop();
					return;
				}
				if (!next.complete) hit.swept = nearRun + std::hypot(beyond.x - aim.target.x, beyond.y - aim.target.y) * .5f;
				else if (next.swept < Lanes::kFar) {
					hit.swept = nearRun + next.swept;
					hit.ref = next.ref;
					hit.person = next.person;
					hit.point = next.point;
				}
			}
			//the sweep passes over a mine, its keep-out stops the ride short of it and is never learned: the rider is what sets it off
			const MineKeepOut::Mine* mines = nullptr;
			if (const UInt32 mineCount = MineHazards::Mines(mines)) {
				const MineKeepOut::Cut cut = MineKeepOut::Nearest(at, aim.target, reached, 0.0f, MineHazards::Space(veh->parentCell), mines, mineCount);
				if (cut.refID && cut.room < hit.swept) {
					hit.swept = cut.room;
					hit.ref = 0;
					hit.person = 0;
				}
			}
		}
		//a living thing in the way is never waited on for long: hooted at, then pressed on at a walking pace so the push at
		//contact moves it aside
		if (hit.person && std::fabs(speed) < kStill) e->personFor += dt;
		else if (!hit.person) e->personFor = 0;
		Lanes::Plan driven = plan;
		if (hit.person && e->personFor >= kPressAfter) {
			hit.swept = Lanes::kFar;
			driven.speed = (std::min)(driven.speed, kPushPace);
		}
		const Lanes::Command command = Lanes::Drive(e->drive, road, lane.direction, driven, station, pose, signedSpeed, vehicle, hit.swept, dt);
		out.throttle = command.throttle;
		out.brake = command.brake;
		out.reverse = command.reverse;
		out.steer = command.steer;
		out.pace = command.pace;
		const uint32_t givingWay = filter.Apply(out);
		if (!current()) {
			stop();
			return;
		}
		//something the lanes do not know of that holds the ride stopped and names a reference is learned, a leftover among them cleared unseen
		const bool heldBySweep = !hit.person && std::fabs(speed) < kStill && !strcmp(command.reason, "swept hit");
		Hold(*e, heldBySweep, hit.ref, std::fabs(speed) < kStill, dt);
		if (heldBySweep && hit.ref && e->hitFor >= kLearnAfter) {
			LaneBlockers::Learn(road, lane.road, e->hit, hit.point);
			TrafficLeftovers::NoteBlocking(e->hit);
			e->hitFor = 0;
			if (!current()) {
				stop();
				return;
			}
		}
		if (TrafficDraw::Enabled()) {
			TrafficDraw::Begin(vehicleID);
			TrafficDraw::Centre(road, lane.direction, Lanes::Own(road, lane.direction, station.along), 200, 900);
			TrafficDraw::Line(at, command.target, TrafficDraw::Tone::Chosen);
			TrafficDraw::Mark(command.target, TrafficDraw::Tone::Aim, "aim");
			if (hit.swept < Lanes::kFar && (hit.ref || hit.person)) TrafficDraw::Blocker(hit.point, hit.person ? hit.person : hit.ref);
			TrafficDraw::Say(TrafficDraw::At(at.x, at.y, at.z + 170), "%08X v %.1f plan %.1f %s %08X %s %s stuck %.1f%s", vehicleID, signedSpeed, plan.speed,
				Lanes::Name(plan.wait), plan.blocker, Lanes::Name(plan.mode), RecoveryName(plan.recovery), plan.stuck, plan.ask ? " asking" : "");
		}
		e->located = located;
		e->station = station;
		outcome.wait = plan.wait;
		outcome.recovery = command.turn == Lanes::Turn::Failed ? Lanes::Recovery::GiveUp : plan.recovery;
		outcome.turned = command.turn == Lanes::Turn::Turned;
		outcome.blocker = Stopping(plan.wait) ? plan.blocker : 0;
		if (!outcome.blocker && hit.person && std::fabs(speed) < kStill) outcome.blocker = hit.person;
		outcome.person = hit.person;
		outcome.waiting = givingWay != 0;
		outcome.givingWay = givingWay;
		outcome.located = located;
		outcome.queueFront = plan.wait != Lanes::Wait::Leader;
		outcome.along = station.along;
		outcome.ask = plan.ask;
		outcome.askOn = plan.askOn;
		outcome.askGap = plan.askGap;
		outcome.askTo = plan.askTo;
		outcome.blocked = plan.speed > kMoving && std::fabs(speed) < kStill && plan.wait != Lanes::Wait::Oncoming && plan.wait != Lanes::Wait::Exit
			&& plan.wait != Lanes::Wait::Merge && plan.wait != Lanes::Wait::Arrived && plan.wait != Lanes::Wait::Person;
		e->outcome = outcome;
		if constexpr (BuildMode::Developer) {
			const bool surrendered = outcome.recovery == Lanes::Recovery::TurnBack || outcome.recovery == Lanes::Recovery::GiveUp;
			if (surrendered && outcome.recovery != e->loggedRecovery) {
				const Lanes::RideState* rs = nullptr;
				for (const auto& state : s_state.rides)
					if (state.seen && state.id == vehicleID) rs = &state;
				const Lanes::RideState::Surrender why = rs ? rs->surrendered : Lanes::RideState::Surrender{};
				Log("lanes: %08X on %s %s at %.0f, may turn %u, surrenders %u, reverses %u of %u tries%s, against a static %u, road %s, turn %s, "
					"swept %.0f %08X at %.0f/%.0f/%.0f",
					vehicleID, PatrolRoads::RoadName(lane.road), RecoveryName(outcome.recovery), Lanes::Own(road, lane.direction, station.along),
					unsigned(why.mayTurn), rs ? rs->surrenders : 0, why.reverses, why.reverseTries, why.pinned ? ", pinned" : "",
					unsigned(why.againstStatic), why.roadShut || plan.shut ? "shut" : "open",
					command.turn == Lanes::Turn::Failed ? "failed" : "none", hit.swept < Lanes::kFar ? hit.swept : -1.0f, hit.ref, hit.point.x,
					hit.point.y, hit.point.z);
			}
			e->loggedRecovery = outcome.recovery;
		}
		if constexpr (BuildMode::Logging) {
			e->telemetry -= dt;
			bool changed = plan.wait != e->loggedWait;
			if (e->telemetry <= 0 || (changed && e->telemetry <= .9f)) {
				e->telemetry = 1.0f;
				e->loggedWait = plan.wait;
				Log("lanes: %08X on %s way %u at %.0f of %.0f, %.0f across%s, v %.1f plan %.1f stop %.0f, %s %08X section %u%s%s%s%s, mode %s, recovery %s "
					"stuck %.1f frustration %.2f, swept %.0f %08X%s, steer %.2f throttle %.2f brake %.2f reverse %.2f pace %.1f (%s)%s yaw %.2f half %.1f body %.0f",
					vehicleID, PatrolRoads::RoadName(lane.road), lane.direction, Lanes::Own(road, lane.direction, station.along), road.length,
					station.across, located ? "" : " lost", signedSpeed, plan.speed, plan.stop < Lanes::kFar ? plan.stop : -1.0f,
					Lanes::Name(plan.wait), plan.blocker, plan.section, plan.borrowing ? " borrowing" : "", plan.reverse ? " backing" : "",
					plan.shut ? " shut" : "", plan.ask ? " asking" : "", Lanes::Name(plan.mode), RecoveryName(plan.recovery), plan.stuck, plan.frustration,
					hit.swept < Lanes::kFar ? hit.swept : -1.0f, hit.ref, hit.person ? " person" : "",
					out.steer, out.throttle, out.brake, out.reverse, out.pace, command.reason, givingWay ? ", giving way" : "",
					std::remainder(heading - OwnHeading(station, lane.direction), 2 * kPi), vehicle.halfWidth, e->bodyHalfWidth);
			}
		}
	}

	const Outcome* Last(uint32_t vehicle)
	{
		const Entry* e = Lookup(vehicle);
		return e ? &e->outcome : nullptr;
	}

	void Reset()
	{
		Lanes::Reset(s_state);
		s_narrows = {};
		s_rides.clear();
		s_points.clear();
		s_plans.clear();
		s_logged.clear();
		s_boxes.clear();
		s_view.clear();
		for (auto& f : s_foreign) f = {};
		s_frame = 0;
		for (Entry& e : s_entries) e = {};
		MineHazards::Release(MineHazards::kPilot);
		LaneBlockers::Reset();
		LaneRounds::Reset();
	}

	bool Located(uint32_t ref)
	{
		for (const auto& ride : s_rides)
			if (ref && ride.id == ref) return ride.located;
		return false;
	}

	bool Standing(uint32_t ref)
	{
		const Lanes::Ride* ride = nullptr;
		for (const auto& r : s_rides)
			if (ref && r.id == ref) ride = &r;
		if (!ride) return false;
		for (const auto& state : s_state.rides)
			if (state.seen && state.id == ref) return (ride->controlled ? state.stuck : state.parked) >= kStandingAfter;
		return false;
	}

	void Forget(uint32_t vehicle)
	{
		for (auto& state : s_state.rides)
			if (state.seen && state.id == vehicle) state = {};
		for (auto it = s_plans.begin(); it != s_plans.end();)
			if (it->id == vehicle) it = s_plans.erase(it);
			else ++it;
		if (Entry* e = Lookup(vehicle)) *e = {};
	}

	bool HeldAgainst(uint32_t road, float from, float to, uint8_t direction)
	{
		for (const auto& sec : s_state.sections)
			if (sec.road == road && sec.held < 2 && sec.held != direction && sec.begin < to && sec.end > from) return true;
		return false;
	}

	bool Occupied(uint32_t road, float from, float to)
	{
		for (const auto& ride : s_rides)
			if (ride.road == road && ride.located && ride.along >= from && ride.along <= to) return true;
		return false;
	}
}

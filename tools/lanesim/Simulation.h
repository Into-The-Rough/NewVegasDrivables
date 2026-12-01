#pragma once
#include "DriverModel.h"
#include "Access.h"
#include "Baseline.h"
#include "Fleet.h"
#include "Occupancy.h"
#include "Scenario.h"
#include "StaticGrid.h"
#include "Sweep.h"
#include "Trace.h"
#include "World.h"
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <unordered_map>

//the closed loop: true poses located onto their roads, one Lanes::Step for the world, Drive per ride with the engine's
//sweep, the bodies moved by their commands
namespace Sim {
	constexpr float kTrackBend = .15f; //radians over the bend chord past which tracking is counted as through a bend
	constexpr float kRelaidJump = 20.0f, kRelaidWindow = 3.0f; //a line moving this far at the body in a frame was laid again, and the seconds after count as relaid
	constexpr float kStillSpeed = .3f;
	constexpr float kStillLatch = 1.0f; //s still before a ride's first stop is recorded
	constexpr float kLocateWindow = 600.0f; //as drivables/LaneRuntime.cpp
	constexpr float kFindReach = 1500.0f;
	constexpr float kLearnAfter = 2.0f; //s held by one swept static before the engine learns it
	constexpr float kLearnedBox = 100.0f; //half size learned at a hit point when the static is too large to box
	constexpr float kLargestBox = 1600.0f;
	constexpr float kWrongLeg = 600.0f; //located along this far from the true along is the wrong leg
	constexpr float kSpawnRoom = 1200.0f; //as drivables/PatrolRoads.cpp
	constexpr float kTripRoom = 4000.0f;
	constexpr float kRespawnDelay = 2.0f;
	constexpr float kSoakEnd = 150.0f; //own along a soak ride respawns at
	constexpr float kStuckBlocker = 5.0f;

	//Ride.yaw once the core has it, nothing before
	template<class R>
	auto SetYaw(R& r, float yaw, int) -> decltype(r.yaw = yaw, void())
	{
		r.yaw = yaw;
	}
	template<class R>
	void SetYaw(R&, float, long)
	{
	}

	struct Setup {
		std::string roadsDir, staticsDir, tracePath, metricsPath, set = "default";
		std::vector<std::string> roads; //overrides the scenario's
		float hz = 60, trafficHalfWidth = -1;
		uint32_t seed = 0, debug = 0;
	};

	class Simulation {
	public:
		World world;
		Scenario sc;
		Setup setup;
		std::vector<Car> cars;
		Lanes::State state;
		std::vector<Lanes::Plan> plans;
		Totals totals;
		Trace trace;
		float time = 0, dt = 1.0f / 60;
		std::string error;

		bool Init()
		{
			Lanes::gDebugRide = setup.debug;
			dt = 1.0f / setup.hz;
			std::vector<std::string> names = setup.roads.empty() ? sc.roads : setup.roads;
			if (names.empty()) {
				error = "no roads";
				return false;
			}
			//a soak judges each road by the widest class its access admits, as the engine does, a scenario with its own rides
			//by their widest, and a width given overrides both
			float w = setup.trafficHalfWidth;
			if (w <= 0) w = sc.trafficHalfWidth;
			if (w <= 0 && sc.soakMax <= 0)
				for (const VehicleSpec& v : sc.vehicles) w = std::max(w, v.cls->halfWidth);
			LoadAccess(setup.roadsDir + "/../access.ini", access);
			const std::string set = setup.roadsDir.substr(setup.roadsDir.find_last_of("/\\") + 1);
			world.roads.resize(names.size());
			for (size_t r = 0; r < names.size(); ++r) {
				policies.push_back(PolicyOf(access, set + "/" + names[r]));
				const float wr = w > 0 ? w : sc.soakMax > 0 ? TrafficHalfWidth(policies.back())
															: kDefaultTrafficHalfWidth;
				if (const char* why = LoadRoad(setup.roadsDir + "/" + names[r] + ".txt", wr, world.roads[r])) {
					error = names[r] + ": " + why;
					return false;
				}
				world.names.push_back(names[r]);
			}
			Lanes::Links(world.roads.data(), uint32_t(world.roads.size()), world.links);
			for (const Lanes::Link& l : world.links) {
				char note[200];
				std::snprintf(note, sizeof note, "%s %.0f to %.0f shares %s %.0f to %.0f%s", world.names[l.secondary].c_str(), l.begin, l.end,
					world.names[l.primary].c_str(), l.along.front(), l.along.back(), l.reversed ? " reversed" : "");
				trace.Event(0, "link", l.primary, l.secondary, note);
			}
			totals.staticsFile = sc.statics;
			if (sc.statics)
				for (const std::string& name : names) {
					int n = LoadStatics(setup.staticsDir + "/" + name + ".json", world, sc.obnd ? StaticsModel::Obnd : StaticsModel::Slice);
					if (n < 0) totals.staticsFile = false;
				}
			totals.staticsLoaded = uint32_t(world.statics.size());
			rng.seed(sc.seed * 7919u + setup.seed);
			roadBlockers.resize(world.roads.size());
			{
				std::vector<Lanes::Footprint> prints;
				for (const Static& s : world.statics) prints.push_back(s.print);
				for (size_t r = 0; r < world.roads.size(); ++r) {
					Lanes::Project(world.roads[r], prints.data(), uint32_t(prints.size()), roadBlockers[r]);
					totals.blockers += uint32_t(roadBlockers[r].size());
				}
				std::set<uint32_t> onRoad;
				for (const auto& list : roadBlockers)
					for (const Lanes::Blocker& b : list) onRoad.insert(b.ref);
				totals.staticsOnRoad = uint32_t(onRoad.size());
			}
			if (!PlaceProps()) return false;
			grid.Build(world.statics);
			world.streaming = sc.streaming;
			if (!PlaceVehicles()) return false;
			UpdatePlayer();
			Reveal(world, true);
			trace.Begin(world);
			trace.Blockers(0, world);
			for (const Lanes::Road& road : world.roads) baselines.push_back(std::make_unique<Baselines>(road));
			return true;
		}

		void Run()
		{
			const uint32_t frames = uint32_t(sc.duration / dt + .5f);
			const uint32_t every = std::max(1u, uint32_t(setup.hz / kTraceHz + .5f));
			for (uint32_t frame = 0; frame < frames; ++frame) {
				Tick(frame % every == 0);
				time += dt;
			}
			for (Car& c : cars)
				if (c.active) Finish(c, "running");
		}

		bool Write()
		{
			std::string roads;
			for (const std::string& n : world.names) roads += (roads.empty() ? "" : "+") + n;
			char meta[768];
			std::snprintf(meta, sizeof meta,
				"{\"name\":\"%s\",\"title\":\"%s\",\"road\":\"%s\",\"set\":\"%s\",\"hz\":%.0f,\"duration\":%.0f,\"trafficHalfWidth\":%.1f,\"streaming\":%d,"
				"\"sweep\":\"%s\",\"statics\":\"%s\",\"links\":%u}",
				sc.name.c_str(), sc.title.c_str(), roads.c_str(), setup.set.c_str(), setup.hz, sc.duration, world.roads[0].trafficHalfWidth,
				world.streaming ? 1 : 0, sc.straightSweep ? "straight" : sc.routed ? "routed"
																				   : "lane",
				!sc.statics ? "none" : sc.obnd ? "obnd"
											   : "slice",
				unsigned(world.links.size()));
			if (!setup.tracePath.empty() && !trace.Write(setup.tracePath, meta, cars)) return false;
			if (setup.metricsPath.empty()) return true;
			FILE* f = std::fopen(setup.metricsPath.c_str(), "wb");
			if (!f) return false;
			WriteMetrics(f, meta);
			std::fclose(f);
			return true;
		}

	private:
		struct Respawn {
			float at = 0;
			uint32_t road = 0;
		};

		std::mt19937 rng;
		StaticGrid grid;
		std::vector<std::unique_ptr<Baselines>> baselines;
		std::map<std::string, Anchor> anchors;
		std::vector<std::vector<Lanes::Blocker>> roadBlockers;
		std::set<std::pair<uint32_t, uint32_t>> touching, touchingStatic, brushing, brushingStatic;
		Access access;
		std::vector<Policy> policies;
		std::unordered_map<uint32_t, std::pair<uint8_t, uint32_t>> grants;
		std::set<uint32_t> conflicted;
		std::set<std::vector<uint32_t>> mutualPairs;
		std::vector<Respawn> respawns;
		uint32_t nextId = 1;
		float awayStart = -1;
		float lastPlayerX = 0, lastPlayerY = 0;

		float Uniform(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }

		int32_t RoadNamed(const std::string& name) const
		{
			if (name.empty()) return 0;
			for (size_t r = 0; r < world.names.size(); ++r)
				if (world.names[r] == name) return int32_t(r);
			return -1;
		}

		const Lanes::Link* LinkBetween(uint32_t a, uint32_t b) const
		{
			for (const Lanes::Link& l : world.links)
				if ((l.primary == a && l.secondary == b) || (l.primary == b && l.secondary == a)) return &l;
			return nullptr;
		}

		//a stretch two linked roads share, in the primary road's along: a one wide span inside it, or a plain place in it
		Anchor SharedAnchor(const Json& spec)
		{
			Anchor a;
			int32_t ra = RoadNamed(spec.Str("roadA", "")), rb = RoadNamed(spec.Str("roadB", ""));
			if (ra < 0 || rb < 0) return a;
			const Lanes::Link* link = LinkBetween(uint32_t(ra), uint32_t(rb));
			if (!link) return a;
			const Lanes::Road& primary = world.roads[link->primary];
			float lo = std::min(link->along.front(), link->along.back()) + kRoadEndRoom * .5f;
			float hi = std::max(link->along.front(), link->along.back()) - kRoadEndRoom * .5f;
			const auto& blockers = roadBlockers[link->primary];
			auto clear = [&](float b, float e) {
				for (const Lanes::Blocker& x : blockers)
					if (x.end > b - kClearOfBlockers && x.begin < e + kClearOfBlockers) return false;
				return true;
			};
			a.road = link->primary;
			if (spec.Str("kind", "") == "shared-narrow") {
				int best = -1, bestScore = -1;
				for (size_t k = 0; k < primary.narrow.size(); ++k) {
					const Lanes::Span& n = primary.narrow[k];
					if (n.begin < lo || n.end > hi) continue;
					int score = (Kinks(primary, n.begin - kKinkMargin, n.end + kKinkMargin) ? 0 : 2) + (clear(n.begin, n.end) ? 1 : 0);
					if (score > bestScore) {
						bestScore = score;
						best = int(k);
					}
				}
				if (best < 0) return a;
				a.begin = primary.narrow[best].begin;
				a.end = primary.narrow[best].end;
				a.ok = true;
				return a;
			}
			float middle = (lo + hi) * .5f, bestDistance = 1.0e9f;
			int bestScore = -1;
			for (float s = lo; s + kWideWindow < hi; s += 100) {
				bool narrow = false;
				for (const Lanes::Span& n : primary.narrow) narrow = narrow || (n.end > s - 1500 && n.begin < s + kWideWindow + 1500);
				int score = (narrow ? 0 : 4) + (clear(s, s + kWideWindow) ? 2 : 0) + (Kinks(primary, s - 1500, s + kWideWindow + 1500) ? 0 : 1);
				float d = std::fabs(s - middle);
				if (score < bestScore || (score == bestScore && d >= bestDistance)) continue;
				bestScore = score;
				bestDistance = d;
				a.begin = a.end = s + kWideWindow * .5f;
				a.ok = true;
			}
			return a;
		}

		bool AnchorOf(const std::string& name, Anchor& out)
		{
			auto found = anchors.find(name);
			if (found != anchors.end()) {
				out = found->second;
				return out.ok;
			}
			auto spec = sc.anchors.find(name);
			if (spec == sc.anchors.end()) {
				error = "unknown anchor " + name;
				return false;
			}
			std::string kind = spec->second.Str("kind", "");
			if (kind == "shared" || kind == "shared-narrow") out = SharedAnchor(spec->second);
			else {
				int32_t r = RoadNamed(spec->second.Str("road", ""));
				if (r < 0) {
					error = "anchor " + name + " names an unknown road";
					return false;
				}
				out = ResolveAnchor(world.roads[r], spec->second, roadBlockers[r]);
				out.road = uint32_t(r);
			}
			anchors[name] = out;
			if (!out.ok) error = "anchor " + name + " not found on these roads";
			return out.ok;
		}

		//an anchor's along range carried onto another road over their link
		bool AnchorOn(const Anchor& a, uint32_t road, float& lo, float& hi)
		{
			float b, e;
			if (!CarryAlong(world, a.road, road, a.begin, b) || !CarryAlong(world, a.road, road, a.end, e)) return false;
			lo = std::min(b, e);
			hi = std::max(b, e);
			return true;
		}

		bool PlaceProps()
		{
			uint32_t k = 0;
			for (const PropSpec& p : sc.props) {
				Anchor a;
				if (!AnchorOf(p.anchor, a)) return false;
				int32_t r = p.road.empty() ? int32_t(a.road) : RoadNamed(p.road);
				float lo, hi;
				if (r < 0 || !AnchorOn(a, uint32_t(r), lo, hi)) {
					error = "prop road not reachable from its anchor";
					return false;
				}
				const Lanes::Road& road = world.roads[r];
				float along = std::clamp(lo + p.at, 0.0f, road.length);
				Lanes::Station st = Lanes::At(road, along);
				float across = p.lane >= 0 ? Lanes::Lane(road, along, uint8_t(p.lane), kClasses[0].halfWidth) : p.across;
				Lanes::Point at = Lanes::Place(road, along, across);
				Static s;
				Lanes::Footprint& f = s.print;
				f.x = at.x;
				f.y = at.y;
				f.yaw = st.heading + kPi * .5f + p.yaw;
				if (p.kind == "car") {
					f.z = st.centre.z + 50;
					f.minX = -277;
					f.maxX = 277;
					f.minY = -102;
					f.maxY = 106;
					f.minZ = -58;
					f.maxZ = 48;
				} else {
					f.z = st.centre.z;
					f.minX = -p.halfX;
					f.maxX = p.halfX;
					f.minY = -p.halfY;
					f.maxY = p.halfY;
					f.minZ = 0;
					f.maxZ = 150;
				}
				f.ref = 0xF00000 + ++k;
				s.box = BoxOf(f);
				s.shape = HullOf(s.box);
				s.edid = p.hidden ? "hidden " + p.kind : "prop " + p.kind;
				s.key = "prop#" + std::to_string(k);
				s.hidden = p.hidden;
				s.synthetic = true;
				world.statics.push_back(s);
			}
			return true;
		}

		void InitCar(Car& c, const VehicleClass* cls, uint32_t road, uint8_t direction, float own, float cruise, float accel, float climb = -1)
		{
			c.cls = cls;
			c.road = road;
			c.direction = direction;
			c.body = Body{};
			c.body.cls = cls;
			c.body.accel = accel > 0 ? accel : cls->accel;
			c.body.brake = cls->brake;
			c.body.climb = climb >= 0 ? climb : cls->climb;
			Lanes::Ride& r = c.ride;
			r = Lanes::Ride{};
			r.id = c.id;
			r.road = road;
			r.direction = direction;
			r.halfWidth = cls->halfWidth;
			r.front = cls->front;
			r.rear = cls->rear;
			r.accel = c.body.accel;
			r.braking = cls->brake;
			r.turnRadius = cls->wheelbase / std::tan(SteerLock(*cls));
			r.wheelbase = cls->wheelbase;
			r.lateralAccel = cls->lateralG * kGravity;
			r.cruise = cruise > 0 ? cruise : cls->cruise;
			r.livingMount = cls->livingMount;
			r.mayTurn = AdmitsWay(policies[road], *cls, uint8_t(1 - direction)) && !(policies[road].opposingClear & Drivables::RouteAccess::ClassOf(cls->name));
			c.m = RideMetrics{};
			c.m.id = c.id;
			c.m.cls = cls->name;
			c.m.direction = direction;
			c.m.startOwn = own;
			c.goalOwn = world.roads[road].length;
		}

		void Pose(Car& c, float own, float across, bool hasAcross)
		{
			const Lanes::Road& road = world.roads[c.road];
			float along = Lanes::Forward(road, c.direction, std::clamp(own, 0.0f, road.length));
			Lanes::Station st = Lanes::At(road, along);
			float lane = hasAcross ? across : Lanes::Lane(road, along, c.direction, c.cls->halfWidth);
			Lanes::Point p = Lanes::Place(road, along, lane);
			c.body.x = p.x;
			c.body.y = p.y;
			c.body.z = st.centre.z;
			c.body.heading = std::remainder(st.heading + (c.direction ? kPi : 0.0f), 2 * kPi);
			c.ride.along = along;
			c.ride.across = lane;
			c.station = st;
			c.station.across = lane;
		}

		bool PlaceVehicles()
		{
			for (const VehicleSpec& v : sc.vehicles) {
				Car c;
				c.id = v.id;
				nextId = std::max(nextId, v.id + 1);
				Anchor a;
				a.ok = true;
				if (!v.anchor.empty() && !AnchorOf(v.anchor, a)) return false;
				int32_t r = v.road.empty() ? int32_t(a.road) : RoadNamed(v.road);
				if (r < 0) {
					error = "vehicle names an unknown road";
					return false;
				}
				uint8_t d = 0;
				if (v.direction == "1") d = 1;
				else if (v.direction == "climb") d = uint8_t(std::max(0, a.direction));
				else if (v.direction == "descend") d = uint8_t(1 - std::max(0, a.direction));
				const float length = world.roads[r].length;
				float lo = 0, hi = 0;
				if (!v.anchor.empty() && !AnchorOn(a, uint32_t(r), lo, hi)) {
					error = "vehicle road not linked to its anchor's";
					return false;
				}
				float entry = d ? length - hi : lo, exit = d ? length - lo : hi;
				if (v.anchor.empty()) entry = exit = 0;
				float own = (v.from == "exit" ? exit : entry) + v.at;
				InitCar(c, v.cls, uint32_t(r), d, own, v.cruise, v.accel, v.climb);
				if (v.hasGoal) c.goalOwn = std::min(length, exit + v.goal);
				Pose(c, own, v.across, v.hasAcross);
				c.ride.controlled = v.controlled;
				c.stalled = v.stalled;
				c.kinematicSpeed = v.controlled ? 0.0f : v.speed;
				c.body.v = v.speed;
				c.delay = v.delay;
				cars.push_back(c);
			}
			if (sc.soakMax > 0)
				for (uint32_t r = 0; r < world.roads.size(); ++r) {
					int count = std::uniform_int_distribution<int>(sc.soakMin, sc.soakMax)(rng);
					for (int k = 0; k < count; ++k)
						for (int attempt = 0; attempt < 60; ++attempt)
							if (SpawnSoak(r, Uniform(kSoakEnd, world.roads[r].length - kTripRoom), uint8_t(rng() & 1))) break;
				}
			return true;
		}

		//the fleet mix among the classes the road admits that way: half cars, a fifth trucks, motorcycles and horses the rest
		//alike, null when none rides that way
		const VehicleClass* RandomClass(uint32_t road, uint8_t direction)
		{
			constexpr float weights[] = {.5f, .2f, .15f, .15f};
			float total = 0;
			for (uint32_t k = 0; k < 4; ++k) total += AdmitsWay(policies[road], kClasses[k], direction) ? weights[k] : 0.0f;
			if (total <= 0) return nullptr;
			float roll = Uniform(0, total);
			for (uint32_t k = 0; k < 4; ++k) {
				if (!AdmitsWay(policies[road], kClasses[k], direction)) continue;
				roll -= weights[k];
				if (roll < 0) return &kClasses[k];
			}
			return &kClasses[0];
		}

		//as the engine's PatrolRoads::Candidates: trip room ahead, no baked one wide span, no stretch held the other way,
		//kSpawnRoom clear of every ride on the road either way (aliases included) and of every ride on the ground
		bool SpawnSoak(uint32_t road, float own, uint8_t direction)
		{
			uint32_t live = 0;
			for (const Car& o : cars) live += !o.done ? 1 : 0;
			const Lanes::Road& lanes = world.roads[road];
			if (live >= Lanes::kMaxRides || own < kSoakEnd || own + kTripRoom >= lanes.length) return false;
			const VehicleClass* cls = RandomClass(road, direction);
			if (!cls) return false;
			//a class that waits for the road to be clear of its kind the other way: as PatrolRoads::Candidates will
			if (policies[road].opposingClear & Drivables::RouteAccess::ClassOf(cls->name))
				for (const Car& o : cars)
					if (!o.done && o.road == road && o.direction != direction && (policies[road].opposingClear & Drivables::RouteAccess::ClassOf(o.cls->name))) return false;
			Car c;
			c.id = nextId;
			InitCar(c, cls, road, direction, own, -1, -1);
			Pose(c, own, 0, false);
			float a = Lanes::Forward(lanes, direction, own - c.cls->rear), b = Lanes::Forward(lanes, direction, own + c.cls->front);
			float lo = std::min(a, b), hi = std::max(a, b);
			for (const Lanes::Span& n : lanes.narrow)
				if (n.begin < hi && n.end > lo) return false;
			for (const Lanes::Section& sec : state.sections)
				if (sec.road == road && sec.held == 1 - direction && sec.begin < hi && sec.end > lo) return false;
			std::vector<Occupant> occupants;
			for (const Car& o : cars)
				if (!o.done) Occupants(world, o, occupants);
			for (const Occupant& o : occupants)
				if (o.road == road && o.lo < hi + kSpawnRoom && o.hi > lo - kSpawnRoom) return false;
			for (const Car& o : cars)
				if (!o.done && std::hypot(o.body.x - c.body.x, o.body.y - c.body.y) < kSpawnRoom) return false;
			Box shape = c.Shape();
			bool blocked = false;
			grid.Query(shape.cx, shape.cy, shape.radius + 50, [&](uint32_t k) {
				const Static& s = world.statics[k];
				if (HeightHit(s.box, c.body.z) && Overlap(shape, s.box)) blocked = true;
			});
			if (blocked) return false;
			++nextId;
			c.delay = time;
			cars.push_back(c);
			return true;
		}

		void UpdatePlayer()
		{
			if (!world.streaming) return;
			float x = lastPlayerX, y = lastPlayerY;
			if (sc.follow) {
				for (const Car& c : cars)
					if (c.id == sc.follow && (c.active || !c.done)) {
						x = c.body.x;
						y = c.body.y;
					}
			} else if (!sc.playerAnchor.empty()) {
				Anchor a;
				if (AnchorOf(sc.playerAnchor, a)) {
					const Lanes::Road& road = world.roads[a.road];
					Lanes::Point p = Lanes::Place(road, std::clamp(a.begin + sc.playerAt, 0.0f, road.length), 0);
					x = p.x;
					y = p.y;
				}
			}
			lastPlayerX = x;
			lastPlayerY = y;
			bool away = awayStart >= 0 && time - awayStart < sc.awaySeconds;
			world.playerX = x + (away ? sc.awayShift : 0.0f);
			world.playerY = y;
		}

		void Activate()
		{
			for (Car& c : cars) {
				if (c.active || c.done || time + dt * .5f < c.delay) continue;
				c.active = true;
				c.m.startTime = time;
				++totals.spawned;
			}
			if (sc.soakMax <= 0) return;
			for (size_t k = 0; k < respawns.size();) {
				if (respawns[k].at > time) {
					++k;
					continue;
				}
				uint32_t r = respawns[k].road;
				bool spawned = false;
				for (int attempt = 0; attempt < 30 && !spawned; ++attempt)
					spawned = SpawnSoak(r, Uniform(kSoakEnd, world.roads[r].length - kTripRoom), uint8_t(rng() & 1));
				if (spawned) {
					respawns.erase(respawns.begin() + k);
					cars.back().active = true;
					cars.back().m.startTime = time;
					++totals.spawned;
				} else {
					respawns[k].at = time + 1;
					++k;
				}
			}
		}

		void Finish(Car& c, const char* outcome)
		{
			c.active = false;
			c.done = true;
			c.m.endTime = time;
			c.m.outcome = outcome;
			float travelled = c.m.maxOwn - c.m.startOwn;
			if ((c.m.outcome == "arrived" || c.m.outcome == "goal") && travelled > 0)
				c.m.baseline = baselines[c.road]->Time(c.cls, c.direction, c.ride.cruise, c.body.accel, c.m.startOwn, c.m.maxOwn);
			if (sc.soakMax > 0 && c.m.outcome != "running") respawns.push_back({time + kRespawnDelay, c.road});
		}

		//as the engine places a bound ride: near its last place, else anywhere on its road facing its way
		void Locate(Car& c)
		{
			Lanes::Ride& r = c.ride;
			Lanes::Station& st = c.station;
			if (c.suspended) {
				r.located = false;
				r.speed = 0;
				return;
			}
			const Lanes::Road& road = world.roads[c.road];
			Lanes::Point at{c.body.x, c.body.y, c.body.z};
			uint8_t d = 0;
			Lanes::Station s;
			bool found = c.seen && Lanes::Locate(road, at, r.along, kLocateWindow, s);
			if (!found) {
				found = Lanes::Find(road, at, c.body.heading, kFindReach, s, d);
				if (found && !c.seen && d != c.direction) trace.Event(time, "find-direction", c.id, d, "Find picked the other direction, kept the scenario's");
			}
			c.seen = c.seen || found;
			r.located = found;
			if (!found) {
				++c.m.locateFails;
				st = Lanes::At(road, r.along);
				st.across = (at.x - st.centre.x) * std::cos(st.heading) - (at.y - st.centre.y) * std::sin(st.heading);
				return;
			}
			st = s;
			r.along = st.along;
			r.across = st.across;
			c.body.z = st.centre.z;
			float way = st.heading + (c.direction ? kPi : 0.0f);
			r.speed = c.body.v * std::cos(c.body.heading - way);
			SetYaw(r, std::remainder(c.body.heading - way, 2 * kPi), 0);
			r.onRoad = st.across <= st.right && st.across >= -st.left;
		}

		void Tick(bool sample)
		{
			UpdatePlayer();
			if (world.streaming && Reveal(world)) trace.Blockers(time, world);
			Activate();
			std::vector<Lanes::Ride> rides;
			std::vector<size_t> index;
			for (size_t k = 0; k < cars.size(); ++k) {
				Car& c = cars[k];
				if (!c.active) continue;
				bool was = c.suspended;
				c.suspended = world.streaming && !CellLoaded(world, c.body.x, c.body.y);
				if (c.suspended && !was) {
					c.body.v = 0;
					trace.Event(time, "suspended", c.id, 0, "cell unloaded");
				} else if (!c.suspended && was) trace.Event(time, "resumed", c.id, 0, "cell loaded");
				Locate(c);
				c.parkedFor = std::fabs(c.ride.speed) < kStillSpeed ? c.parkedFor + dt : 0.0f;
				if (rides.size() < Lanes::kMaxRides) {
					rides.push_back(c.ride);
					index.push_back(k);
				}
			}
			Lanes::Input in;
			in.roads = world.roads.data();
			in.roadCount = uint32_t(world.roads.size());
			in.blockers = world.blockers.data();
			in.rides = rides.data();
			in.rideCount = uint32_t(rides.size());
			in.dt = dt;
			in.links = world.links.data();
			in.linkCount = uint32_t(world.links.size());
			auto t0 = std::chrono::steady_clock::now();
			Lanes::Step(state, in, plans);
			totals.step.Add(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
			for (size_t n = 0; n < index.size(); ++n) {
				Car& c = cars[index[n]];
				const Lanes::Plan* p = c.ride.controlled ? Lanes::Find(plans, c.id) : nullptr;
				c.hasPlan = p != nullptr;
				if (p) c.plan = *p;
			}
			Sections();
			for (size_t n = 0; n < index.size(); ++n) {
				Car& c = cars[index[n]];
				if (!c.ride.controlled) {
					MoveKinematic(c);
					continue;
				}
				if (c.suspended || !c.hasPlan) continue;
				DriveCar(c);
			}
			Collisions();
			Mutual();
			for (size_t n = 0; n < index.size(); ++n) Measure(cars[index[n]], sample);
			for (const Car& c : cars)
				if (sc.awayRide && awayStart < 0 && c.active && c.id == sc.awayRide && c.inSection) {
					awayStart = time;
					trace.Event(time, "player-away", c.id, 0, "player left while the ride was inside a section");
				}
			if (sample) {
				Separation();
				trace.Frame(time, cars, state, world.playerX, world.playerY);
			}
			for (size_t n = 0; n < index.size(); ++n) Outcome(cars[index[n]]);
		}

		void DriveCar(Car& c)
		{
			const Lanes::Road& road = world.roads[c.road];
			Lanes::Vehicle v;
			v.wheelbase = c.cls->wheelbase;
			v.steerLimit = SteerLimit(c.body.v, *c.cls);
			v.halfWidth = c.cls->halfWidth;
			v.front = c.cls->front;
			v.rear = c.cls->rear;
			v.braking = c.body.brake;
			v.accel = c.body.accel;
			Lanes::Pose pose{{c.body.x, c.body.y, c.body.z}, c.body.heading};
			SweepHit hit;
			Lanes::Command aim;
			if (sc.straightSweep) hit = StraightSweep(world, grid, cars, c);
			else {
				Lanes::DriveState aimState = c.drive;
				aim = Lanes::Drive(aimState, road, c.direction, c.plan, c.station, pose, c.body.v, v, Lanes::kFar, dt);
				hit = LaneSweep(world, grid, cars, c, aim, sc.routed);
			}

			c.swept = hit.swept;
			auto t1 = std::chrono::steady_clock::now();
			c.command = Lanes::Drive(c.drive, road, c.direction, c.plan, c.station, pose, c.body.v, v, hit.swept, dt);
			totals.drive.Add(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t1).count());
			if (c.id == setup.debug)
				std::fprintf(stderr, "%.2f id %u road %u lat0 %.0f lat1 %.0f lat3 %.0f lat8 %.0f own %.0f across %.1f v %.2f plan %.2f stop %.0f wait %s sec %u rev %d swept %.0f st %d car %d thr %.2f brk %.2f rev %.2f steer %.2f %s mode %s blk %u gap %.0f stuck %.1f\n",
					time, c.id, c.road, c.plan.lateral[0], c.plan.lateral[1], c.plan.lateral[3], c.plan.lateral[8], Lanes::Own(road, c.direction, c.ride.along), c.ride.across, c.body.v, c.plan.speed, c.plan.stop,
					Lanes::Name(c.plan.wait), c.plan.section, c.plan.reverse ? 1 : 0, hit.swept, hit.statik, hit.car, c.command.throttle, c.command.brake,
					c.command.reverse, c.command.steer, c.command.reason, Lanes::Name(c.plan.mode), c.plan.blocker, c.plan.gap < 1e8f ? c.plan.gap : -1.0f, c.plan.stuck);
			if (hit.statik >= 0 && hit.statik != c.lastHit) {
				c.detectFar = c.lastFar;
				c.detectDistance = hit.swept;
				c.detectSpeed = c.body.v;
				c.detectOff = std::fabs(c.ride.across - c.plan.lateral[0]);
			}
			c.lastFar = hit.far;
			c.heldBy = hit.statik;
			if (hit.statik >= 0) {
				c.lastHit = hit.statik;
				c.lastHitTime = time;
			}
			Learn(c, hit);
			//as the engine tells the core, met something close ahead: held still by its sweep this frame
			c.ride.blockedAhead = (hit.statik >= 0 || hit.car >= 0) && std::fabs(c.body.v) < kStillSpeed && c.command.reason
				&& !std::strcmp(c.command.reason, "swept hit");
			c.ride.blockedOn = c.ride.blockedAhead && hit.statik >= 0 ? world.statics[hit.statik].print.ref : 0;
			Lanes::Command applied = c.command;
			if (c.stalled) applied.throttle = applied.reverse = 0;
			const Body before = c.body;
			Advance(c.body, applied, Lanes::Grade(road, c.station.along) * std::cos(c.body.heading - c.station.heading), dt);
			if (Blocked(before, c)) {
				Body moved = c.body;
				c.body.heading = before.heading;
				if (Blocked(before, c)) {
					c.body = before;
					c.body.heading = moved.heading;
					if (Blocked(before, c)) c.body = before;
				}
				c.body.v = 0;
				//pressing into a static is what the engine's sweep reports as met close ahead
				c.ride.blockedAhead = true;
			}
			if (c.command.turn == Lanes::Turn::Turned) {
				//it faces the way back, the engine flips its way and its journey re-targets
				c.direction = uint8_t(1 - c.direction);
				c.ride.direction = c.direction;
				c.seen = false;
				++c.m.turns;
				trace.Event(time, "turn-back", c.id, 0, State(c).c_str());
			}
			if (c.body.v < 0) c.m.reversed += -c.body.v * dt * Lanes::kUnitsPerMetre;
		}

		//a move that newly presses the body into a static is refused, the engine's physics would stop it there
		bool Blocked(const Body& before, Car& c)
		{
			Box was = MakeBox(before.x, before.y, before.heading, c.cls->front, c.cls->rear, c.cls->halfWidth), now = c.Shape();
			int32_t blocked = -1;
			grid.Query(now.cx, now.cy, now.radius, [&](uint32_t k) {
				const Static& s = world.statics[k];
				if (blocked >= 0 || !HeightHit(s.box, c.body.z) || !Overlap(now, s.shape)) return;
				if (!Overlap(was, s.shape)) blocked = int32_t(k);
			});
			if (blocked < 0) return false;
			//a contact the physics would make is a static hit, counted once per episode, a brush deep at a crawl as one of those
			const bool brush = Penetration(now, world.statics[blocked].shape) <= Lanes::kBrush && std::fabs(c.body.v) <= Lanes::kCreep;
			if (world.statics[blocked].print.ref != (c.contact >= 0 ? world.statics[c.contact].print.ref : 0u) || time - c.contactTime > 2) {
				if (brush) ++totals.brushesStatic;
				else ++totals.collisionsStatic;
				const Static& s = world.statics[blocked];
				bool projected = false;
				for (const auto& list : world.blockers)
					for (const Lanes::Blocker& b : list) projected = projected || b.ref == s.print.ref;
				char note[400];
				bool seenBefore = c.lastHit == blocked;
				std::snprintf(note, sizeof note, "%s %06X%s%s contact%s far %d at %.0f v %.1f off %.0f | %s", s.edid.c_str(), s.print.ref,
					s.hidden ? " hidden" : s.seen ? " known"
												  : " unseen",
					projected ? " blocker" : " off-lanes", seenBefore ? " detected" : " undetected",
					int(c.detectFar), c.detectDistance, c.detectSpeed, c.detectOff, State(c).c_str());
				trace.Event(time, brush ? "brush-static" : "collision-static", c.id, uint32_t(blocked), note);
			}
			c.contact = blocked;
			c.contactTime = time;
			return true;
		}

		//a static that holds a ride still through its sweep for kLearnAfter becomes a learned blocker on the ride's road
		void Learn(Car& c, const SweepHit& hit)
		{
			bool held = hit.statik >= 0 && std::fabs(c.body.v) < kStillSpeed && c.command.reason && !std::strcmp(c.command.reason, "swept hit");
			if (held && hit.statik == c.hitStatic) c.hitFor += dt;
			else {
				c.hitStatic = held ? hit.statik : -1;
				c.hitFor = 0;
			}
			if (c.hitStatic < 0 || c.hitFor < kLearnAfter) return;
			c.hitFor = 0;
			for (const auto& known : world.learnedRefs)
				if (known.first == c.road && known.second == uint32_t(c.hitStatic)) return;
			const Static& s = world.statics[c.hitStatic];
			Lanes::Footprint print = s.print;
			bool boxed = std::max(print.maxX - print.minX, print.maxY - print.minY) <= kLargestBox;
			if (!boxed) {
				print = {};
				print.x = hit.point.x;
				print.y = hit.point.y;
				print.z = hit.point.z;
				print.minX = print.minY = print.minZ = -kLearnedBox;
				print.maxX = print.maxY = print.maxZ = kLearnedBox;
				print.ref = s.print.ref;
			}
			std::vector<Lanes::Blocker> learned;
			Lanes::Project(world.roads[c.road], &print, 1, learned);
			for (Lanes::Blocker& b : learned) {
				b.kind = Lanes::BlockerKind::Learned;
				world.learned[c.road].push_back(b);
			}
			world.learnedRefs.push_back({c.road, uint32_t(c.hitStatic)});
			Combine(world);
			char note[160];
			std::snprintf(note, sizeof note, "%s %06X on %s, %u blockers%s", s.edid.c_str(), s.print.ref, world.names[c.road].c_str(), unsigned(learned.size()),
				boxed ? "" : " at its hit point");
			trace.Event(time, "learned", c.id, uint32_t(c.hitStatic), note);
			trace.Blockers(time, world);
		}

		void MoveKinematic(Car& c)
		{
			if (c.suspended || c.kinematicSpeed == 0) return;
			float along = c.ride.along + (c.direction ? -1.0f : 1.0f) * c.kinematicSpeed * dt * Lanes::kUnitsPerMetre;
			float own = Lanes::Own(world.roads[c.road], c.direction, along);
			Pose(c, own, 0, false);
			c.body.v = c.kinematicSpeed;
		}

		void Sections()
		{
			totals.maxSections = std::max(totals.maxSections, uint32_t(state.sections.size()));
			std::vector<Occupant> occupants;
			for (const Car& c : cars)
				if (c.active) Occupants(world, c, occupants);
			std::set<uint32_t> now;
			for (const Lanes::Section& s : state.sections) {
				if (!s.baked) totals.longestUnbakedSection = std::max(totals.longestUnbakedSection, s.end - s.begin);
				bool in[2] = {};
				uint32_t who[2] = {};
				for (const Occupant& o : occupants) {
					if (o.road != s.road || o.lo >= s.end || o.hi <= s.begin) continue;
					in[o.direction] = true;
					who[o.direction] = o.id;
				}
				if (in[0] && in[1]) {
					totals.conflictSeconds += dt;
					now.insert(s.id);
					if (!conflicted.count(s.id)) {
						++totals.conflicts;
						trace.Event(time, "conflict", who[0], who[1], Describe(s, who[0], who[1]).c_str());
					}
				}
				auto prev = grants.find(s.id);
				if (s.grantee && (prev == grants.end() || prev->second.second != s.grantee)) ++totals.grants;
				if (prev != grants.end() && prev->second.second && prev->second.second != s.grantee) {
					bool entered = s.grantee == 0 && s.held == prev->second.first;
					if (!entered && CarOf(prev->second.second)) {
						++totals.grantExpiries;
						char note[96];
						std::snprintf(note, sizeof note, "section %u grant to %u lapsed", s.id, prev->second.second);
						trace.Event(time, "grant-lapsed", prev->second.second, s.grantee, note);
					}
				}
				grants[s.id] = {s.held, s.grantee};
				if (s.held == 2 && !s.grantee) Starved(s);
			}
			conflicted.swap(now);
		}

		std::string Describe(const Lanes::Section& s, uint32_t a, uint32_t b) const
		{
			char note[400];
			int n = std::snprintf(note, sizeof note, "section %u on %s %.0f-%.0f held %d grantee %u%s%s;", s.id, world.names[s.road].c_str(), s.begin, s.end,
				int(s.held), s.grantee, s.baked ? " baked" : "", s.conflict ? " core-conflict" : "");
			for (uint32_t id : {a, b}) {
				const Car* c = CarOf(id);
				if (!c || n >= int(sizeof note)) continue;
				n += std::snprintf(note + n, sizeof note - n, " %u %s road %s d%d along %.0f v %.1f %s sec %u%s%s stuck %.0f;", id, c->cls->name,
					world.names[c->road].c_str(), int(c->direction), c->ride.along, c->body.v, c->hasPlan ? Lanes::Name(c->plan.wait) : "uncontrolled",
					c->plan.section, c->plan.reverse ? " backing" : "", c->ride.located ? "" : " lost", c->plan.stuck);
			}
			return note;
		}

		void Starved(const Lanes::Section& s)
		{
			bool waiting[2] = {}, stuck = false;
			for (const Car& c : cars) {
				if (!c.active || !c.hasPlan || c.suspended || c.plan.section != s.id || c.plan.wait != Lanes::Wait::Oncoming) continue;
				waiting[c.direction] = true;
				stuck = stuck || c.plan.stuck >= kStuckBlocker;
			}
			if (!waiting[0] && !waiting[1]) return;
			if (stuck) totals.starvedStuck += dt;
			else if (waiting[0] && waiting[1]) totals.starvedBoth += dt;
			else totals.starvedOther += dt;
		}

		const Car* CarOf(uint32_t id) const
		{
			for (const Car& c : cars)
				if (c.id == id && c.active) return &c;
			return nullptr;
		}

		std::string State(const Car& c) const
		{
			char s[200];
			std::snprintf(s, sizeof s, "%u %s %s d%d own %.0f x %.0f v %.1f %s blk %u sec %u%s%s swept %.0f %s", c.id, c.cls->name, world.names[c.road].c_str(),
				int(c.direction), Lanes::Own(world.roads[c.road], c.direction, c.ride.along), c.ride.across, c.body.v,
				c.hasPlan ? Lanes::Name(c.plan.wait) : "uncontrolled", c.plan.blocker, c.plan.section, c.plan.reverse ? " backing" : "",
				c.ride.located ? "" : " lost", c.swept < Lanes::kFar ? c.swept : -1.0f, c.command.reason ? c.command.reason : "");
			return s;
		}

		void Collisions()
		{
			std::set<std::pair<uint32_t, uint32_t>> now, nowStatic, nowBrush, nowBrushStatic;
			std::vector<Box> shapes(cars.size());
			for (size_t i = 0; i < cars.size(); ++i)
				if (cars[i].active) shapes[i] = cars[i].Shape();
			for (size_t i = 0; i < cars.size(); ++i) {
				if (!cars[i].active) continue;
				for (size_t j = i + 1; j < cars.size(); ++j) {
					if (!cars[j].active) continue;
					const float depth = Penetration(shapes[i], shapes[j]);
					if (depth <= 0) continue;
					auto key = std::make_pair(cars[i].id, cars[j].id);
					//a touch no deeper than a brush with both at a crawl is what the clearances allow, deeper or faster is a collision
					if (depth <= Lanes::kBrush && std::fabs(cars[i].body.v) <= Lanes::kCreep && std::fabs(cars[j].body.v) <= Lanes::kCreep && !touching.count(key)) {
						nowBrush.insert(key);
						totals.brushSeconds += dt;
						if (!brushing.count(key)) ++totals.brushes;
						continue;
					}
					now.insert(key);
					totals.overlapSeconds += dt;
					if (!touching.count(key)) {
						++totals.collisionsVehicle;
						trace.Event(time, "collision", key.first, key.second, (State(cars[i]) + " | " + State(cars[j])).c_str());
					}
				}
				const Car& c = cars[i];
				grid.Query(shapes[i].cx, shapes[i].cy, shapes[i].radius, [&](uint32_t k) {
					const Static& s = world.statics[k];
					if (!HeightHit(s.box, c.body.z)) return;
					const float depth = Penetration(shapes[i], s.shape);
					if (depth <= 0) return;
					auto key = std::make_pair(c.id, k);
					if (depth <= Lanes::kBrush && std::fabs(c.body.v) <= Lanes::kCreep && !touchingStatic.count(key)) {
						nowBrushStatic.insert(key);
						if (!brushingStatic.count(key)) ++totals.brushesStatic;
						return;
					}
					nowStatic.insert(key);
					if (!touchingStatic.count(key)) {
						++totals.collisionsStatic;
						bool projected = false;
						for (const auto& list : world.blockers)
							for (const Lanes::Blocker& b : list) projected = projected || b.ref == s.print.ref;
						char note[300];
						std::snprintf(note, sizeof note, "%s %06X%s%s | %s", s.edid.c_str(), s.print.ref, s.hidden ? " hidden" : s.seen ? " known"
																																		: " unseen",
							projected ? " blocker" : " off-lanes", State(c).c_str());
						trace.Event(time, "collision-static", c.id, k, note);
					}
				});
			}
			touching.swap(now);
			touchingStatic.swap(nowStatic);
			brushing.swap(nowBrush);
			brushingStatic.swap(nowBrushStatic);
		}

		//rides standing still in a ring of plan blockers, each waiting on the next: a deadlock the lanes will not break alone
		void Mutual()
		{
			std::set<std::vector<uint32_t>> now;
			for (const Car& a : cars) {
				if (!a.active || !a.hasPlan || !a.plan.blocker || std::fabs(a.body.v) >= kStillSpeed) continue;
				std::vector<uint32_t> ring{a.id};
				const Car* c = &a;
				bool closed = false;
				for (int hop = 0; hop < 8; ++hop) {
					const Car* b = CarOf(c->plan.blocker);
					if (!b || !b->hasPlan || std::fabs(b->body.v) >= kStillSpeed) break;
					if (b->id == a.id) {
						closed = true;
						break;
					}
					if (std::find(ring.begin(), ring.end(), b->id) != ring.end()) break;
					ring.push_back(b->id);
					if (!b->plan.blocker) break;
					c = b;
				}
				if (!closed) continue;
				std::vector<uint32_t> key = ring;
				std::sort(key.begin(), key.end());
				if (now.count(key)) continue;
				now.insert(key);
				totals.mutualSeconds += dt;
				if (!mutualPairs.count(key)) {
					++totals.mutuals;
					std::string note;
					for (uint32_t id : ring)
						if (const Car* r = CarOf(id)) note += (note.empty() ? "" : " | ") + State(*r);
					trace.Event(time, "deadlock", ring[0], ring.size() > 1 ? ring[1] : 0, note.c_str());
				}
			}
			mutualPairs.swap(now);
		}

		//a ride held short of a stop whose body has swung over the centre line, the pursuit at the hold point turning it
		void HoldSwing(Car& c)
		{
			const Lanes::Plan& p = c.plan;
			bool holding = p.wait == Lanes::Wait::Oncoming || p.wait == Lanes::Wait::Exit || p.wait == Lanes::Wait::Closed;
			bool crossed = c.direction ? c.ride.across + c.cls->halfWidth * .5f > 0 : c.ride.across - c.cls->halfWidth * .5f < 0;
			if (holding && !p.borrowing && p.stop < 2 * c.cls->wheelbase && crossed && !c.swung) {
				c.swung = true;
				trace.Event(time, "hold-swing", c.id, p.blocker, State(c).c_str());
				++totals.holdSwings;
			}
			if (!holding) c.swung = false;
		}

		void Separation()
		{
			for (size_t i = 0; i < cars.size(); ++i) {
				if (!cars[i].active) continue;
				Box a = cars[i].Shape();
				for (size_t j = i + 1; j < cars.size(); ++j) {
					if (!cars[j].active) continue;
					Box b = cars[j].Shape();
					if (std::hypot(a.cx - b.cx, a.cy - b.cy) > a.radius + b.radius + 2000) continue;
					totals.minSeparation = std::min(totals.minSeparation, Distance(a, b));
				}
			}
		}

		Still StillIndex(const Car& c) const
		{
			const Lanes::Plan& p = c.plan;
			if (p.recovery == Lanes::Recovery::GiveUp || c.command.turn == Lanes::Turn::Failed) return StillGivenUp;
			if (p.reverse) return StillReversing;
			if (p.wait != Lanes::Wait::None) return Still(int(p.wait));
			if (time - c.contactTime < .5f) return StillContact;
			if (c.command.reason && !std::strcmp(c.command.reason, "swept hit")) return StillSwept;
			return StillNone;
		}

		void Measure(Car& c, bool sample)
		{
			RideMetrics& m = c.m;
			const Lanes::Ride& r = c.ride;
			const Lanes::Road& road = world.roads[c.road];
			m.maxOwn = std::max(m.maxOwn, Lanes::Own(road, c.direction, r.along));
			if (!r.controlled || c.suspended || !c.hasPlan) return;
			const Lanes::Plan& p = c.plan;
			m.seconds += dt;
			c.inSection = false;
			bool heldForMe = false;
			for (const Lanes::Section& s : state.sections) {
				if (s.road != c.road) continue;
				float lo = r.direction ? r.along - r.front : r.along - r.rear, hi = r.direction ? r.along + r.rear : r.along + r.front;
				if (lo < s.end && hi > s.begin) {
					c.inSection = true;
					if (s.held == c.direction) heldForMe = true;
				}
			}
			//a moving body's distance off the line it is held to, the slack every clearance assumes it keeps
			if (c.hasPlan && c.ride.located && c.ride.controlled && c.body.v > 1.0f && c.plan.recovery == Lanes::Recovery::None) {
				const float off = std::fabs(Lanes::OwnAcross(c.direction, c.ride.across) - c.plan.line);
				totals.tracking.Add(off);
				const float offPath = std::fabs(Lanes::OwnAcross(c.direction, c.ride.across) - c.plan.lateral[0] * (c.direction ? -1.0f : 1.0f));
				totals.pathOff.Add(offPath);
				totals.pathMode[(std::min)(5, int(c.plan.mode))].Add(offPath);
				//the path's foresight: when the plan's profile changes, where it says the body will be a step or three ahead is kept,
				//and judged against the body as it passes there
				const float ownNow = Lanes::Own(world.roads[c.road], c.direction, c.ride.along), sign = c.direction ? -1.0f : 1.0f;
				for (Car::Foretold& ft : c.foretold)
					if (ft.live && ownNow >= ft.ownS) {
						totals.foresight[ft.horizon].Add(std::fabs(Lanes::OwnAcross(c.direction, c.ride.across) - ft.across));
						ft.live = false;
					}
				if (c.plan.lateral[1] != c.lastLateral1) {
					c.lastLateral1 = c.plan.lateral[1];
					for (uint8_t h = 0; h < 3; ++h)
						for (Car::Foretold& ft : c.foretold)
							if (!ft.live) {
								ft = {ownNow + (h + 1) * c.plan.profileStep, c.plan.lateral[h + 1] * sign, h, true};
								break;
							}
				}
				const bool following = c.plan.mode == Lanes::Mode::Follow || c.plan.mode == Lanes::Mode::Hold;
				if (!following) totals.trackShift.Add(off);
				else if (std::fabs(Lanes::Bend(world.roads[c.road], c.ride.along)) > kTrackBend) totals.trackBend.Add(off);
				else totals.trackStraight.Add(off);
				//a line that jumps at the body between frames was laid again, the body is then measured against a line it has not had time to reach
				const int mode = (std::min)(5, int(c.plan.mode));
				if (c.hadLine && std::fabs(c.plan.line - c.lastLine) > kRelaidJump) {
					c.relaidAt = time;
					++totals.relays;
					++totals.relaysMode[mode];
				}
				(time - c.relaidAt < kRelaidWindow ? totals.trackRelaid : totals.trackSettled).Add(off);
				(c.cls->livingMount ? totals.trackHorse : c.cls->halfWidth < 45 ? totals.trackBike
																				: totals.trackCar)
					.Add(off);
				totals.trackMode[mode].Add(off);
			}
			c.lastLine = c.plan.line;
			c.hadLine = c.hasPlan;
			if (std::fabs(c.body.v) < kStillSpeed) {
				m.still[StillIndex(c)] += dt;
				m.stillRun += dt;
				m.longestStill = std::max(m.longestStill, m.stillRun);
				if (m.firstStill < 0 && m.stillRun >= kStillLatch) m.firstStill = time - m.stillRun;
				if (c.inSection) m.stillInside += dt;
			} else m.stillRun = 0;
			HoldSwing(c);
			if (p.wait != c.lastWait) ++m.flips;
			c.lastWait = p.wait;
			if (p.recovery == Lanes::Recovery::Reverse && c.lastRecovery != Lanes::Recovery::Reverse) {
				++m.reverses;
				trace.Event(time, "reverse", c.id, 0, State(c).c_str());
			}
			c.lastRecovery = p.recovery;
			bool crossed = c.direction ? r.across + r.halfWidth > 0 : r.across - r.halfWidth < 0;
			if (crossed) {
				m.exposure += dt;
				if (!p.borrowing && !heldForMe) m.exposureUnheld += dt;
			}
			if (sample && r.located) {
				float gap;
				float truth = TrueAlong(road, c.body.x, c.body.y, c.body.z, gap);
				Lanes::Station st = Lanes::At(road, truth);
				if (gap < std::max(st.left, st.right) + 100 && std::fabs(truth - r.along) > kWrongLeg) {
					if (!m.wrongLeg) {
						char note[96];
						std::snprintf(note, sizeof note, "located %.0f, true %.0f", r.along, truth);
						trace.Event(time, "wrong-leg", c.id, 0, note);
					}
					++m.wrongLeg;
				}
			}
		}

		void Outcome(Car& c)
		{
			if (!c.active || !c.ride.controlled || !c.hasPlan || c.suspended) return;
			const Lanes::Plan& p = c.plan;
			if (p.recovery == Lanes::Recovery::GiveUp || c.command.turn == Lanes::Turn::Failed) {
				char note[360];
				const char* lastStatic = c.lastHit >= 0 && time - c.lastHitTime < 5 ? world.statics[c.lastHit].edid.c_str() : "-";
				std::snprintf(note, sizeof note, "%s | stuck %.1f reverses %u lastwait %s held-by-static %s", State(c).c_str(), p.stuck, c.m.reverses,
					Lanes::Name(c.lastWait), lastStatic);
				trace.Event(time, "giveup", c.id, p.blocker, note);
				Finish(c, "gaveup");
			} else if (p.wait == Lanes::Wait::Arrived) Finish(c, "arrived");
			else if (Lanes::Own(world.roads[c.road], c.direction, c.ride.along) >= c.goalOwn) Finish(c, "goal");
		}

		void WriteMetrics(FILE* f, const char* meta)
		{
			float still[StillCount] = {}, seconds = 0, longest = 0, exposure = 0, unheld = 0, reversed = 0, ratio = 0;
			uint32_t flips = 0, reverses = 0, turns = 0, giveups = 0, completed = 0, wrong = 0, fails = 0, ratios = 0;
			for (const Car& c : cars) {
				const RideMetrics& m = c.m;
				for (int k = 0; k < StillCount; ++k) still[k] += m.still[k];
				seconds += m.seconds;
				longest = std::max(longest, m.longestStill);
				exposure += m.exposure;
				unheld += m.exposureUnheld;
				reversed += m.reversed;
				flips += m.flips;
				reverses += m.reverses;
				turns += m.turns;
				wrong += m.wrongLeg;
				fails += m.locateFails;
				if (m.outcome == "gaveup") ++giveups;
				if (m.outcome == "arrived" || m.outcome == "goal") {
					++completed;
					if (m.baseline > 0) {
						ratio += (m.endTime - m.startTime) / m.baseline;
						++ratios;
					}
				}
			}
			float stillTotal = 0, length = 0;
			uint32_t narrow = 0;
			for (int k = 0; k < StillCount; ++k) stillTotal += still[k];
			for (const Lanes::Road& r : world.roads) {
				length += r.length;
				narrow += uint32_t(r.narrow.size());
			}
			std::fprintf(f, "{\"meta\":%s,\"staticsFile\":%d,\"staticsLoaded\":%u,\"staticsOnRoad\":%u,\"blockers\":%u,\"projections\":%u,\"learned\":%u,", meta,
				totals.staticsFile ? 1 : 0, totals.staticsLoaded, totals.staticsOnRoad, totals.blockers, world.projections, unsigned(world.learnedRefs.size()));
			std::fprintf(f, "\"spawned\":%u,\"completed\":%u,\"giveups\":%u,\"reverses\":%u,\"turns\":%u,\"wrongLeg\":%u,\"locateFails\":%u,\"rideSeconds\":%.2f,", totals.spawned,
				completed, giveups, reverses, turns, wrong, fails, seconds);
			std::fprintf(f, "\"trackMean\":%.1f,\"track95\":%.1f,\"trackSamples\":%llu,", totals.tracking.Mean(), totals.tracking.Percentile(.95), (unsigned long long)totals.tracking.count);
			std::fprintf(f, "\"trackStraight\":[%.1f,%.1f,%llu],\"trackBend\":[%.1f,%.1f,%llu],\"trackShift\":[%.1f,%.1f,%llu],", totals.trackStraight.Mean(), totals.trackStraight.Percentile(.95),
				(unsigned long long)totals.trackStraight.count, totals.trackBend.Mean(), totals.trackBend.Percentile(.95), (unsigned long long)totals.trackBend.count, totals.trackShift.Mean(),
				totals.trackShift.Percentile(.95), (unsigned long long)totals.trackShift.count);
			std::fprintf(f, "\"trackRelaid\":[%.1f,%.1f,%llu],\"trackSettled\":[%.1f,%.1f,%llu],\"relays\":%u,", totals.trackRelaid.Mean(), totals.trackRelaid.Percentile(.95),
				(unsigned long long)totals.trackRelaid.count, totals.trackSettled.Mean(), totals.trackSettled.Percentile(.95), (unsigned long long)totals.trackSettled.count, totals.relays);
			{
				static const char* kModes[6] = {"follow", "nudge", "borrow", "yield", "hold", "recover"};
				std::fprintf(f, "\"trackMode\":{");
				for (int k = 0; k < 6; ++k)
					std::fprintf(f, "%s\"%s\":[%.1f,%.1f,%llu,%u]", k ? "," : "", kModes[k], totals.trackMode[k].Mean(), totals.trackMode[k].Percentile(.95), (unsigned long long)totals.trackMode[k].count, totals.relaysMode[k]);
				std::fprintf(f, "},\"pathOff\":[%.1f,%.1f],\"pathMode\":{", totals.pathOff.Mean(), totals.pathOff.Percentile(.95));
				for (int k = 0; k < 6; ++k) std::fprintf(f, "%s\"%s\":[%.1f,%.1f,%llu]", k ? "," : "", kModes[k], totals.pathMode[k].Mean(), totals.pathMode[k].Percentile(.95), (unsigned long long)totals.pathMode[k].count);
				std::fprintf(f, "},\"foresight\":[");
				for (int k = 0; k < 3; ++k) std::fprintf(f, "%s[%.1f,%.1f,%llu]", k ? "," : "", totals.foresight[k].Mean(), totals.foresight[k].Percentile(.95), (unsigned long long)totals.foresight[k].count);
				std::fprintf(f, "],");
			}
			std::fprintf(f, "\"trackHorse\":[%.1f,%.1f,%llu],\"trackBike\":[%.1f,%.1f,%llu],\"trackCar\":[%.1f,%.1f,%llu],", totals.trackHorse.Mean(), totals.trackHorse.Percentile(.95),
				(unsigned long long)totals.trackHorse.count, totals.trackBike.Mean(), totals.trackBike.Percentile(.95), (unsigned long long)totals.trackBike.count, totals.trackCar.Mean(),
				totals.trackCar.Percentile(.95), (unsigned long long)totals.trackCar.count);
			std::fprintf(f, "\"stillSeconds\":%.2f,\"stillShare\":%.4f,\"still\":{", stillTotal, seconds > 0 ? stillTotal / seconds : 0.0f);
			for (int k = 0; k < StillCount; ++k) std::fprintf(f, "%s\"%s\":%.2f", k ? "," : "", kStillNames[k], still[k]);
			std::fprintf(f, "},\"longestStill\":%.2f,\"travelRatio\":%.3f,\"travelRatios\":%u,\"flipsPerMinute\":%.3f,", longest, ratios ? ratio / ratios : 0.0f,
				ratios, seconds > 0 ? flips / (seconds / 60) : 0.0f);
			std::fprintf(f, "\"exposure\":%.2f,\"exposureUnheld\":%.2f,\"reversed\":%.0f,\"collisionsVehicle\":%u,\"collisionsStatic\":%u,\"overlapSeconds\":%.2f,",
				exposure, unheld, reversed, totals.collisionsVehicle, totals.collisionsStatic, totals.overlapSeconds);
			std::fprintf(f, "\"brushes\":%u,\"brushesStatic\":%u,\"brushSeconds\":%.2f,", totals.brushes, totals.brushesStatic, totals.brushSeconds);
			std::fprintf(f, "\"minSeparation\":%.1f,\"conflictSeconds\":%.2f,\"conflicts\":%u,\"grants\":%u,\"grantExpiries\":%u,\"longestUnbakedSection\":%.0f,",
				totals.minSeparation < 1.0e8f ? totals.minSeparation : -1.0f, totals.conflictSeconds, totals.conflicts, totals.grants, totals.grantExpiries,
				totals.longestUnbakedSection);
			std::fprintf(f, "\"starvedStuck\":%.1f,\"starvedBoth\":%.1f,\"starvedOther\":%.1f,\"stepP99\":%.1f,\"driveP99\":%.1f,", totals.starvedStuck,
				totals.starvedBoth, totals.starvedOther, totals.step.Percentile(.99), totals.drive.Percentile(.99));
			std::fprintf(f, "\"mutuals\":%u,\"mutualSeconds\":%.1f,\"holdSwings\":%u,", totals.mutuals, totals.mutualSeconds, totals.holdSwings);
			std::fprintf(f, "\"maxSections\":%u,\"stepMean\":%.2f,\"stepMax\":%.1f,\"driveMean\":%.2f,\"driveMax\":%.1f,\"narrow\":%u,\"roadLength\":%.0f,\"rides\":[",
				totals.maxSections, totals.step.Mean(), totals.step.worst, totals.drive.Mean(), totals.drive.worst, narrow, length);
			bool first = true;
			for (const Car& c : cars) {
				if (!c.active && !c.done) continue;
				if (!first) std::fputc(',', f);
				WriteRide(f, c.m);
				first = false;
			}
			std::fputs("]}\n", f);
		}
	};
}

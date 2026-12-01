#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "RideDetour.h"
#include "JourneyPair.h"
#include "Config.h"
#include "HavokBodyApi.h"
#include "FlightQuery.h"
#include "LaneSweep.h"
#include "OneBody.h"
#include "RideApi.h"
#include "MineHazards.h"
#include "RoadsideGround.h"
#include "dynamics/DetourPlan.h"
#include "dynamics/RecoveryPlacement.h"
#include "Log.h"
#include <chrono>
#include <cstdio>

namespace Drivables::RideDetour {
	//world queries a frame gives the search, a hull sweep counts as this many
	constexpr unsigned kFrameQueries = 256, kSweepQueries = 8;
	//cells a frame expands when the world's answers are all read already
	constexpr unsigned kFrameSteps = 600;
	//a wheeled ride's way round is planned for a circle this much wider than its tightest
	constexpr float kTurnSpare = 1.25f;
	//seconds held behind a standing thing before a way round is sought, past the follower's own search across the road and beyond its edge
	constexpr float kHeldAfter = RoadSectionFollow::kLeaveAfter + 3;
	//seconds stood with no frame on its road before a way back onto it is sought, under this m/s a ride stands
	constexpr float kBesideAfter = 3, kStandSpeed = .5f;
	//seconds a ride with a turning circle stands with its road running further than this from its heading before it seeks a way to come about
	constexpr float kAsternAfter = 1, kAstern = 1.5707963f;
	//searches made again from a way round before its blockage ends the road it left
	constexpr unsigned kTries = 3;
	//share of the follower's stall limit a ride meaning to move gets nowhere before it asks for another way
	constexpr float kStalledShare = .5f;
	//the ground shut ahead of a stalled ride: about a point this far past its front, this far round it, its near side at the front once the planner adds half a cell
	constexpr float kStalledAhead = 80, kStalledShut = 60;
	//seconds between searches for one ride
	constexpr float kInterval = 12;
	//a way round comes back onto the road at least this far past what holds the ride, a ride beside its road this far ahead of it
	constexpr float kGoalPast = 200, kRejoinAhead = 150;
	//road kept past the join for the follower's look-ahead
	constexpr float kJoinTail = 1000;
	//share of the road's limit ridden on the way round, the height tolerance its points carry, the longest leg between them
	constexpr float kDetourPace = .5f, kDetourTolerance = 120, kDetourLeg = 60;
	//seconds with no frame on the way round before it is given up
	constexpr float kDetourLost = 3;
	//a ride has backed to a point within this of it, seconds it is given for each kSwingBack it backs
	constexpr float kBackNear = 15, kBackSeconds = 8;
	//what a living mount and a wheel step down
	constexpr float kMountDrop = 80, kWheelDrop = 50;
	//margin kept beyond the body either side, how far its sideways room is read
	constexpr float kRoomMargin = 15, kRoomReach = 200;
	constexpr float kClearanceMargin = 5;
	//a piloted ride's way is proven clear this far either side of its line and its follower's strip keeps it that near, from a stand it has strayed that far this far on
	constexpr float kWayStray = 40, kStrayRun = 240;
	//points the navmesh under a leg is read at, more than the longest leg a search lays
	constexpr unsigned kLegPoints = 64;

	struct Ride {
		Detour detour;
		//the pair and the ray heights its search used, what a ride backing for room is watched behind with
		JourneyPair::Identity bike, rider;
		float low = 0, high = 0;
		//its wheelbase, its rear axle behind its origin and its lock in radians, what it steers backing with
		float wheelbase = 0, rear = 0, lock = 0;
		unsigned vehicle = 0;
		float wait = 0, stood = 0, astern = 0;

		//searches made again from its way round and the ground that stopped it there, shut out of each search after
		struct Shut {
			DetourPlan::Point at;
			float radius = 0;
		} shut[kTries];

		unsigned tries = 0, shuts = 0;
		//why it asked for the search running or the way round it is on, and what heads its log lines
		Want asked = Want::None;
		const char* who = "";
		//its last try found no way, the road it left is blocked. refused: its last search from its road found no way there
		bool spent = false, refused = false;
		//the way round it is on was asked by its pilot
		bool piloted = false;
	};

	struct Job {
		DetourPlan::Planner planner;
		//the stretch of the road the search reads, its stations offset by base
		RoadSectionFollow::Route section;
		JourneyPair::Identity bike, rider;
		FlightShell::Vec3 driveMin, driveMax;
		float base = 0, leave = 0, halfWidth = 35, climb = 0, low = 0, high = 0, limit = 4, micros = 0;
		//how far either side of its line its way is proven for, 0 for a body proven on its line alone
		float stray = 0;
		float wheelbase = 0, rear = 0, lock = 0;
		//the search waits on how far straight back the ride has room to roll, its way round starts there
		DetourPlan::Request request;
		DetourPlan::Point origin;
		float back = 0;
		//where the ride was when it asked, a rolling ride comes on along the line from there to origin
		DetourPlan::Point from;
		//a ridden mount standing in its lane, which the rays pass through, and the radius of its bounds
		DetourPlan::Point standing;
		float standingRadius = 0;
		//the ground ahead of a stalled ride, shut while nothing sensed names what stops it, none at radius 0
		DetourPlan::Point ahead;
		float aheadRadius = 0;
		unsigned slot = 0, vehicle = 0, queries = 0, frames = 0, leg = 0;
		Want want = Want::None;
		const char* who = "";
		//again: sought from the way round the ride is on, a way found replaces it. piloted: its legs tested with its profile as its pilot tests its paths. rolling: its way starts at origin ahead of it
		bool running = false, mount = false, begun = false, again = false, piloted = false, rolling = false;
		Config config;
	};

	static Ride s_rides[kSlots];
	static Job s_job;

	static const char* Name(Want want)
	{
		return want == Want::Held ? "held" : want == Want::Beside ? "beside its road"
			: want == Want::Astern                                ? "facing away from its road"
			: want == Want::Stalled                               ? "stalled"
																  : "none";
	}

	static void Forget(Ride& ride)
	{
		ride.tries = ride.shuts = 0;
		ride.spent = ride.refused = false;
		ride.asked = Want::None;
	}

	static Ride& Own(unsigned slot, unsigned vehicle)
	{
		Ride& ride = s_rides[slot];
		if (ride.vehicle != vehicle) {
			ride.detour.active = false;
			ride.vehicle = vehicle;
			ride.wait = ride.stood = ride.astern = 0;
			ride.piloted = false;
			Forget(ride);
		}
		return ride;
	}

	//where a point lies along the road and whether a body of this half width stands inside its strip there
	static DetourPlan::Strip Locate(const RoadSectionFollow::Route& road, float base, const RoadSectionFollow::Point& p, float radius)
	{
		using namespace RoadSectionFollow;
		DetourPlan::Strip strip;
		float best = 1.0e9f;
		for (unsigned i = 0; i + 1 < road.nodes.size(); ++i) {
			const Point a = road.nodes[i].point, b = road.nodes[i + 1].point;
			const float t = Project(p, a, b), gap = Distance(p, Lerp(a, b, t));
			const bool inside = InStrip(road, i, p, radius);
			if (inside != strip.inside ? !inside : gap >= best) continue;
			best = gap;
			strip.inside = inside;
			strip.heading = std::atan2(b.x - a.x, b.y - a.y);
			strip.along = base + road.distance[i] + t * (road.distance[i + 1] - road.distance[i]);
		}
		return strip;
	}

	static float OffRoad(const RoadSectionFollow::Route& road, const DetourPlan::Point& p)
	{
		using namespace RoadSectionFollow;
		float gap = 1.0e9f;
		for (unsigned i = 0; i + 1 < road.nodes.size(); ++i) {
			const Point a = road.nodes[i].point, b = road.nodes[i + 1].point, q{p.x, p.y, p.z};
			gap = (std::min)(gap, Distance(q, Lerp(a, b, Project(q, a, b))));
		}
		return gap;
	}

	//the planner's world: the ride's own ground probes and rays, each checked against the pair still being the same objects
	struct Probe {
		Job& job;
		TESObjectREFR* bike;
		UInt32 filter;
		bool live = true;

		bool Current()
		{
			live = live && JourneyPair::Resolve(job.bike) == bike && JourneyPair::Resolve(job.rider);
			return live;
		}

		//a ride under way is no thing to go round, the follower meets it as it rides. a piloted ride passes one somebody rides wherever it stands, its pilot moves over for it
		static bool Passing(const Job& job, UInt32 owner) { return owner && OneBody::IsHull(owner) && ((job.piloted && RideVehicleRidden(owner)) || !JourneyNavigation::Stands(owner)); }

		float Ray(const NiVector3& from, const NiVector3& to)
		{
			float fraction = 1;
			bool finished = false;
			UInt32 owner = 0;
			++job.queries;
			const bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), {from, to, filter, true, job.bike.id, job.rider.id, true},
				{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &finished, nullptr, &owner});
			if (!Current() || !finished || !std::isfinite(fraction)) return 0;
			return hit && !Passing(job, owner) ? std::clamp(fraction, 0.0f, 1.0f) : 1.0f;
		}

		DetourPlan::Ground Floor(const DetourPlan::Point& at)
		{
			GroundProbePolicy policy;
			policy.ignoreWater = true;
			NiVector3 point(at.x, at.y, at.z), normal;
			float height = 0;
			UInt32 owner = 0;
			++job.queries;
			const bool found = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(), {point, filter, bike, JourneyPair::Resolve(job.rider), &policy},
				{&height, nullptr, nullptr, &owner, nullptr, &normal});
			if (!Current() || !found || !std::isfinite(height) || !std::isfinite(normal.z)) return {};
			//the top of a ride under way is no ground, what it stands on is the level the probe was sent from
			if (Passing(job, owner)) return {true, at.z, 1.0f};
			++job.queries;
			const bool wet = RoadsideGround::Wet(point, bike->parentCell, height);
			if (!Current() || wet) return {};
			return {true, height, normal.z};
		}

		bool Open(const DetourPlan::Point& from, const DetourPlan::Point& to)
		{
			for (float lift : {job.low, job.high})
				if (Ray(NiVector3(from.x, from.y, from.z + lift), NiVector3(to.x, to.y, to.z + lift)) < 1 || !live) return false;
			return true;
		}

		DetourPlan::Room Clearance(const DetourPlan::Point& at, float heading, float reach)
		{
			DetourPlan::Room room{reach, reach};
			const float rx = std::cos(heading), ry = -std::sin(heading);
			for (float lift : {job.low, job.high})
				for (float side : {-1.0f, 1.0f}) {
					float& clear = side < 0 ? room.left : room.right;
					clear = (std::min)(clear, reach * Ray(NiVector3(at.x, at.y, at.z + lift), NiVector3(at.x + rx * side * reach, at.y + ry * side * reach, at.z + lift)));
					if (!live) return {};
				}
			return room;
		}

		DetourPlan::Strip Road(const DetourPlan::Point& at) { return Locate(job.section, job.base, {at.x, at.y, at.z}, job.halfWidth); }
	};

	//the ride's own envelope swept along one leg of the way found, false where the sweep could not be read
	static bool Sweep(Probe& probe, unsigned leg, bool& hit, DetourPlan::Point& contact, UInt32& struck)
	{
		Job& job = probe.job;
		const DetourPlan::Point a = job.planner.Path()[leg].at, b = job.planner.Path()[leg + 1].at;
		const float dx = b.x - a.x, dy = b.y - a.y, run = DetourPlan::Hypot(dx, dy);
		hit = false;
		if (job.mount) {
			if (!(run > 1)) return true;
			//the first leg starts where the ride stands, as its follower sweeps it
			const float start = leg || job.back > 0 ? a.z + OneBody::kRestClearance : probe.bike->position.z;
			JourneyNavigation::MountSweep rays;
			const bool live = JourneyNavigation::SweepMount(NiVector3(a.x, a.y, start + JourneyNavigation::kMountSweepLift), NiVector3(b.x, b.y, b.z + OneBody::kRestClearance + JourneyNavigation::kMountSweepLift), job.halfWidth, 0, probe.filter, probe.bike, job.rider.id, [](void* check, unsigned owner) { return Probe::Passing(static_cast<Probe*>(check)->job, owner); }, [](void* check) { return static_cast<Probe*>(check)->Current(); }, &probe, rays);
			job.queries += rays.rays + rays.probes;
			if (!live || !rays.complete) return false;
			hit = rays.hit;
			if (hit) {
				struck = rays.owner;
				contact = {rays.point.x, rays.point.y, rays.point.z};
			}
			return true;
		}
		job.queries += kSweepQueries;
		if (!(run > 1)) return true;
		FlightQuery::Params params;
		params.excludeRefID[0] = job.rider.id;
		params.driveSurface = true;
		params.driveMin = job.driveMin;
		params.driveMax = job.driveMax;
		params.driveMargin = kClearanceMargin;
		const float lift = (std::max)(0.0f, job.climb - (std::max)(0.0f, job.driveMin.z));
		FlightShell::CastRequest request;
		request.kind = FlightShell::kCastRouteSegment;
		request.shape = FlightShell::kShapeDriveEnvelope;
		request.startPos = {a.x, a.y, a.z + OneBody::kRestClearance + lift};
		request.endPos = {b.x, b.y, b.z + OneBody::kRestClearance + lift};
		params.driveOrigin = request.startPos;
		params.driveDirection = {dx, dy, b.z - a.z};
		float columns[3][4];
		hkMatrix3x4 pose;
		//a leg driven backing up is swept with the body facing opposite its travel, its pitch turned about with it
		const float turned = job.planner.Path()[leg + 1].reverse ? 3.14159265f : 0.0f;
		request.useLiveOrientation = !RecoveryPlacement::GroundRotation(std::atan2(dx, dy) + turned, std::atan((b.z - a.z) / run) * (turned > 0 ? -1 : 1), 0, columns);
		if (!request.useLiveOrientation)
			for (unsigned axis = 0; axis < 3; ++axis)
				for (unsigned j = 0; j < 4; ++j) pose.cr[axis][j] = columns[axis][j];
		params.rotation = request.useLiveOrientation ? nullptr : &pose;
		params.predictedAttitude = !request.useLiveOrientation;
		FlightShell::CastResult result;
		bool complete = FlightQuery::Execute(probe.bike, request, result, params);
		if (!probe.Current()) return false;
		if (complete && result.valid && (result.startOverlap || result.hasObstruction || result.trafficVeto)) {
			//padding can ask for the exact hull but cannot make an obstacle
			request.shape = FlightShell::kShapeExactLive;
			params.driveMargin = 0;
			result = {};
			complete = FlightQuery::Execute(probe.bike, request, result, params);
			if (!probe.Current()) return false;
		}
		if (!complete || !result.valid || (result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange))) return false;
		//the ride already stands where its first leg starts
		const bool overlap = result.startOverlap && leg;
		if (!overlap && !result.hasObstruction) return true;
		const UInt32 ref = overlap ? result.startRefID : result.obstructionRefID;
		const FlightShell::Vec3 point = overlap ? result.startPoint : result.obstructionPoint;
		if ((result.trafficVeto && ref == result.trafficRefID) || Probe::Passing(job, ref)) return probe.live;
		JourneyNavigation::Strike strike;
		const bool live = JourneyNavigation::Climbs(NiVector3(point.x, point.y, point.z), dx / run, dy / run, a.z + (b.z - a.z) * (overlap ? 0 : result.obstructionFraction), job.climb, probe.filter, probe.bike, [](void* check) { return static_cast<Probe*>(check)->Current(); }, &probe, strike);
		job.queries += strike.probes;
		if (!live || strike.climbed) return live;
		hit = true;
		struck = ref;
		contact = {point.x, point.y, point.z};
		return true;
	}

	//how far either side of its line the search has the body strayed by a point
	static float Strayed(const Job& job, const DetourPlan::Point& p)
	{
		const DetourPlan::Params& plan = job.request.params;
		return plan.stray * (plan.strayRun > 0 ? (std::min)(1.0f, DetourPlan::Hypot(p.x - job.request.start.x, p.y - job.request.start.y) / plan.strayRun) : 1.0f);
	}

	//a piloted ride's own test along one leg of the way found: its body's sweep and the navmesh under the leg, the nearer met. false where it could not be read
	static bool Sense(Probe& probe, unsigned leg, bool& hit, DetourPlan::Point& contact, UInt32& struck)
	{
		Job& job = probe.job;
		const DetourPlan::Point a = job.planner.Path()[leg].at, b = job.planner.Path()[leg + 1].at;
		const float dx = b.x - a.x, dy = b.y - a.y, run = DetourPlan::Hypot(dx, dy);
		hit = false;
		if (!(run > 1)) return true;
		//the first leg starts where the ride stands, as its pilot sweeps it, unless its way starts ahead of it
		const Lanes::Point from{a.x, a.y, a.z + OneBody::kRestClearance}, to{b.x, b.y, b.z + OneBody::kRestClearance};
		const bool placedStart = leg || job.back > 0 || job.rolling;
		//its line and as far either side as it may have strayed by each end of the leg, the lines no further apart than its body is wide
		const int sides = job.stray > 0 ? int(std::ceil(job.stray / (2 * job.halfWidth))) : 0;
		const float strayA = placedStart ? Strayed(job, a) : 0.0f, strayB = Strayed(job, b);
		float nearest = 0;
		for (int k = -sides; k <= sides; ++k) {
			const float share = sides ? float(k) / float(sides) : 0.0f, rx = dy / run * share, ry = -dx / run * share, ox = rx * strayB, oy = ry * strayB;
			const Lanes::Point begin{from.x + rx * strayA, from.y + ry * strayA, from.z}, end{to.x + ox, to.y + oy, to.z};
			LaneSweep::Hit sensed;
			job.queries += kSweepQueries;
			if (!LaneSweep::Cast(probe.bike, job.rider.id, job.config, job.halfWidth, nullptr, 0, placedStart ? &begin : nullptr, end, job.planner.Path()[leg + 1].reverse, sensed, true)
				|| !probe.Current() || !sensed.complete) return false;
			if (sensed.passedBy == 1)
				Log("%s %08X leg %u line %d passed %08X as a step at %.0f/%.0f/%.0f, the ground short of it %.0f over the cast's line", job.who, job.vehicle, leg, k, sensed.passed,
					sensed.passedAt.x, sensed.passedAt.y, sensed.passedAt.z, sensed.passedRise);
			if (sensed.swept < Lanes::kFar && sensed.ref && !sensed.person)
				Log("%s %08X leg %u line %d met %08X at %.0f/%.0f/%.0f: the ground short of it %.0f, its top %.0f then %.0f, the cast's ground there %.0f", job.who, job.vehicle, leg, k,
					sensed.ref, sensed.point.x, sensed.point.y, sensed.point.z, sensed.metFloor, sensed.metTop, sensed.metTread, sensed.metLine);
			//a person is waited on and a ride under way passed as the way is ridden
			if (!(sensed.swept < Lanes::kFar) || !sensed.ref || sensed.person || Probe::Passing(job, sensed.ref) || (hit && sensed.swept >= nearest)) continue;
			nearest = sensed.swept;
			hit = true;
			struck = sensed.ref;
			//a contact the sweep could not place is shut where the leg brings the body to it
			const float t = (std::min)(1.0f, sensed.swept / run);
			const bool placed = sensed.point.x || sensed.point.y || sensed.point.z;
			contact = placed ? DetourPlan::Point{sensed.point.x, sensed.point.y, sensed.point.z} : DetourPlan::Point{a.x + dx * t + ox, a.y + dy * t + oy, a.z + (b.z - a.z) * t};
		}
		Lanes::Point points[kLegPoints];
		uint32_t count = 0;
		//every step along it and its end, where the next leg starts
		for (float s = 0; count < kLegPoints; s += LaneSweep::kFloorStep) {
			const float t = (std::min)(1.0f, s / run);
			points[count++] = {a.x + dx * t, a.y + dy * t, a.z + (b.z - a.z) * t};
			if (t >= 1) break;
		}
		job.queries += count;
		const uint32_t off = LaneSweep::Floor(probe.bike, points, count);
		//the road's own strip off the navmesh is the road's, as the pilot's lane vouches for its own
		if (off < count && (!hit || off * LaneSweep::kFloorStep < nearest) && !probe.Road({points[off].x, points[off].y, points[off].z}).inside) {
			hit = true;
			struck = 0;
			contact = {points[off].x, points[off].y, points[off].z};
		}
		return true;
	}

	//refused: the world's answer is that there is no way, not that it could not be read
	static void End(const char* why, bool refused = false)
	{
		Job& job = s_job;
		if (!job.running) return;
		job.running = false;
		Log("%s %08X none (%s), %u cells, %u queries, %.0f us over %u frames", job.who, job.vehicle, why, job.planner.Expansions(), job.queries,
			job.micros, job.frames);
		job.planner.Clear();
		Ride& ride = s_rides[job.slot];
		if (!job.again && ride.vehicle == job.vehicle) {
			ride.asked = Want::None;
			ride.refused = refused;
		}
		if (!job.again || ride.vehicle != job.vehicle || !ride.detour.active || ride.tries < kTries) return;
		ride.spent = true;
		Log("%s %08X tries used up on its way round, %u of %u", job.who, job.vehicle, ride.tries, kTries);
	}

	static bool Build(const Job& job, const NiVector3& at, Detour& detour)
	{
		using namespace RoadSectionFollow;
		const auto& path = job.planner.Path();
		//a way proven either side of its line is as wide as it was proven, any other as wide as the rays read room
		auto width = [&](const DetourPlan::Waypoint& w) {
			return job.stray > 0 ? job.halfWidth + job.stray : std::clamp((std::min)(w.room.left, w.room.right), 40.0f, 1000.0f);
		};
		RoadSectionFollow::Route& route = detour.route;
		route.nodes.clear();
		route.keepRight = false;
		//the way round is laid in short legs the follower keeps to, the road past the join keeps its own
		auto add = [&](Point p, float halfWidth, float tolerance, float limit, bool passing, bool whole = false) {
			if (!route.nodes.empty()) {
				const Node last = route.nodes.back();
				const float length = Distance(last.point, p);
				if (length < kMinLeg) return false;
				const unsigned pieces = whole ? 1 : unsigned(std::ceil(length / kDetourLeg));
				for (unsigned i = 1; i < pieces; ++i)
					route.nodes.push_back({Lerp(last.point, p, float(i) / pieces), (std::min)(halfWidth, last.halfWidth), (std::min)(tolerance, last.heightTolerance), (std::min)(limit, last.speedLimit), false});
			}
			route.nodes.push_back({p, halfWidth, tolerance, limit, passing});
			return true;
		};
		//forward riding starts where the ride's backing ends, or where it stands
		const unsigned first = job.planner.ForwardFrom();
		if ((job.back > 0) + first > kBackPoints) return false;
		const float limit = job.limit * kDetourPace;
		if (job.back > 0 || first) add({path[first].at.x, path[first].at.y, path[first].at.z}, width(path[first]), kDetourTolerance, limit, false);
		else add({at.x, at.y, path[0].at.z}, width(path[0]), kDetourTolerance, job.rolling ? job.limit : limit, false);
		//a rolling ride rides on along its lane at its road's pace to where its way starts
		if (job.rolling && (path[0].at.x - at.x) * std::sin(job.request.heading) + (path[0].at.y - at.y) * std::cos(job.request.heading) > kMinLeg)
			add({path[0].at.x, path[0].at.y, path[0].at.z}, width(path[0]), kDetourTolerance, job.limit, false);
		for (unsigned k = first + 1; k < path.size(); ++k) add({path[k].at.x, path[k].at.y, path[k].at.z}, width(path[k]), kDetourTolerance, limit, false);
		const unsigned joinNode = unsigned(route.nodes.size()) - 1;
		const float join = job.planner.Join();
		for (unsigned i = 0; i < job.section.nodes.size(); ++i) {
			const float station = job.base + job.section.distance[i];
			const Node& node = job.section.nodes[i];
			if (station <= join) continue;
			add(node.point, node.halfWidth, node.heightTolerance, node.speedLimit, node.passing, true);
			if (station > join + kJoinTail) break;
		}
		if (Prepare(route) || joinNode < 1) return false;
		detour.state = {};
		detour.leave = job.leave;
		detour.join = join;
		detour.joinAt = route.distance[joinNode];
		detour.goal = job.request.goal;
		detour.lost = 0;
		detour.vehicle = job.vehicle;
		static unsigned laid = 0;
		if (!++laid) ++laid;
		detour.laid = laid;
		detour.announced = false;
		//the straight roll back for room first, then the opening the search laid backing up
		detour.backFrom = {at.x, at.y, at.z};
		detour.backs = detour.backAt = 0;
		float length = 0;
		Point last = detour.backFrom;
		for (unsigned k = job.back > 0 ? 0 : 1; k <= first; ++k) {
			const Point p{path[k].at.x, path[k].at.y, path[k].at.z};
			length += Distance(last, p);
			detour.back[detour.backs++] = last = p;
		}
		detour.backing = detour.backs > 0;
		detour.planned = first > 0;
		detour.stopped = false;
		detour.backed = detour.steer = 0;
		detour.backTime = kBackSeconds * (std::max)(1.0f, length / kSwingBack);
		detour.heading = job.request.heading;
		return detour.joinAt > 0;
	}

	static void Install(TESObjectREFR* bike)
	{
		//built aside, a way found from the way round replaces it only once it makes a road
		static Detour s_built;
		Job& job = s_job;
		Ride& ride = s_rides[job.slot];
		const auto& path = job.planner.Path();
		const NiVector3 at = bike->position;
		if (job.rolling) {
			//a rolling ride takes its way up while it keeps to the line from where it asked to where its way starts, short of that or barely past it
			const float lx = job.origin.x - job.from.x, ly = job.origin.y - job.from.y, run = (std::max)(1.0f, DetourPlan::Hypot(lx, ly));
			const float dx = job.origin.x - at.x, dy = job.origin.y - at.y, ahead = (dx * lx + dy * ly) / run, aside = std::fabs(dx * ly - dy * lx) / run;
			if (aside > kStartDrift || ahead < -kStartDrift) {
				const unsigned slot = job.slot;
				End(aside > kStartDrift ? "the ride left its lane while its way was sought" : "the ride passed where its way starts");
				//no interval holds the ask made afresh from further on
				s_rides[slot].wait = 0;
				return;
			}
		} else if (DetourPlan::Hypot(at.x - job.origin.x, at.y - job.origin.y) > kStartDrift) {
			End("the ride moved while its way was sought");
			return;
		}
		if (!Build(job, at, s_built)) {
			End("the way found makes no road", true);
			return;
		}
		std::swap(ride.detour, s_built);
		float length = 0, widest = 0;
		for (unsigned k = 0; k < path.size(); ++k) {
			if (k) length += DetourPlan::Hypot(path[k].at.x - path[k - 1].at.x, path[k].at.y - path[k - 1].at.y);
			widest = (std::max)(widest, OffRoad(job.section, path[k].at));
		}
		ride.detour.active = true;
		ride.piloted = job.piloted;
		ride.bike = job.bike;
		ride.rider = job.rider;
		ride.low = job.low;
		ride.high = job.high;
		ride.wheelbase = job.wheelbase;
		ride.rear = job.rear;
		ride.lock = job.lock;
		job.running = false;
		Log("%s %08X found%s, %u cells, %u queries, %.0f us over %u frames, %u points %.0f long, %.0f furthest off the road, backs %.0f, joins at %.0f", job.who,
			job.vehicle, job.again ? " again from its way round" : "", job.planner.Expansions(), job.queries, job.micros, job.frames, unsigned(path.size()), length, widest,
			job.back, ride.detour.join);
		if (ride.detour.backing)
			Log("%s %08X backs through %u points, %u of them its reverse opening, within %.1f s", job.who, job.vehicle, ride.detour.backs,
				job.planner.ForwardFrom(), ride.detour.backTime);
		char points[768] = "";
		unsigned listed = 0;
		for (int used = 0; listed < path.size() && used < int(sizeof points) - 64; ++listed) {
			const auto& w = path[listed];
			used += std::snprintf(points + used, sizeof points - used, " %.0f/%.0f/%.0f room %.0f/%.0f", w.at.x, w.at.y, w.at.z, w.room.left, w.room.right);
		}
		Log("%s %08X way%s%s", job.who, job.vehicle, points, listed < path.size() ? " ..." : "");
	}

	Want Wants(unsigned slot, unsigned vehicle, const Config& config, const RoadSectionFollow::Route& road, const RoadSectionFollow::State& state,
		const JourneyNavigation::Trace& trace, bool held, float heading, float speed, float dt)
	{
		using namespace RoadSectionFollow;
		if (slot >= kSlots || !vehicle) return Want::None;
		Ride& ride = Own(slot, vehicle);
		const bool standing = std::fabs(speed) < kStandSpeed;
		if (held || (ride.detour.active && ride.detour.backing) || state.phase != Phase::Driving || !road.ready) {
			ride.stood = ride.astern = 0;
			return Want::None;
		}
		const unsigned segment = Segment(road, state.progress);
		const Point a = road.nodes[segment].point, b = road.nodes[segment + 1].point;
		const bool away = std::fabs(std::remainder(std::atan2(b.x - a.x, b.y - a.y) - heading, DetourPlan::kTwoPi)) > kAstern;
		ride.astern = standing && away && JourneyNavigation::TurnRadius(config) > 0 ? ride.astern + dt : 0;
		if (ride.astern >= kAsternAfter) return Want::Astern;
		if (trace.rejection && *trace.rejection) {
			ride.stood = standing ? ride.stood + dt : 0;
			return ride.stood >= kBesideAfter ? Want::Beside : Want::None;
		}
		ride.stood = 0;
		const auto& lane = trace.sensed.lanes[1];
		//a person ahead of the thing is the follower's to wait on and go round
		const bool person = Clear(lane) && lane.person < lane.solid;
		if (!state.side && state.held >= kHeldAfter && trace.sensed.stands && !person && standing) return Want::Held;
		//meaning to move along a lane it reads, no person keeping it waiting and no ride under way ahead to queue behind
		const bool queued = lane.ride && !trace.sensed.stands;
		return state.stalled >= kStalledShare * kStallLimit && Clear(lane) && state.pace >= kArrivalCreep && state.personWait <= 0 && !queued && !Seeking(slot, vehicle)
			? Want::Stalled
			: Want::None;
	}

	Request Following(Want want, float progress, const JourneyNavigation::Trace& trace, float heading)
	{
		using namespace RoadSectionFollow;
		Request request;
		request.want = want;
		request.progress = progress;
		request.heading = heading;
		const auto& lane = trace.sensed.lanes[1];
		request.solid = Clear(lane) ? lane.solid : 0;
		request.goal = progress + (want == Want::Held ? request.solid + kGoalPast : want == Want::Stalled ? kGoalPast
																										  : kRejoinAhead);
		request.standing = trace.standing;
		request.standingRadius = trace.standingRadius;
		//the trace leaves its contact at the origin where the follower struck nothing with a point
		const auto& struck = trace.lanes[1];
		if (struck.hit && (struck.contact.x != 0 || struck.contact.y != 0)) {
			request.struck = struck.hit;
			request.contact = struck.contact;
		}
		return request;
	}

	void Seek(unsigned slot, const char* who, TESObjectREFR* vehicle, unsigned rider, const Config& config, const RoadSectionFollow::Route& road,
		const Request& asked)
	{
		using namespace RoadSectionFollow;
		const Want want = asked.want;
		const float progress = asked.progress, heading = asked.heading;
		if (want == Want::None || slot >= kSlots || !vehicle || !vehicle->baseForm || !road.ready || !(progress >= 0)) return;
		Ride& ride = Own(slot, vehicle->refID);
		const bool again = ride.detour.active;
		if ((again && (ride.detour.backing || ride.tries >= kTries)) || ride.wait > 0 || s_job.running) return;
		//from its way round it seeks the same stretch of its road as its first search did
		const float goal = again ? ride.detour.goal : asked.goal;
		if (goal >= road.distance.back() - kMinLeg) return;
		ride.wait = kInterval;
		Job& job = s_job;
		job.bike = JourneyPair::Capture(vehicle->refID, vehicle->baseForm->refID);
		job.rider = JourneyPair::Rider(rider);
		job.mount = config.livingMount;
		job.halfWidth = asked.halfWidth > 0 ? asked.halfWidth : JourneyNavigation::RideHalfWidth(config);
		job.stray = asked.piloted ? kWayStray : 0;
		job.climb = job.mount ? JourneyNavigation::kMountClimb : JourneyNavigation::ClimbAllowance(config);
		float top = JourneyNavigation::kMountTop;
		if (!job.mount) {
			const bool shaped = FlightQuery::ReadShapeAabb(vehicle, job.driveMin, job.driveMax);
			if (!shaped || JourneyPair::Resolve(job.bike) != vehicle) return;
			job.halfWidth = (std::max)(job.halfWidth, (std::max)(std::fabs(job.driveMin.y), std::fabs(job.driveMax.y)));
			top = job.driveMax.z + OneBody::kRestClearance;
		}
		if (!JourneyPair::Resolve(job.rider) || ride.vehicle != vehicle->refID || ride.detour.active != again) return;
		const JourneyNavigation::Span span = JourneyNavigation::BodySpan(job.climb, top);
		job.low = span.low;
		job.high = span.high;
		const unsigned first = Segment(road, (std::max)(0.0f, progress - DetourPlan::kBehind));
		const unsigned last = Segment(road, (std::min)(road.distance.back(), goal + DetourPlan::kReach + kJoinTail)) + 1;
		job.section.nodes.assign(road.nodes.begin() + first, road.nodes.begin() + last + 1);
		job.section.keepRight = false;
		if (Prepare(job.section)) return;
		job.base = road.distance[first];
		job.leave = progress;
		job.limit = road.nodes[Segment(road, progress)].speedLimit;
		const Point aim = At(road, goal);
		DetourPlan::Request request;
		request.start = {vehicle->position.x, vehicle->position.y, vehicle->position.z};
		if (asked.rolling) request.start = {asked.start.x, asked.start.y, asked.start.z};
		request.aim = {aim.x, aim.y, aim.z};
		request.heading = heading;
		request.goal = goal;
		request.slack = road.nodes[Segment(road, goal)].halfWidth;
		DetourPlan::Params& p = request.params;
		p.climb = job.climb;
		p.drop = job.mount ? kMountDrop : kWheelDrop;
		p.rollingNormal = RoadsideGround::kRollingNormal;
		p.grade = RoadsideGround::kGrade;
		p.halfWidth = job.halfWidth;
		p.margin = kRoomMargin;
		p.stray = job.stray;
		p.strayRun = asked.rolling ? 0.0f : kStrayRun;
		p.roomReach = (std::max)(kRoomReach, job.halfWidth + job.stray + kRoomMargin);
		//a mount asked for as it rolls on comes to its way under way, with the circle it turns at its way's pace
		p.turnRadius = (job.mount && asked.rolling && asked.piloted ? JourneyNavigation::MountCircle(config, job.limit * kDetourPace * WanderSteer::kUnitsPerMetre)
																	: JourneyNavigation::TurnRadius(config))
			* kTurnSpare;
		p.wheeled = !job.mount || p.turnRadius > 0;
		p.reverse = !asked.towing && !asked.rolling;
		job.wheelbase = EffectiveDynamicsFrontDistance(config) + EffectiveDynamicsRearDistance(config);
		job.rear = EffectiveDynamicsRearDistance(config);
		job.lock = std::clamp(config.steerMax, 1.0f, 89.0f) * .0174532925f;
		job.request = request;
		job.origin = request.start;
		job.from = {vehicle->position.x, vehicle->position.y, vehicle->position.z};
		job.rolling = asked.rolling;
		//a wheeled ride stood closer to the thing than its circle swings out in rolls straight back for the room first
		job.back = want == Want::Held && p.turnRadius > 0 && p.reverse ? std::clamp(p.turnRadius + job.halfWidth + kRoomMargin - asked.solid, 0.0f, kSwingBack)
																		   : 0.0f;
		job.standing = {asked.standing.x, asked.standing.y, asked.standing.z};
		job.standingRadius = want == Want::Held ? asked.standingRadius : 0;
		const float ahead = EffectiveDynamicsFrontDistance(config) + kStalledAhead;
		job.ahead = {request.start.x + std::sin(heading) * ahead, request.start.y + std::cos(heading) * ahead, request.start.z};
		job.aheadRadius = want == Want::Stalled ? kStalledShut : 0;
		job.begun = false;
		job.slot = slot;
		job.vehicle = vehicle->refID;
		job.want = want;
		job.who = ride.who = who;
		job.queries = job.frames = job.leg = 0;
		job.micros = 0;
		job.again = again;
		job.piloted = asked.piloted;
		job.config = config;
		job.running = true;
		ride.asked = want;
		ride.refused = false;
		char shut[64] = "";
		if (job.aheadRadius > 0) std::snprintf(shut, sizeof shut, ", the ground ahead at %.0f/%.0f/%.0f", job.ahead.x, job.ahead.y, job.ahead.z);
		char start[64] = "";
		if (job.rolling) std::snprintf(start, sizeof start, ", its way from %.0f/%.0f/%.0f", job.origin.x, job.origin.y, job.origin.z);
		Log("%s %08X asked (%s) at %.0f, %.0f/%.0f/%.0f, goal %.0f%s%s", job.who, job.vehicle, Name(want), progress,
			vehicle->position.x, vehicle->position.y, vehicle->position.z, goal, shut, start);
		if (!again) return;
		++ride.tries;
		const bool contact = !(job.aheadRadius > 0) && asked.struck && ride.shuts < kTries;
		if (job.aheadRadius > 0 && ride.shuts < kTries) ride.shut[ride.shuts++] = {job.ahead, job.aheadRadius};
		if (contact) {
			ride.shut[ride.shuts++] = {{asked.contact.x, asked.contact.y, asked.contact.z}, job.halfWidth + kRoomMargin};
			std::snprintf(shut, sizeof shut, ", its contact %08X at %.0f/%.0f/%.0f", asked.struck, asked.contact.x, asked.contact.y, asked.contact.z);
		}
		Log("%s %08X planning again on its way round, try %u of %u, %u shut%s", job.who, job.vehicle, ride.tries, kTries, ride.shuts, shut);
	}

	//nothing stands within the room a backing ride keeps behind its body, a ride under way counts as much as one parked
	static bool ClearBehind(Ride& ride, TESObjectREFR* bike)
	{
		const float h = ride.detour.heading, run = RoadSectionFollow::kBackClear;
		const UInt32 filter = VehicleFilterInfo(bike, 37);
		for (float lift : {ride.low, ride.high}) {
			NiVector3 from(bike->position.x, bike->position.y, bike->position.z + lift);
			NiVector3 to(from.x - std::sin(h) * run, from.y - std::cos(h) * run, from.z);
			float fraction = 1;
			bool finished = false;
			const bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), {from, to, filter, true, ride.bike.id, ride.rider.id, true},
				{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &finished, nullptr, nullptr});
			if (JourneyPair::Resolve(ride.bike) != bike || !JourneyPair::Resolve(ride.rider)) return false;
			if (hit || !finished) return false;
		}
		return true;
	}

	static bool s_ticked = false;

	void Tick(float dt)
	{
		s_ticked = true;
		for (unsigned slot = 0; slot < kSlots; ++slot) {
			Ride& ride = s_rides[slot];
			ride.wait = (std::max)(0.0f, ride.wait - dt);
			Detour& detour = ride.detour;
			if (!detour.active || !detour.backing || detour.stopped) continue;
			TESObjectREFR* bike = JourneyPair::Resolve(ride.bike);
			if (bike && JourneyPair::Resolve(ride.rider) && ClearBehind(ride, bike)) continue;
			if (!detour.active || !detour.backing) continue;
			//short of a reverse opening the search laid the way round is no way, short of the straight roll back it is ridden from where the ride stands
			if (detour.planned) {
				detour.stopped = true;
				Log("%s %08X backing stopped short of point %u of %u, something behind", ride.who, ride.vehicle, detour.backAt + 1, detour.backs);
				continue;
			}
			detour.backing = false;
			Log("%s %08X backs no further, no room behind", ride.who, ride.vehicle);
		}
		Job& job = s_job;
		if (!job.running) return;
		TESObjectREFR* bike = JourneyPair::Resolve(job.bike);
		if (!bike || !JourneyPair::Resolve(job.rider) || s_rides[job.slot].vehicle != job.vehicle || s_rides[job.slot].detour.active != job.again) {
			End("the pair is gone");
			return;
		}
		const auto began = std::chrono::steady_clock::now();
		Probe probe{job, bike, VehicleFilterInfo(bike, 37)};
		const unsigned budget = job.queries + kFrameQueries;
		++job.frames;
		if (!job.begun) {
			const DetourPlan::Point from = job.origin;
			const float ux = std::sin(job.request.heading), uy = std::cos(job.request.heading);
			//as far back as the rays find open with the room behind a backing ride keeps
			for (; job.back >= DetourPlan::kCell; job.back -= DetourPlan::kCell) {
				const float run = job.back + RoadSectionFollow::kBackClear;
				if (probe.Open(from, {from.x - ux * run, from.y - uy * run, from.z}) || !probe.live) break;
			}
			if (job.back < DetourPlan::kCell) job.back = 0;
			job.request.start = {from.x - ux * job.back, from.y - uy * job.back, from.z};
			job.begun = probe.live && job.planner.Begin(job.request);
			if (!job.begun) {
				job.micros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
				End(probe.live ? "no ground to search" : "the pair changed during a query", probe.live);
				return;
			}
			//a live mine's keep-out is shut ground, the rays never see a mine
			const MineKeepOut::Mine* mines = nullptr;
			const unsigned space = MineHazards::Space(bike->parentCell);
			for (unsigned i = 0, count = MineHazards::Mines(mines); i < count; ++i)
				if (mines[i].space == space) job.planner.Mark({mines[i].x, mines[i].y, mines[i].z}, mines[i].radius + job.halfWidth);
			//what stopped the ride on its way round stays shut while it tries again
			const Ride& ride = s_rides[job.slot];
			for (unsigned k = 0; k < ride.shuts; ++k) job.planner.Mark(ride.shut[k].at, ride.shut[k].radius);
			if (job.standingRadius > 0) job.planner.Mark(job.standing, job.standingRadius + job.halfWidth + kRoomMargin);
			if (job.aheadRadius > 0) job.planner.Mark(job.ahead, job.aheadRadius);
		}
		for (unsigned steps = 0; steps < kFrameSteps && job.queries < budget && probe.Current(); ++steps) {
			const DetourPlan::Status status = job.planner.State();
			if (status == DetourPlan::Status::Running) {
				job.planner.Step(probe, 1);
				continue;
			}
			if (status != DetourPlan::Status::Found || job.leg + 1 >= job.planner.Path().size()) break;
			bool hit = false;
			DetourPlan::Point contact;
			UInt32 struck = 0;
			if (!(job.piloted ? Sense(probe, job.leg, hit, contact, struck) : Sweep(probe, job.leg, hit, contact, struck))) {
				if (probe.live) {
					job.micros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
					End("the hull sweep could not be read");
					return;
				}
				break;
			}
			if (!hit) {
				++job.leg;
				continue;
			}
			Log("%s %08X sweep hit %08X at %.0f/%.0f/%.0f on leg %u, planning again", job.who, job.vehicle, struck, contact.x, contact.y, contact.z, job.leg);
			job.leg = 0;
			job.planner.Shut(contact, job.halfWidth + kRoomMargin + Strayed(job, contact));
		}
		job.micros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
		if (!probe.live) {
			End("the pair changed during a query");
			return;
		}
		if (job.planner.State() == DetourPlan::Status::None) End("no way found", true);
		else if (job.planner.State() == DetourPlan::Status::Found && job.leg + 1 >= job.planner.Path().size()) Install(bike);
	}

	void Settle(float dt)
	{
		if (!s_ticked) Tick(dt);
		s_ticked = false;
	}

	bool Seeking(unsigned slot, unsigned vehicle) { return s_job.running && s_job.slot == slot && s_job.vehicle == vehicle; }

	bool Busy(unsigned slot, unsigned vehicle) { return s_job.running || (slot < kSlots && s_rides[slot].vehicle == vehicle && s_rides[slot].wait > 0); }

	bool Refused(unsigned slot, unsigned vehicle)
	{
		return slot < kSlots && vehicle && s_rides[slot].vehicle == vehicle && s_rides[slot].refused && !Seeking(slot, vehicle);
	}

	const char* Why(unsigned slot, unsigned vehicle)
	{
		return slot < kSlots && vehicle && s_rides[slot].vehicle == vehicle && s_rides[slot].asked != Want::None ? Name(s_rides[slot].asked) : "";
	}

	Detour* Way(unsigned slot, unsigned vehicle)
	{
		return slot < kSlots && vehicle && s_rides[slot].vehicle == vehicle && s_rides[slot].detour.active ? &s_rides[slot].detour : nullptr;
	}

	unsigned Ways(const Detour** out, unsigned max)
	{
		unsigned count = 0;
		for (const Ride& ride : s_rides)
			if (out && ride.detour.active && count < max) out[count++] = &ride.detour;
		return count;
	}

	Leg Follow(unsigned slot, const RoadSectionFollow::State& state, const JourneyNavigation::Trace& trace, float heading, float dt, float& main)
	{
		using RoadSectionFollow::Point;
		if (slot >= kSlots || !s_rides[slot].detour.active) return Leg::Lost;
		Ride& ride = s_rides[slot];
		Detour& detour = ride.detour;
		if (std::isfinite(heading)) detour.heading = heading;
		if (ride.spent) {
			Abandon(slot, "no way round after its tries");
			return Leg::Blocked;
		}
		if (detour.backing) {
			//backing through its points in order, the road it left waits where the ride left it
			detour.state = {};
			detour.backed += dt;
			main = detour.leave;
			const Point to = detour.back[detour.backAt], from = detour.backAt ? detour.back[detour.backAt - 1] : detour.backFrom;
			const float lx = to.x - from.x, ly = to.y - from.y, gap = DetourPlan::Hypot(trace.at.x - to.x, trace.at.y - to.y);
			if (gap <= kBackNear || (trace.at.x - to.x) * lx + (trace.at.y - to.y) * ly >= 0) {
				Log("%s %08X reached backing point %u of %u, %.0f off it, in %.1f s", ride.who, detour.vehicle, detour.backAt + 1, detour.backs, gap, detour.backed);
				if (++detour.backAt >= detour.backs) {
					detour.backing = false;
					Log("%s %08X backed to where it rides on forwards in %.1f s", ride.who, detour.vehicle, detour.backed);
				}
				return Leg::Riding;
			}
			if (detour.stopped || detour.backed >= detour.backTime) {
				if (detour.planned) {
					Log("%s %08X backing stopped short of point %u of %u, %s", ride.who, detour.vehicle, detour.backAt + 1, detour.backs,
						detour.stopped ? "something behind" : "out of time");
					Abandon(slot, "backing stopped short of its reverse opening");
					return Leg::Lost;
				}
				detour.backing = false;
				Log("%s %08X backs no further, out of time %.0f short", ride.who, detour.vehicle, gap);
				return Leg::Riding;
			}
			//pure pursuit from the rear axle, backing with steer to the right swings the rear to the right
			const float fx = std::sin(detour.heading), fy = std::cos(detour.heading);
			const float dx = to.x - (trace.at.x - fx * ride.rear), dy = to.y - (trace.at.y - fy * ride.rear), reach = dx * dx + dy * dy;
			const float across = dx * fy - dy * fx;
			const float wanted = ride.lock > 0 && reach > 1 ? std::clamp(std::atan(ride.wheelbase * 2 * across / reach) / ride.lock, -1.0f, 1.0f) : 0.0f;
			const float rate = RoadSectionFollow::kSteerRate * dt;
			detour.steer += std::clamp(wanted - detour.steer, -rate, rate);
			return Leg::Riding;
		}
		detour.state = state;
		detour.lost = trace.rejection && *trace.rejection ? detour.lost + dt : 0;
		//on the way round the road it left is covered in step with it, between where the ride left the road and where it comes back
		main = detour.leave + (detour.join - detour.leave) * std::clamp(state.progress / detour.joinAt, 0.0f, 1.0f);
		if (state.progress >= detour.joinAt || state.phase == RoadSectionFollow::Phase::Arrived) {
			main = detour.join + (std::max)(0.0f, state.progress - detour.joinAt);
			detour.active = false;
			Log("%s %08X rejoined at %.0f", ride.who, detour.vehicle, main);
			Forget(ride);
			//back on its road no interval holds a piloted ride's next search
			if (ride.piloted) ride.wait = 0;
			if (s_job.running && s_job.slot == slot) End("rejoined its road");
			return Leg::Rejoined;
		}
		//stood behind another ride on the way round it waits as it would on its road, the follower says when it is blocked
		if (state.phase == RoadSectionFollow::Phase::Blocked || state.phase == RoadSectionFollow::Phase::Invalid) {
			Abandon(slot, "blocked on the way round");
			return Leg::Blocked;
		}
		if (detour.lost >= kDetourLost) {
			Abandon(slot, "no frame on the way round");
			return Leg::Lost;
		}
		if (!detour.announced) {
			detour.announced = true;
			Log("%s %08X riding, %u points, joins at %.0f", ride.who, detour.vehicle, unsigned(detour.route.nodes.size()), detour.join);
		}
		return Leg::Riding;
	}

	void Abandon(unsigned slot, const char* why)
	{
		if (slot >= kSlots) return;
		Ride& ride = s_rides[slot];
		ride.stood = ride.astern = 0;
		if (ride.detour.active) {
			ride.detour.active = false;
			Log("%s %08X dropped (%s)", ride.who, ride.vehicle, why);
		}
		if (s_job.running && s_job.slot == slot) End(why);
		Forget(ride);
	}

	void Release(unsigned first, unsigned count)
	{
		for (unsigned slot = first; slot < kSlots && slot - first < count; ++slot) {
			Ride& ride = s_rides[slot];
			ride.detour.active = false;
			ride.vehicle = 0;
			ride.wait = ride.stood = ride.astern = 0;
			Forget(ride);
			if (s_job.running && s_job.slot == slot) {
				s_job.running = false;
				s_job.planner.Clear();
			}
		}
	}
}

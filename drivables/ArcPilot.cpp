#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "drivables/ArcPilot.h"
#include "drivables/Config.h"
#include "drivables/DriveActions.h"
#include "drivables/LaneRuntime.h"
#include "drivables/LaneSweep.h"
#include "drivables/Log.h"
#include "drivables/MineHazards.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RideApi.h"
#include "drivables/RideContinuation.h"
#include "drivables/RiderJourneys.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnTiming.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficDraw.h"
#include "drivables/WanderPeople.h"
#include "dynamics/DriverModel.h"
#include "src/BuildMode.h"
#include "src/LaneDrive.h"
#include "src/RoadTrafficAccess.h"
#include <algorithm>
#include <cmath>

namespace Drivables::ArcPilot {
	//as many as patrol roads bind and trips ride
	constexpr UInt32 kBound = 16, kTrips = 16, kRides = kBound + kTrips;
	//its paths are its lane and its lane moved over by this much, this many times either side
	constexpr float kShiftStep = 85;
	constexpr int kShifts = 3, kPaths = 2 * kShifts + 1;
	//seconds of travel a path runs, within these lengths
	constexpr float kPathTime = 3, kPathShortest = 300, kPathLongest = 900;
	//a path comes over to its line no sharper than the ride turns, by this much to spare, in no less than this
	constexpr float kMergeSpare = 1.5f, kMergeShortest = 150;
	//the tightest circle a mount turns
	constexpr float kMountRadius = 120;
	//a path is swept in chords no longer than this, so a bend is not cut
	constexpr float kChord = 225;
	//a way round asked for comes back onto its lane this far past the static that stopped it
	constexpr float kAskPast = 500;
	//an oncoming ride this far ahead is passed on its right with this much between the bodies, each unit short costs this many
	constexpr float kOncomingReach = 1000, kPassGap = 40, kOncomingCost = 3;
	//units a path other than the one ridden must beat it by
	constexpr float kSwitchCost = 40;
	//each unit a path's sweep falls short of its length costs this many
	constexpr float kBlockedCost = 2;
	//the window its place on its road is found in
	constexpr float kEdgeWindow = 600;
	//seconds stood nose to a static before it backs this far, seconds stood before the unstick may answer
	constexpr float kBackAfter = 3, kBack = 120, kStuckAfter = 20;
	//backs begun within this of one another are one spot, which gets this many before the ride waits for the unstick
	constexpr float kSpot = 300;
	constexpr UInt32 kSpotBacks = 2;
	constexpr float kStill = .3f, kBrakeGain = .8f, kThrottleGain = .6f;
	//the navmesh is read under its lane and its paths at this many points at most
	constexpr UInt32 kFloorPoints = 21;
	//its drawn paths stand this far over the ground in this many legs, its line of text this far over it
	constexpr float kDrawLift = 20, kSayOver = 170;
	constexpr int kDrawLegs = 6;
	//a path keeps this far from anyone on foot, read along it every this far. one that passes them within kEase is ridden past them at this share of its cruise
	constexpr float kBerth = 60, kBerthStep = 45, kEase = 120, kPassShare = .5f;
	constexpr UInt32 kAfoot = 12;
	//m/s a ride whose path sweeps clear may gain over what it does now
	constexpr float kClearGain = 1;
	//its lane is looked along this many seconds of travel ahead, within these lengths, every this many seconds
	constexpr float kLookTime = 3.5f, kLookShortest = 250, kLookLongest = 1200, kLookEvery = .25f;
	//a way round a static on its lane is planned from this far on along it, or from where it pulls up short of the static when that is nearer
	constexpr float kAnchorAhead = 275;
	//its road's bends ahead are read every this far
	constexpr float kBendStep = 100;
	//seconds between the log's lines of what its frames cost
	constexpr float kCostEvery = 5;

	struct Pilot {
		UInt32 vehicle = 0, serial = 0;
		//the path it rides, kShifts its lane itself
		int shift = kShifts;
		float steer = 0, pace = 0, stood = 0, idle = 0, back = 0, backFrom[2] = {}, said = 0;
		float idleMark[2] = {}, backSpot[2] = {};
		UInt32 backs = 0;
		//what its log last named in its way, and by which sense
		UInt32 saidRef = 0;
		UInt8 saidSense = 0;
		//its log has told of the path it last took over a cheaper one
		bool saidForced = false, saidHeld = false;
		bool probed = false;
		//those on foot about it as last looked for
		WanderPeople::Body afoot[kAfoot];
		UInt32 afoots = 0;
		//its lane ahead as last looked along: seconds to the next look, the own along of the first static met on it, -1 for none, and whether it ran clear
		float lookIn = 0, aheadOwn = -1;
		UInt32 aheadRef = 0;
		//the static ahead its log last named, and the one a path of its own last met
		UInt32 aheadTold = 0, sweptTold = 0;
		bool lookClear = false;
		//the road it rides, 0 its patrol road, else the number of its way round. the way it last took as a road, and its along on it
		UInt32 course = 0, laid = 0;
		float wayAlong = 0;
		Lanes::Road way;
	};

	struct Swept {
		float free = 0;
		UInt32 ref = 0, person = 0;
		Lanes::Point point;
		//it runs free as far as its line leaves the navmesh
		bool floor = false;
		//the first contact its sweeps let by and why, as LaneSweep::Hit gives them
		UInt32 passed = 0;
		UInt8 passedBy = 0;
	};

	static Pilot s_pilots[kRides];
	static bool s_enabled = true;
	//what its frames cost since the log last told
	static double s_costMs = 0, s_costWorst = 0, s_costTold = 0;
	static UInt32 s_costFrames = 0;

	static void Cost(double began)
	{
		const double now = SpawnTiming::NowMs(), took = now - began;
		s_costMs += took;
		s_costWorst = (std::max)(s_costWorst, took);
		++s_costFrames;
		if (now - s_costTold < kCostEvery * 1000) return;
		Log("pilot: cost per ride frame over %.0f s, %.0f us x%u (worst %.0f)", kCostEvery, s_costMs * 1000 / s_costFrames, s_costFrames, s_costWorst * 1000);
		s_costMs = s_costWorst = 0;
		s_costFrames = 0;
		s_costTold = now;
	}

	bool Enabled() { return s_enabled; }

	void Enable(bool on)
	{
		if (s_enabled != on) Reset();
		s_enabled = on;
	}

	static Pilot* Own(UInt32 vehicle, UInt32 serial)
	{
		Pilot* free = nullptr;
		for (Pilot& p : s_pilots) {
			if (p.vehicle == vehicle && p.serial == serial) return &p;
			if (p.vehicle == vehicle) p = {};
			if (!p.vehicle && !free) free = &p;
		}
		if (free) {
			free->vehicle = vehicle;
			free->serial = serial;
		}
		return free;
	}

	//a ride somebody rides, or an actor: never backed for, never counted as stuck on
	static bool Lives(UInt32 ref)
	{
		if (!ref) return false;
		if (RideVehicleRidden(ref) || RideStateForVehicle(ref) != kState_None) return true;
		TESForm* form = LookupForm(ref);
		return form && form->GetIsReference() && static_cast<TESObjectREFR*>(form)->IsActor() && !static_cast<Actor*>(form)->GetDead();
	}

	//the share of its turn rate a mount's gait leaves it at this many units a second, as LivingMount caps it
	static float MountTurnShare(const Config& config, float units)
	{
		const float gallop = config.mountGallopTurnScale > 0 ? std::clamp(config.mountGallopTurnScale, .1f, 1.0f) : 1.0f;
		const float pace = config.topSpeed > 0 ? std::clamp(units / config.topSpeed, 0.0f, 1.0f) : 1.0f;
		return 1 - (1 - gallop) * pace;
	}

	//radians a second a mount turns at most at this many units a second
	static float MountRate(const Config& config, float units) { return config.mountTurnRate * MountTurnShare(config, units) * .0174532925f; }

	//the circle a mount turns at this many units a second
	static float MountRadius(const Config& config, float units)
	{
		const float rate = MountRate(config, units);
		return rate > 0 ? (std::max)(kMountRadius, units / rate) : kMountRadius;
	}

	//units a second at which a mount's circle is this wide
	static float MountFit(const Config& config, float radius)
	{
		const float gallop = config.mountGallopTurnScale > 0 ? std::clamp(config.mountGallopTurnScale, .1f, 1.0f) : 1.0f, rate = config.mountTurnRate * .0174532925f;
		return radius * rate / (1 + (config.topSpeed > 0 ? radius * rate * (1 - gallop) / config.topSpeed : 0.0f));
	}

	//course 0: the road it is bound to, ridden along its lane. else its way round of that number, ridden along its centre line with one path either side
	static bool Steer(TESObjectREFR* veh, const Config& config, Pilot* p, const RoadBinding& on, UInt32 course, float along, float heading, float speed,
		float cruise, float dt, bool held, bool mayAsk, DriveActions& out, Report& report)
	{
		const Lanes::Road& road = *on.road;
		const UInt8 direction = on.direction;
		const UInt32 vehicleID = veh->refID, serial = p->serial;
		if (p->course != course) {
			p->course = course;
			p->shift = kShifts;
			p->lookIn = p->stood = p->back = 0;
			p->backs = 0;
			p->aheadOwn = -1;
			p->aheadRef = 0;
			p->lookClear = false;
		}
		const int aside = course ? 1 : kShifts;
		TrafficDraw::Begin(vehicleID);
		if (held) {
			p->pace = 0;
			TrafficDraw::Say(TrafficDraw::At(veh->position.x, veh->position.y, veh->position.z + kSayOver), "%08X held", vehicleID);
			if (BuildMode::Developer && !p->saidHeld) Log("pilot: %08X held at %.0f", vehicleID, along);
			p->saidHeld = true;
			return true;
		}
		p->saidHeld = false;
		const auto continuation = RideContinuation::Capture();
		auto current = [&] {
			return RideContinuation::Current(continuation) && LookupForm(vehicleID) == veh && on.Current(vehicleID) && p->vehicle == vehicleID && p->serial == serial
				&& p->course == course;
		};
		auto stop = [&] {
			out = {};
			out.brake = 1;
			out.analogueSteer = true;
			return true;
		};
		if (!std::isfinite(along) || !std::isfinite(heading) || !std::isfinite(speed) || !std::isfinite(cruise) || !std::isfinite(dt) || !(dt > 0))
			return stop();
		const Lanes::Point at{veh->position.x, veh->position.y, veh->position.z};
		Lanes::Station station;
		uint8_t found = 0;
		const bool located = Lanes::Locate(road, at, along, kEdgeWindow, station) || Lanes::Find(road, at, heading, 2000, station, found);
		if (!located) station = Lanes::At(road, along);
		report.along = station.along;
		report.lost = !located;
		if (course) p->wayAlong = station.along;
		const float own = Lanes::Own(road, direction, station.along);
		const auto self = RoadTrafficAccess::Read(vehicleID);
		if (!current()) return stop();
		const float fx = std::sin(heading), fy = std::cos(heading);
		const float signedSpeed = self.vx * fx + self.vy * fy < 0 ? -std::fabs(speed) : std::fabs(speed);
		const Lanes::Vehicle body = LaneRuntime::Body(vehicleID, config, speed);
		const UInt32 rider = Traffic::RiderOfRide(vehicleID);
		const float braking = (std::max)(.1f, body.braking);
		auto cast = [&](const Lanes::Point* from, const Lanes::Point& to, bool backward, LaneSweep::Hit& hit) {
			return LaneSweep::Cast(veh, rider, config, body.halfWidth, nullptr, 0, from, to, backward, hit, true) && current();
		};
		auto drive = [&](float wanted) {
			p->pace = (std::min)(wanted, p->pace + Lanes::kPaceRise * dt);
			out.pace = p->pace;
			out.steer = p->steer;
			if (wanted <= .05f) {
				out.brake = 1;
				out.throttle = 0;
			} else {
				out.brake = std::clamp((signedSpeed - p->pace) * kBrakeGain, 0.0f, 1.0f);
				out.throttle = out.brake == 0 ? std::clamp((p->pace - signedSpeed) * kThrottleGain, 0.0f, 1.0f) : 0.0f;
			}
		};
		if (p->back > 0) {
			//straight back from a static it stood nose to, as far as nothing stands behind
			const Lanes::Point behind{at.x - fx * (kBack + body.rear), at.y - fy * (kBack + body.rear), at.z};
			LaneSweep::Hit hit;
			if (!cast(nullptr, behind, true, hit)) return stop();
			const Lanes::Point mid{(at.x + behind.x) * .5f, (at.y + behind.y) * .5f, at.z};
			const MineKeepOut::Cut mine = MineHazards::Nearest(veh, RoadSectionFollow::Point{at.x, at.y, at.z},
				RoadSectionFollow::Point{mid.x, mid.y, mid.z}, RoadSectionFollow::Point{behind.x, behind.y, behind.z}, body.halfWidth);
			float clearBack = hit.complete ? hit.swept : 0.0f;
			if (mine.refID) clearBack = (std::min)(clearBack, mine.room);
			const float done = std::hypot(at.x - p->backFrom[0], at.y - p->backFrom[1]);
			const float allowed = (std::min)(Lanes::kReversePace, Lanes::StoppableSpeed(clearBack - Lanes::kStandoff, braking));
			p->back -= dt;
			if (done >= kBack || allowed <= .05f || p->back <= 0) {
				p->back = 0;
				p->stood = 0;
				return true;
			}
			p->steer = 0;
			out.steer = 0;
			out.brake = 0;
			out.pace = -allowed;
			out.reverse = -signedSpeed < allowed ? .6f : 0.0f;
			return true;
		}
		const bool mount = config.livingMount != 0;
		const float units = std::fabs(speed) * Lanes::kUnitsPerMetre;
		const float length = std::clamp(units * kPathTime, kPathShortest, kPathLongest);
		//the tightest it turns at its pace
		const float steerLimit = std::isfinite(body.steerLimit) ? std::clamp(body.steerLimit, .05f, 1.56f) : .5f;
		const float wheelbase = std::isfinite(body.wheelbase) ? (std::max)(1.0f, body.wheelbase) : 100.0f;
		const float most = 1 / (mount ? MountRadius(config, units) : wheelbase / std::tan(steerLimit));
		//where the body stands across its road, right of the centre line on its own way
		const float stands = Lanes::OwnAcross(direction, station.across);
		//a path's line across its road at a forward along: its lane moved over, the body kept on the road's ground
		auto line = [&](int k, float ahead) {
			const Lanes::Station st = Lanes::At(road, ahead);
			const float right = (direction ? st.left : st.right) - Lanes::kEdgeKeep - body.halfWidth, left = Lanes::kEdgeKeep + body.halfWidth - (direction ? st.right : st.left);
			const float moved = (course ? 0.0f : Lanes::LaneRight(road, ahead, direction, body.halfWidth, kLane)) + (k - kShifts) * kShiftStep;
			return left <= right ? std::clamp(moved, left, right) : (left + right) * .5f;
		};
		//where a path stands s units on: from where the body stands it comes over to its line no sharper than the ride turns, then keeps it round every bend of its road
		auto point = [&](int k, float s) {
			const float ahead = Lanes::Forward(road, direction, (std::min)(road.length, own + (std::max)(0.0f, s)));
			const float to = line(k, ahead), over = (std::max)(kMergeShortest, kMergeSpare * std::sqrt(6 * std::fabs(to - stands) / most));
			const float t = std::clamp(s / over, 0.0f, 1.0f);
			return Lanes::Place(road, ahead, Lanes::OwnAcross(direction, stands + (to - stands) * t * t * (3 - 2 * t)));
		};

		//oncoming rides ahead: where each stands, how far on and its half width
		struct Oncoming {
			float x, y, forward, half;
		} oncoming[kRides + 1];

		UInt32 oncomings = 0, others[kRides + 1];
		PatrolRoads::Bound bound[kBound];
		UInt32 count = PatrolRoads::Bindings(bound, kBound);
		for (UInt32 i = 0; i < count; ++i) others[i] = bound[i].vehID;
		count += RiderJourneys::Riding(others + count, kTrips);
		others[count] = GetPlayerVehicle();
		for (UInt32 i = 0; i <= count; ++i) {
			const UInt32 other = others[i];
			if (!other || other == vehicleID) continue;
			const auto snapshot = RoadTrafficAccess::Read(other);
			if (!current()) return stop();
			if (!snapshot.valid) continue;
			const float dx = snapshot.pose.x - at.x, dy = snapshot.pose.y - at.y, forward = dx * fx + dy * fy;
			if (forward <= 0 || forward > kOncomingReach || std::cos(snapshot.pose.heading - heading) > -.3f) continue;
			oncoming[oncomings++] = {snapshot.pose.x, snapshot.pose.y, forward, snapshot.halfWidth};
		}
		//its own lane ahead on the navmesh, read at the stations its paths are read at and from where it stands: where its lane leaves the navmesh, the navmesh tells no more of its road
		Lanes::Point laned[kFloorPoints];
		UInt32 lanes = 0, floors = 0;
		for (float s = 0; s <= length && lanes < kFloorPoints; s += LaneSweep::kFloorStep) {
			const float ahead = Lanes::Forward(road, direction, (std::min)(road.length, own + s));
			laned[lanes++] = Lanes::Place(road, ahead, Lanes::OwnAcross(direction, line(kShifts, ahead)));
		}
		double floorMs = SpawnTiming::NowMs();
		const UInt32 laneOff = LaneSweep::Floor(veh, laned, lanes, true);
		floorMs = SpawnTiming::NowMs() - floorMs;
		const float vouched = laneOff < lanes ? (float(laneOff) - 1) * LaneSweep::kFloorStep : length;
		UInt32 casts = 0;
		//its own lane ahead, swept now and again: the first static it meets, anything living is passed and never planned round
		bool looked = false;
		if ((p->lookIn -= dt) <= 0) {
			p->lookIn = kLookEvery;
			looked = true;
			WanderPeople::Body afoot[kAfoot];
			const UInt32 afoots = WanderPeople::Afoot(afoot, kAfoot, veh, rider, kPathLongest + body.front);
			if (!current()) return stop();
			p->afoots = afoots;
			std::copy(afoot, afoot + afoots, p->afoot);
			p->aheadOwn = -1;
			p->aheadRef = 0;
			p->lookClear = false;
			const float look = std::clamp(units * kLookTime, kLookShortest, kLookLongest);
			//on its way round nothing is planned round as it rolls on, what its path meets there is asked about where it pulls up
			const UInt32 chords = course ? 0 : (std::max)(UInt32(1), UInt32(std::ceil(look / kChord)));
			Lanes::Point from = at;
			for (UInt32 k = 1; k <= chords; ++k) {
				const float before = look * (k - 1) / chords, s = look * k / chords, ahead = Lanes::Forward(road, direction, (std::min)(road.length, own + s));
				const float midAhead = Lanes::Forward(road, direction, (std::min)(road.length, own + (before + s) * .5f));
				const Lanes::Point mid = Lanes::Place(road, midAhead, Lanes::OwnAcross(direction, line(kShifts, midAhead)));
				const Lanes::Point to = Lanes::Place(road, ahead, Lanes::OwnAcross(direction, line(kShifts, ahead)));
				LaneSweep::Hit hit;
				++casts;
				if (!cast(k > 1 ? &from : nullptr, to, false, hit)) return stop();
				if (!hit.complete) break;
				const MineKeepOut::Cut mine = MineHazards::Nearest(veh, RoadSectionFollow::Point{from.x, from.y, from.z},
					RoadSectionFollow::Point{mid.x, mid.y, mid.z}, RoadSectionFollow::Point{to.x, to.y, to.z}, body.halfWidth);
				if (mine.refID && mine.room < hit.swept) {
					p->aheadOwn = own + before + (std::min)(mine.room, s - before);
					p->aheadRef = p->aheadTold = mine.refID;
					break;
				}
				if (hit.swept < Lanes::kFar) {
					if (!hit.person && !Lives(hit.ref)) {
						if (BuildMode::Developer && p->aheadTold != hit.ref)
							Log("pilot: %08X its lane ahead meets %08X at %.0f/%.0f/%.0f: the ground short of it %.0f, its top %.0f then %.0f, it steps %.1f, the cast's ground there %.0f, its ground taken afresh %u times, chord %u of %u from %.0f/%.0f/%.0f to %.0f/%.0f, its lane's height there %.0f, the ground found there %.0f, it stands at %.0f", vehicleID, hit.ref,
								hit.point.x, hit.point.y, hit.point.z, hit.metFloor, hit.metTop, hit.metTread, hit.metClimb, hit.metLine, hit.steps, k, chords, from.x, from.y, from.z, to.x, to.y, to.z, hit.end.z, at.z);
						p->aheadOwn = own + before + (std::min)(hit.swept, s - before);
						p->aheadRef = p->aheadTold = hit.ref;
					}
					break;
				}
				from = hit.end;
				p->lookClear = k == chords;
			}
		}
		//a static it has come up to is ahead no more
		if (p->aheadOwn <= own) p->aheadOwn = -1;
		//a static ahead on its lane a way round may be planned for is the planner's, a path that falls short of one costs nothing for it. one inside the approach to its road's end has the stop
		const bool planned = mayAsk && p->aheadOwn >= 0 && (course || road.length - p->aheadOwn > RoadSectionFollow::kLaneApproach);
		//each path costs what it stands off its lane, what it must beat the ridden one by, and what it leaves short of passing an oncoming ride on its right
		float cost[kPaths];
		for (int k = kShifts - aside; k <= kShifts + aside; ++k) {
			cost[k] = std::abs(k - kShifts) * kShiftStep + (k == p->shift ? 0.0f : kSwitchCost);
			for (UInt32 n = 0; n < oncomings; ++n) {
				const float s = (std::min)(length, oncoming[n].forward);
				const Lanes::Point here = point(k, s), back = point(k, s - kBerthStep);
				const float dx = here.x - back.x, dy = here.y - back.y, chord = (std::max)(1.0f, std::hypot(dx, dy));
				//how far the oncoming ride stands left of the path there
				const float left = ((oncoming[n].y - here.y) * dx - (oncoming[n].x - here.x) * dy) / chord;
				cost[k] += (std::max)(0.0f, body.halfWidth + oncoming[n].half + kPassGap - left) * kOncomingCost;
			}
		}
		//what is left between someone on foot and the body, tail to nose, s along a path
		auto gap = [&](int k, const WanderPeople::Body& one, float s) {
			const Lanes::Point nose = point(k, s + body.front), tail = s >= body.rear ? point(k, s - body.rear) : Lanes::Point{at.x - fx * (body.rear - s), at.y - fy * (body.rear - s), at.z};
			const float dx = nose.x - tail.x, dy = nose.y - tail.y, span = dx * dx + dy * dy;
			const float t = span > 0 ? std::clamp(((one.x - tail.x) * dx + (one.y - tail.y) * dy) / span, 0.0f, 1.0f) : 0.0f;
			return std::hypot(tail.x + dx * t - one.x, tail.y + dy * t - one.y) - body.halfWidth - one.radius;
		};
		//a path runs free no further than where it brings the body within its berth of someone on foot and nearer them than it stands
		auto berth = [&](int k, Swept& swept) {
			for (UInt32 n = 0; n < p->afoots; ++n) {
				const WanderPeople::Body& one = p->afoot[n];
				if (std::hypot(one.x - at.x, one.y - at.y) > swept.free + body.front + body.halfWidth + one.radius + kBerth) continue;
				const float now = gap(k, one, 0);
				for (float s = kBerthStep; s < swept.free + kBerthStep; s += kBerthStep) {
					const float nearer = gap(k, one, (std::min)(s, swept.free));
					if (nearer >= kBerth || nearer >= now - 1) continue;
					swept = {s - kBerthStep, one.ref, one.ref, Lanes::Point{one.x, one.y, one.z}, false, swept.passed, swept.passedBy};
					break;
				}
			}
		};
		auto sweep = [&](int k, Swept& swept) {
			const UInt32 chords = (std::max)(UInt32(1), UInt32(std::ceil(length / kChord)));
			Lanes::Point from = at;
			swept = {length};
			for (UInt32 c = 1; c <= chords; ++c) {
				const float before = length * (c - 1) / chords, s = length * c / chords;
				LaneSweep::Hit hit;
				++casts;
				if (!cast(c > 1 ? &from : nullptr, point(k, s), false, hit)) return false;
				if (!swept.passed) {
					swept.passed = hit.passed;
					swept.passedBy = hit.passedBy;
				}
				if (!hit.complete || hit.swept < Lanes::kFar) {
					if (BuildMode::Developer && hit.complete && hit.ref && !hit.person && !Lives(hit.ref) && p->sweptTold != hit.ref) {
						p->sweptTold = hit.ref;
						Log("pilot: %08X its path %d meets %08X at %.0f/%.0f/%.0f: the ground short of it %.0f, its top %.0f then %.0f, the cast's ground there %.0f, its ground taken afresh %u times, chord %u of %u from %.0f/%.0f/%.0f to %.0f/%.0f, it stands at %.0f/%.0f/%.0f", vehicleID, k - kShifts, hit.ref,
							hit.point.x, hit.point.y, hit.point.z, hit.metFloor, hit.metTop, hit.metTread, hit.metLine, hit.steps, c, chords, from.x, from.y, from.z, hit.end.x, hit.end.y, at.x, at.y, at.z);
					}
					swept = {before + (hit.complete ? (std::min)(hit.swept, s - before) : 0.0f), hit.ref, hit.person, hit.point, false, swept.passed, swept.passedBy};
					return true;
				}
				from = hit.end;
			}
			return true;
		};
		//where a path's own line leaves the navmesh stands furniture, a fence or a drop that its sweeps may not find
		auto floor = [&](int k, Swept& swept) {
			const double began = SpawnTiming::NowMs();
			Lanes::Point points[kFloorPoints];
			UInt32 count = 0;
			for (float s = 0; s <= length && count < kFloorPoints; s += LaneSweep::kFloorStep) points[count++] = point(k, s);
			const UInt32 met = LaneSweep::Floor(veh, points, count);
			floors += count;
			const float reach = (std::max)(0.0f, met * LaneSweep::kFloorStep - body.front);
			//an edge of the navmesh that runs along its road is met by a path alone, one that runs across it is met by its lane too, no further on than the path stands off its lane
			const bool beside = met < count && (laneOff >= lanes || met * LaneSweep::kFloorStep + std::hypot(points[met].x - laned[met].x, points[met].y - laned[met].y) <= vouched);
			if (beside && reach < swept.free) swept = {reach, 0, 0, points[met], true, swept.passed, swept.passedBy};
			floorMs += SpawnTiming::NowMs() - began;
		};
		const MineKeepOut::Mine* activeMines = nullptr;
		const UInt32 activeMineCount = MineHazards::Mines(activeMines);
		const UInt32 mineSpace = activeMineCount ? MineHazards::Space(veh->parentCell) : 0;
		auto mineGap = [&](int k, const MineKeepOut::Mine& mine, float s) {
			const Lanes::Point nose = point(k, s + body.front), tail = s >= body.rear ? point(k, s - body.rear) : Lanes::Point{at.x - fx * (body.rear - s), at.y - fy * (body.rear - s), at.z};
			const float dx = nose.x - tail.x, dy = nose.y - tail.y, span = dx * dx + dy * dy;
			const float t = span > 0 ? std::clamp(((mine.x - tail.x) * dx + (mine.y - tail.y) * dy) / span, 0.0f, 1.0f) : 0.0f;
			return std::hypot(tail.x + dx * t - mine.x, tail.y + dy * t - mine.y) - body.halfWidth - mine.radius;
		};
		auto mines = [&](int k, Swept& swept) {
			if (!mineSpace) return;
			for (UInt32 m = 0; m < activeMineCount; ++m) {
				const MineKeepOut::Mine& mine = activeMines[m];
				if (mine.space != mineSpace || !(mine.radius > 0) || std::fabs(mine.z - at.z) > mine.radius + MineKeepOut::kHeightGate) continue;
				if (std::hypot(mine.x - at.x, mine.y - at.y) > swept.free + body.front + body.halfWidth + mine.radius) continue;
				const float now = mineGap(k, mine, 0);
				for (float s = kBerthStep; s < swept.free + kBerthStep; s += kBerthStep) {
					const float nearer = mineGap(k, mine, (std::min)(s, swept.free));
					if (nearer >= 0 || nearer >= now - 1) continue;
					swept = {s - kBerthStep, mine.refID, 0, Lanes::Point{mine.x, mine.y, mine.z}, false, swept.passed, swept.passedBy};
					break;
				}
			}
		};
		Swept tried[kPaths];
		bool swept[kPaths] = {};
		auto run = [&](int k) {
			if (swept[k]) return true;
			if (!sweep(k, tried[k])) return false;
			berth(k, tried[k]);
			floor(k, tried[k]);
			mines(k, tried[k]);
			swept[k] = true;
			return true;
		};
		auto total = [&](int k) {
			return cost[k] + (planned && !tried[k].person && !Lives(tried[k].ref) ? 0.0f : (length - tried[k].free) * kBlockedCost);
		};
		const int previous = p->shift;
		if (!run(previous)) return stop();
		//the cheapest path of a frame that chooses, -1 while the one it rides runs clear between looks
		int cheapest = -1;
		if (looked || tried[previous].free < length) {
			//the paths in order of cost, each path's cost and what its sweep falls short by: the least, no path swept whose cost alone is more
			int order[kPaths];
			const int paths = 2 * aside + 1;
			for (int n = 0; n < paths; ++n) order[n] = kShifts - aside + n;
			std::sort(order, order + paths, [&](int a, int b) { return cost[a] < cost[b]; });
			int best = previous;
			for (int n = 0; n < paths && cost[order[n]] < total(best); ++n) {
				if (!run(order[n])) return stop();
				if (total(order[n]) < total(best)) best = order[n];
			}
			p->shift = best;
			cheapest = order[0];
		}
		const Swept ridden = tried[p->shift];
		//pursuit of the point a look ahead on the path it rides, the look drawn in where its road turns within it so the inside of a bend is cut by little
		//a mount turns by its rein and has no wheelbase to keep its look out by
		const float base = mount ? 0.0f : body.wheelbase, reach = Lanes::PursuitLook(signedSpeed, base);
		const float turn = Lanes::At(road, Lanes::Forward(road, direction, (std::min)(road.length, own + reach))).heading - station.heading;
		const Lanes::Point target = point(p->shift, (std::min)(length, Lanes::PursuitBendLook(reach, base, std::fabs(std::remainder(turn, 6.2831853f)))));
		const float steer = Lanes::PursuitSteer({at, heading}, target, body, signedSpeed);
		//the rein law reckons a mount's full rein at its walking turn rate, its gait turns it by a share of that
		p->steer = mount ? std::clamp(steer / MountTurnShare(config, units), -1.0f, 1.0f)
						 : p->steer + std::clamp(steer - p->steer, -Lanes::kSteerRate * dt, Lanes::kSteerRate * dt);
		float wanted = Lanes::StoppableSpeed(ridden.free - Lanes::kStandoff, braking);
		if (ridden.free >= length) wanted = (std::max)(wanted, std::fabs(signedSpeed) + kClearGain);
		//what its pace is held by, for its log
		const char* paced = ridden.free >= length ? "its path clear" : "what its path meets";
		auto ease = [&](float to, const char* by) {
			if (to >= wanted) return;
			wanted = to;
			paced = by;
		};
		//it has eased to its passing pace by the time it comes up to anyone on foot, not yet behind it, whom the path it rides passes within kEase of
		UInt32 easing = 0;
		for (UInt32 n = 0; n < p->afoots; ++n) {
			const WanderPeople::Body& one = p->afoot[n];
			if ((one.x - at.x) * fx + (one.y - at.y) * fy < -body.rear) continue;
			float least = kEase, where = 0;
			for (float s = 0; s <= (std::min)(ridden.free, length); s += kBerthStep) {
				const float left = gap(p->shift, one, s);
				if (left < least) {
					least = left;
					where = s;
				}
			}
			const float pass = std::hypot(cruise * kPassShare, Lanes::StoppableSpeed(where, braking));
			if (least < kEase && pass < wanted) {
				ease(pass, "someone on foot");
				easing = one.ref;
			}
		}
		ease(cruise, "its cruise");
		ease(Lanes::StoppableSpeed(road.length - own - Lanes::kArrival, braking), "its road's end");
		//it has eased for each bend of its road ahead by the time it reaches it: a wheeled ride to what its grip holds round it, a mount to the pace its circle fits it at
		for (float s = 0; s <= length; s += kBendStep) {
			const float ahead = Lanes::Forward(road, direction, (std::min)(road.length, own + s));
			//its way round was planned for the pace each stretch of it carries, its corners for the circle it turns at that pace. a trip's road carries the pace it was made for
			if (on.limits > 0) ease(std::hypot(Lanes::At(road, ahead).speedLimit * on.limits, Lanes::StoppableSpeed(s, braking)), course ? "its way's pace" : "its road's pace");
			const float bend = std::fabs(Lanes::Bend(road, ahead)) / (2 * Lanes::kBendChord);
			if (bend <= 1e-5f || (!mount && self.lateralAccel <= 0)) continue;
			const float round = mount ? MountFit(config, 1 / bend) / Lanes::kUnitsPerMetre : std::sqrt(self.lateralAccel / (bend * Lanes::kUnitsPerMetre));
			ease(std::hypot(round, Lanes::StoppableSpeed(s, braking)), "a bend");
		}
		//what stands on its road inside the approach to its end has the stop there: nothing is gone round by a way of its own, it comes as near as its paths let it and has arrived where it stands
		const bool atStop = !course && road.length - own <= RoadSectionFollow::kLaneApproach;
		//brought to a stand by a static or the navmesh's edge with no path of its own left to ride, a way round is asked
		const bool asking = mayAsk && !atStop && wanted <= .05f && ridden.free < length && !ridden.person && (ridden.floor || (ridden.ref && !Lives(ridden.ref)));
		drive(wanted);
		const bool stood = std::fabs(speed) < kStill;
		const bool arrived = road.length - own <= Lanes::kArrival + Lanes::kStandoff || (atStop && stood && wanted <= .05f && ridden.free < length);
		const bool heldByStatic = stood && wanted <= .05f && !arrived && !asking && !ridden.person && !Lives(ridden.ref);
		p->stood = heldByStatic ? p->stood + dt : 0;
		//seconds since it last got anywhere with nothing living in its way
		if (std::hypot(at.x - p->idleMark[0], at.y - p->idleMark[1]) > 100 || arrived || ridden.person || Lives(ridden.ref)) {
			p->idle = 0;
			p->idleMark[0] = at.x;
			p->idleMark[1] = at.y;
		} else p->idle += dt;
		if (p->stood >= kBackAfter) {
			p->stood = 0;
			const bool spot = std::hypot(at.x - p->backSpot[0], at.y - p->backSpot[1]) < kSpot;
			p->backs = spot ? p->backs + 1 : 1;
			if (!spot) {
				p->backSpot[0] = at.x;
				p->backSpot[1] = at.y;
			}
			const bool backing = !self.towing && p->backs <= kSpotBacks;
			if (backing) {
				p->back = kBack / (Lanes::kReversePace * Lanes::kUnitsPerMetre) + 2;
				p->backFrom[0] = at.x;
				p->backFrom[1] = at.y;
			}
			Log("pilot: %08X at %.0f, no path of %d runs clear of %08X, %s", vehicleID, own, 2 * aside + 1, ridden.ref, backing ? "backs" : "its backs at this spot spent");
		}
		report.blocker = stood && wanted <= .05f ? (ridden.person ? ridden.person : ridden.ref) : 0;
		report.stuck = p->idle >= kStuckAfter;
		report.clear = p->lookClear;
		report.arrived = arrived;
		if (planned) {
			//it rides on along its lane to where its way round starts while the way is sought
			const float anchor = std::clamp(p->aheadOwn - own - Lanes::kStandoff, 0.0f, kAnchorAhead), start = Lanes::Forward(road, direction, (std::min)(road.length, own + anchor));
			report.ask = true;
			report.askOn = p->aheadRef;
			report.askGap = p->aheadOwn - own - anchor;
			report.askTo = Lanes::Forward(road, direction, (std::min)(road.length, p->aheadOwn + kAskPast));
			report.askFrom = anchor > 0 ? Lanes::Place(road, start, Lanes::OwnAcross(direction, line(kShifts, start))) : at;
			report.askHeading = anchor > 0 ? Lanes::At(road, start).heading + (direction ? 3.14159265f : 0.0f) : heading;
		} else {
			report.ask = asking && stood;
			report.askOn = ridden.ref;
			report.askGap = ridden.free;
			report.askTo = Lanes::Forward(road, direction, (std::min)(road.length, own + ridden.free + kAskPast));
			report.askFrom = at;
			report.askHeading = heading;
			report.askAt = ridden.point;
		}
		if (TrafficDraw::Enabled()) {
			TrafficDraw::Centre(road, direction, own, 200, length + 300);
			for (int k = kShifts - aside; k <= kShifts + aside; ++k) {
				//a path it swept is drawn clear as far as it ran free and blocked from there, the one it rides over the rest
				const float open = swept[k] ? tried[k].free : length;
				const TrafficDraw::Tone tone = k == p->shift ? TrafficDraw::Tone::Chosen : swept[k] ? TrafficDraw::Tone::Clear
																									: TrafficDraw::Tone::Untried;
				for (int leg = 0; leg < kDrawLegs; ++leg) {
					const float from = length * leg / kDrawLegs, to = length * (leg + 1) / kDrawLegs;
					Lanes::Point a = point(k, from), b = point(k, to);
					a.z = b.z = at.z + kDrawLift;
					TrafficDraw::Line(a, b, from >= open ? TrafficDraw::Tone::Blocked : tone);
				}
			}
			TrafficDraw::Mark(Lanes::Point{target.x, target.y, at.z + kDrawLift}, TrafficDraw::Tone::Aim, "aim");
			if (report.ask) TrafficDraw::Mark(Lanes::Point{report.askFrom.x, report.askFrom.y, at.z + kDrawLift}, TrafficDraw::Tone::Aim, "way round from");
			if (ridden.free < length && ridden.floor) TrafficDraw::Mark(Lanes::Point{ridden.point.x, ridden.point.y, at.z + kDrawLift}, TrafficDraw::Tone::Blocked, "off the navmesh");
			else if (ridden.free < length && (ridden.ref || ridden.person)) TrafficDraw::Blocker(ridden.point, ridden.person ? ridden.person : ridden.ref);
			TrafficDraw::Say(TrafficDraw::At(at.x, at.y, at.z + kSayOver), "%08X v %.1f want %.1f steer %.2f path %d free %.0f/%.0f stood %.1f idle %.1f%s", vehicleID, signedSpeed,
				wanted, out.steer, p->shift - kShifts, ridden.free, length, p->stood, p->idle, asking ? " asking a way round" : "");
		}
		if constexpr (BuildMode::Developer) {
			if (mount && !p->probed) {
				//the shape its own character controller moves it by: proxy +0x30 its phantom, phantom +0x08 world, +0x10 shape
				p->probed = true;
				Actor* actor = static_cast<Actor*>(veh);
				auto* controller = actor->baseProcess ? actor->baseProcess->GetCharacterController() : nullptr;
				const UInt8* proxy = controller ? (const UInt8*)controller->refObject : nullptr;
				const UInt8* phantom = proxy ? *(const UInt8* const*)(proxy + 0x30) : nullptr;
				const UInt8* shape = phantom ? *(const UInt8* const*)(phantom + 0x10) : nullptr;
				if (shape) {
					const float* f = (const float*)shape;
					const float* t = (const float*)(phantom + 0xB0);
					Log("pilot: %08X controller %p proxy %p phantom %p vtbl %08X world %p, shape %p vtbl %08X words %08X %08X %08X radius %.4f, "
						"a %.4f %.4f %.4f %.4f b %.4f %.4f %.4f %.4f, phantom at %.3f %.3f %.3f rows %.2f %.2f %.2f / %.2f %.2f %.2f, ref at %.1f %.1f %.1f heading %.2f",
						vehicleID, controller, proxy, phantom, *(const UInt32*)phantom, *(void* const*)(phantom + 0x08), shape, *(const UInt32*)shape,
						*(const UInt32*)(shape + 4), *(const UInt32*)(shape + 8), *(const UInt32*)(shape + 0xC), f[4], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15],
						t[12], t[13], t[14], t[0], t[1], t[2], t[4], t[5], t[6], veh->position.x, veh->position.y, veh->position.z, heading);
				} else Log("pilot: %08X controller %p proxy %p phantom %p, no shape", vehicleID, controller, proxy, phantom);
			}
			p->said -= dt;
			//0 clear, 1 the navmesh's edge, 2 its body's sweep
			const UInt8 sense = ridden.free >= length ? 0 : ridden.floor ? 1
																		 : 2;
			const bool forced = cheapest >= 0 ? cheapest != p->shift : p->saidForced;
			if ((sense && (sense != p->saidSense || ridden.ref != p->saidRef)) || p->shift != previous) p->said = (std::min)(p->said, .1f);
			if (forced && !p->saidForced) p->said = 0;
			p->saidForced = forced;
			if (p->said <= 0) {
				p->said = 1;
				p->saidSense = sense;
				p->saidRef = ridden.ref;
				const char* by = ridden.person ? " person" : sense == 1 ? " navmesh edge" : sense == 2 ? " sweep" : "";
				const char* let = ridden.passedBy == 1 ? " climbed" : ridden.passedBy == 2 ? " peeled off" : ridden.passedBy == 3 ? " animal" : "";
				Log("pilot: %08X on %s way %u at %.0f of %.0f, %.0f across%s, v %.1f pace %.1f of %.1f held by %s, path %d of its lane and %d either side, free %.0f of %.0f, hit %08X%s, oncoming %u, "
					"casts %u, navmesh %u points in %.2f ms vouched %.0f, steer %.2f throttle %.2f brake %.2f half %.1f, "
					"cheapest path %d free %.0f hit %08X, easing past %08X, passed %08X%s, lane ahead %s %08X at %.0f",
					vehicleID, on.name, direction, own, road.length, station.across, located ? "" : " lost", signedSpeed, p->pace, cruise, paced,
					p->shift - kShifts, aside, ridden.free, length, ridden.ref, by,
					oncomings, casts, floors + lanes, floorMs, vouched, out.steer, out.throttle, out.brake, body.halfWidth,
					cheapest >= 0 ? cheapest - kShifts : 0, cheapest >= 0 && swept[cheapest] ? tried[cheapest].free : 0.0f, cheapest >= 0 && swept[cheapest] ? tried[cheapest].ref : 0, easing, ridden.passed, let,
					p->lookClear ? "clear" : p->aheadOwn < 0 ? "unsure"
						: planned                            ? "planned round"
															 : "not planned",
					p->aheadRef, p->aheadOwn);
			}
		}
		return true;
	}

	const char* Lay(const RoadSectionFollow::Route& from, Lanes::Road& road)
	{
		road = {};
		for (const RoadSectionFollow::Node& n : from.nodes) {
			Lanes::Node node;
			node.point = {n.point.x, n.point.y, n.point.z};
			node.left = node.right = n.halfWidth;
			node.heightTolerance = n.heightTolerance;
			node.speedLimit = n.speedLimit;
			node.passing = n.passing;
			road.nodes.push_back(node);
		}
		return Lanes::Prepare(road);
	}

	bool Controls(TESObjectREFR* veh, const Config& config, const RoadBinding& on, float along, float heading, float speed, float cruise, float dt, bool held,
		bool mayAsk, DriveActions& out, Report& report)
	{
		out = {};
		out.brake = 1;
		out.analogueSteer = true;
		report = {};
		report.along = along;
		if (!veh || !on.road || !on.road->ready) return false;
		Pilot* p = Own(veh->refID, on.serial);
		const double began = SpawnTiming::NowMs();
		const bool rode = p && Steer(veh, config, p, on, 0, along, heading, speed, cruise, dt, held, mayAsk, out, report);
		if constexpr (BuildMode::Developer) Cost(began);
		return rode;
	}

	bool Way(TESObjectREFR* veh, const Config& config, const RoadBinding& on, const RoadSectionFollow::Route& way, UInt32 laid, float heading, float speed,
		float cruise, float dt, bool held, bool mayAsk, DriveActions& out, Report& report)
	{
		out = {};
		out.brake = 1;
		out.analogueSteer = true;
		report = {};
		Pilot* p = veh && laid ? Own(veh->refID, on.serial) : nullptr;
		if (!p) return false;
		if (p->laid != laid) {
			p->laid = laid;
			p->wayAlong = 0;
			if (const char* why = Lay(way, p->way)) Log("pilot: %08X its way round of %u points is no road for it (%s), its follower rides it", p->vehicle, UInt32(way.nodes.size()), why);
		}
		report.along = p->wayAlong;
		const double began = SpawnTiming::NowMs();
		RoadBinding round = on;
		round.road = &p->way;
		round.name = "its way round";
		round.direction = 0;
		round.limits = 1;
		const bool rode = p->way.ready && Steer(veh, config, p, round, laid, p->wayAlong, heading, speed, cruise, dt, held, mayAsk, out, report);
		if constexpr (BuildMode::Developer) Cost(began);
		return rode;
	}

	void Forget(UInt32 vehicle)
	{
		for (Pilot& p : s_pilots)
			if (vehicle && p.vehicle == vehicle) p = {};
	}

	void Reset()
	{
		for (Pilot& p : s_pilots) p = {};
	}
}

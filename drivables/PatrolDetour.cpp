#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/PatrolDetour.h"
#include "drivables/ArcPilot.h"
#include "drivables/Config.h"
#include "drivables/DriveActions.h"
#include "drivables/JourneyContent.h"
#include "drivables/Log.h"
#include "drivables/RideContinuation.h"
#include "drivables/SceneApi.h"
#include "drivables/Traffic.h"
#include "drivables/Trailer.h"
#include "dynamics/DetourPlan.h"
#include "dynamics/DriverModel.h"
#include "src/RoadTrafficAccess.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Drivables::PatrolDetour {
	constexpr unsigned kFirst = RideDetour::kTripSlots, kRides = RideDetour::kPatrolSlots;
	constexpr const char* kWho = "patrol detour: ride";
	//own along between the points of the road a way round is sought on, how far of it is kept behind the ride and past the rejoin
	constexpr float kStep = 100, kBehind = DetourPlan::kBehind + kStep, kAhead = DetourPlan::kReach + 1200;
	//asks this near one another are one spot, and the searches a spot gets before its ladder answers it
	constexpr float kSpot = 300;
	constexpr unsigned kSpotTries = 3;
	//the strip a way comes back into keeps the body this far inside it either side
	constexpr float kStripMargin = 15;
	//m/s under which a ride on its way round stands, seconds stood before others plan round it, as a trip ride
	constexpr float kStoodSpeed = .5f, kStoodAfter = 5;
	//seconds unridden after which a ride on its way round has been taken off it
	constexpr float kTakenAfter = .5f;
	//seconds its pilot stands asking on its way round with no search begun before it is blocked there
	constexpr float kUnsoughtAfter = 30;

	struct Patrol {
		UInt32 vehicle = 0, serial = 0;
		UInt8 direction = 0;
		//its road from where it asked as the follower reads one, its points' own alongs beside them
		RoadSectionFollow::Route section;
		std::vector<float> own;
		//its body across, what it tows included, and whether it tows
		float halfWidth = 0;
		bool towing = false;
		//the own along its asks aim to rejoin at, where its last ask stood or what an ask under way aimed past, and the searches made there
		float goal = 0, triedAt = -1;
		unsigned tries = 0;
		//its way was refused short of this own along, the lanes' ladder answers there
		float refusedTo = -1;
		//seconds stood on its way round, the clock when it was last ridden on it, whether a search it asked for runs and whether it asked as it rolled on
		float stood = 0, seen = -1;
		bool pending = false, rolling = false;
		//asked by its pilot, its way sought again as its pilot asked for it
		bool piloted = false;
		//seconds its pilot has stood asking on its way round with no search under way
		float unsought = 0;
	};

	static Patrol s_patrols[kRides];
	//the seconds every frame so far took, and the frame under way
	static float s_clock = 0, s_step = 0;

	//seconds of frames gone by in which it was not ridden on its way round, the frame under way left out however long it took
	static float Unridden(const Patrol& p) { return s_clock - p.seen - s_step; }

	static unsigned SlotOf(const Patrol& p) { return kFirst + unsigned(&p - s_patrols); }

	static void Clear(Patrol& p, const char* why)
	{
		if (p.vehicle) RideDetour::Abandon(SlotOf(p), why);
		p = Patrol{};
	}

	static Patrol* Find(UInt32 vehicle)
	{
		for (Patrol& p : s_patrols)
			if (vehicle && p.vehicle == vehicle) return &p;
		return nullptr;
	}

	//its own entry for this binding, a stale one of an earlier binding forgotten
	static Patrol* Own(UInt32 vehicle, UInt32 serial, bool claim)
	{
		Patrol* p = Find(vehicle);
		if (p && p->serial != serial) Clear(*p, "bound afresh");
		if (p && p->vehicle) return p;
		if (!claim) return nullptr;
		for (Patrol& free : s_patrols)
			if (!free.vehicle) {
				free.vehicle = vehicle;
				free.serial = serial;
				return &free;
			}
		return nullptr;
	}

	//along the section its points' own alongs and stations run side by side, either read from the other
	static float Station(const Patrol& p, float own)
	{
		const auto& d = p.section.distance;
		if (p.own.size() < 2 || d.size() != p.own.size()) return -1;
		for (size_t i = 0; i + 1 < p.own.size(); ++i)
			if (own <= p.own[i + 1] || i + 2 == p.own.size()) {
				const float t = std::clamp((own - p.own[i]) / (std::max)(1.0f, p.own[i + 1] - p.own[i]), 0.0f, 1.0f);
				return d[i] + (d[i + 1] - d[i]) * t;
			}
		return -1;
	}

	static float OwnAt(const Patrol& p, float station)
	{
		const auto& d = p.section.distance;
		if (p.own.size() < 2 || d.size() != p.own.size()) return -1;
		for (size_t i = 0; i + 1 < d.size(); ++i)
			if (station <= d[i + 1] || i + 2 == d.size()) {
				const float t = std::clamp((station - d[i]) / (std::max)(1.0f, d[i + 1] - d[i]), 0.0f, 1.0f);
				return p.own[i] + (p.own[i + 1] - p.own[i]) * t;
			}
		return -1;
	}

	//its lane from behind it to past the rejoin, each point on its lane line and the strip about it its own half of the road
	static bool Lay(Patrol& p, const Lanes::Road& road, float from, float to, float cruise, bool mount, float fixed)
	{
		const float lo = std::clamp(from, 0.0f, road.length), hi = std::clamp(to, 0.0f, road.length);
		const unsigned legs = (std::max)(1u, unsigned(std::ceil((hi - lo) / kStep)));
		const Lanes::Kind kind = Lanes::KindOf(p.halfWidth, mount, p.towing);
		p.section.nodes.clear();
		p.own.clear();
		for (unsigned k = 0; k <= legs; ++k) {
			const float o = lo + (hi - lo) * float(k) / float(legs), along = Lanes::Forward(road, p.direction, o);
			const float lane = fixed > 0 ? Lanes::LaneRight(road, along, p.direction, p.halfWidth, fixed) : Lanes::KeepRight(road, along, p.direction, p.halfWidth, kind);
			const auto next = std::upper_bound(road.along.begin(), road.along.end(), along);
			const size_t i = (std::min)(road.nodes.size() - 1, size_t(next - road.along.begin()) - (next != road.along.begin()));
			const Lanes::Point at = Lanes::Place(road, along, Lanes::OwnAcross(p.direction, lane));
			RoadSectionFollow::Node node;
			node.point = {at.x, at.y, at.z};
			node.halfWidth = std::clamp((std::max)(p.halfWidth + kStripMargin, lane - Lanes::kCentreKeep), 40.0f, 1000.0f);
			node.heightTolerance = std::clamp(road.nodes[i].heightTolerance, 5.0f, 150.0f);
			node.speedLimit = std::clamp(cruise, 1.0f, 50.0f);
			p.section.nodes.push_back(node);
			p.own.push_back(o);
		}
		return !RoadSectionFollow::Prepare(p.section);
	}

	bool MayAsk(UInt32 vehicle, UInt32 serial, float own)
	{
		if (!JourneyContent::Population().detours) return false;
		const Patrol* p = Find(vehicle);
		if (!p || p->serial != serial) {
			for (const Patrol& free : s_patrols)
				if (!free.vehicle) return true;
			return p != nullptr;
		}
		return !(p->refusedTo >= 0 && own < p->refusedTo);
	}

	void Ask(TESObjectREFR* vehicle, const Config& config, const RoadBinding& lane, const LaneRuntime::Outcome& asked, float heading, float cruise, float keep,
		bool piloted, const Lanes::Point* from)
	{
		if (!vehicle || !asked.ask || !lane.road || !lane.road->ready || !JourneyContent::Population().detours) return;
		const Lanes::Road& road = *lane.road;
		Patrol* p = Own(vehicle->refID, lane.serial, true);
		const unsigned slot = p ? SlotOf(*p) : RideDetour::kSlots;
		if (!p || RideDetour::Busy(slot, p->vehicle) || RideDetour::Way(slot, p->vehicle)) return;
		const float own = Lanes::Own(road, lane.direction, asked.along), goal = Lanes::Own(road, lane.direction, asked.askTo);
		if (p->refusedTo >= 0 && own < p->refusedTo) return;
		p->direction = lane.direction;
		p->halfWidth = RoadTrafficAccess::HalfWidth(vehicle->refID, config);
		p->towing = Trailer::TrailerOf(vehicle->refID) != 0;
		p->piloted = piloted;
		//asks from its lane ahead as it comes on aim past the same thing, one spot however far it has come
		const float spot = from ? goal : own;
		if (std::fabs(spot - p->triedAt) > kSpot) p->tries = 0;
		p->triedAt = spot;
		p->goal = (std::max)(goal, own + kSpot);
		//an ask no search starts for is a try spent, the spot never holds a ride with nothing sought
		auto unsought = [&](const char* why) {
			if (++p->tries < kSpotTries) return;
			p->refusedTo = p->goal;
			Log("%s %08X refused short of %.0f, %s, the lanes' ladder answers there", kWho, p->vehicle, p->goal, why);
		};
		if (!(goal > own) || !Lay(*p, road, own - kBehind, goal + kAhead, cruise, config.livingMount != 0, keep)) return unsought("no road to rejoin");
		RideDetour::Request request;
		request.want = RideDetour::Want::Held;
		request.progress = Station(*p, own);
		request.goal = Station(*p, goal);
		request.heading = heading;
		request.solid = (std::max)(0.0f, asked.askGap);
		request.halfWidth = p->halfWidth;
		request.towing = p->towing;
		request.piloted = piloted;
		const float lead = from ? std::hypot(from->x - vehicle->position.x, from->y - vehicle->position.y) : 0.0f;
		request.rolling = lead > RideDetour::kStartDrift;
		if (request.rolling) request.start = {from->x, from->y, from->z};
		RideDetour::Seek(slot, kWho, vehicle, Traffic::RiderOfRide(vehicle->refID), config, p->section, request);
		if (!RideDetour::Seeking(slot, p->vehicle)) return unsought("no search could start");
		++p->tries;
		p->pending = true;
		p->rolling = request.rolling;
		if (request.rolling)
			Log("%s %08X on %s way %u rolling at %.0f, its way from %.0f on, no line past %08X %.0f on from there, try %u of %u to rejoin at %.0f, its road from %.0f", kWho,
				p->vehicle, lane.name, lane.direction, own, lead, asked.askOn, asked.askGap, p->tries, kSpotTries, goal, p->own.front());
		else
			Log("%s %08X on %s way %u stood at %.0f with no line past %08X %.0f ahead, try %u of %u to rejoin at %.0f, its road from %.0f", kWho, p->vehicle,
				lane.name, lane.direction, own, asked.askOn, asked.askGap, p->tries, kSpotTries, goal, p->own.front());
	}

	//a search it asked for that ended without a way: refused there, or its tries at the spot spent, leaves the spot to the ladder
	static void Settled(Patrol& p)
	{
		const unsigned slot = SlotOf(p);
		if (!p.pending || RideDetour::Seeking(slot, p.vehicle)) return;
		p.pending = false;
		if (RideDetour::Way(slot, p.vehicle)) return;
		const bool refused = RideDetour::Refused(slot, p.vehicle);
		if (!refused && p.tries < kSpotTries) return;
		p.refusedTo = p.goal;
		Log("%s %08X refused short of %.0f, %s, the lanes' ladder answers there", kWho, p.vehicle, p.goal, refused ? "no way round" : "its tries spent");
	}

	bool Seeking(UInt32 vehicle)
	{
		Patrol* p = Find(vehicle);
		if (!p) return false;
		Settled(*p);
		return RideDetour::Seeking(SlotOf(*p), vehicle);
	}

	void Drop(UInt32 vehicle, const char* why)
	{
		Patrol* p = Find(vehicle);
		if (p && p->pending && p->rolling && RideDetour::Seeking(SlotOf(*p), vehicle)) RideDetour::Abandon(SlotOf(*p), why);
	}

	bool Ride(TESObjectREFR* vehicle, const Config& config, const RoadBinding& lane, float heading, float speed, float cruise, float dt, bool held,
		DriveActions& out, RideDetour::Leg& leg, float& own)
	{
		Patrol* p = vehicle ? Own(vehicle->refID, lane.serial, false) : nullptr;
		if (!p) return false;
		Settled(*p);
		const unsigned slot = SlotOf(*p);
		RideDetour::Detour* detour = RideDetour::Way(slot, p->vehicle);
		if (!detour) return false;
		//taken off its way by a fight or anything else that drove it a while, it goes back to its lanes from where it stands
		out = {};
		out.analogueSteer = true;
		out.brake = 1;
		own = -1;
		if (p->seen >= 0 && Unridden(*p) > kTakenAfter) {
			RideDetour::Abandon(slot, "taken off its way round");
			p->seen = -1;
			leg = RideDetour::Leg::Lost;
			return true;
		}
		p->seen = s_clock;
		const UInt32 vehicleID = p->vehicle, rider = Traffic::RiderOfRide(vehicleID);
		const auto continuation = RideContinuation::Capture();
		auto current = [&] {
			return RideContinuation::Current(continuation) && lane.Current(vehicleID) && LookupForm(vehicleID) == vehicle && Find(vehicleID) == p
				&& RideDetour::Way(slot, vehicleID) == detour;
		};
		leg = RideDetour::Leg::Riding;
		RoadSectionFollow::State state = detour->state;
		JourneyNavigation::Trace trace;
		RoadSectionFollow::Command command;
		ArcPilot::Report report;
		//its pilot rides its way round forwards as it rides its road, the follower backs it and rides any other
		bool pilots = p->piloted && !detour->backing && ArcPilot::Enabled();
		if (pilots) {
			DriveActions driven;
			pilots = ArcPilot::Way(vehicle, config, lane, detour->route, detour->laid, heading, speed, cruise, dt, held, JourneyContent::Population().detours, driven, report);
			if (!current()) return true;
			if (pilots) {
				state.progress = report.along;
				state.phase = RoadSectionFollow::Phase::Driving;
				trace.at = {vehicle->position.x, vehicle->position.y, vehicle->position.z};
				trace.rejection = report.lost ? "off its way round" : "";
				command.throttle = driven.throttle;
				command.brake = driven.brake;
				command.steer = driven.steer;
				command.pace = driven.pace;
				command.reverse = driven.reverse;
			}
		}
		if (!pilots) {
			command = JourneyNavigation::Controls(detour->route, state, vehicle, rider, config, heading, speed, dt, held, &trace, cruise);
			if (!current()) return true;
		}
		float main = detour->leave;
		leg = RideDetour::Follow(slot, state, trace, heading, dt, main);
		//held, beside or facing away on its way round it seeks a way again from where it stands, its pilot when it has pulled up short of what no path of its own passes
		if (leg == RideDetour::Leg::Riding && RideDetour::Way(slot, vehicleID) == detour && JourneyContent::Population().detours) {
			const auto want = !pilots ? RideDetour::Wants(slot, vehicleID, config, detour->route, state, trace, held, heading, speed, dt)
				: !report.ask         ? RideDetour::Want::None
				: report.askOn        ? RideDetour::Want::Held
									  : RideDetour::Want::Stalled;
			if (want != RideDetour::Want::None) {
				RideDetour::Request request = pilots ? RideDetour::Request{} : RideDetour::Following(want, main, trace, heading);
				if (pilots) {
					request.want = want;
					request.progress = main;
					request.heading = heading;
					request.goal = detour->goal;
					request.solid = report.askGap;
					request.struck = report.askOn;
					request.contact = {report.askAt.x, report.askAt.y, report.askAt.z};
				}
				request.halfWidth = p->halfWidth;
				request.towing = p->towing;
				request.piloted = p->piloted;
				RideDetour::Seek(slot, kWho, vehicle, rider, config, p->section, request);
				if (!current()) return true;
			}
		}
		//its pilot pulled up on its way round with no search for it, at once where one could have begun and after a while where none could, is blocked there
		const bool unsought = pilots && leg == RideDetour::Leg::Riding && report.ask && !RideDetour::Seeking(slot, vehicleID);
		p->unsought = unsought ? p->unsought + dt : 0;
		if (unsought && (!RideDetour::Busy(slot, vehicleID) || p->unsought >= kUnsoughtAfter)) {
			RideDetour::Abandon(slot, "blocked on the way round");
			leg = RideDetour::Leg::Blocked;
		}
		own = OwnAt(*p, main);
		const RideDetour::Detour* way = RideDetour::Way(slot, vehicleID);
		if (leg == RideDetour::Leg::Riding && way && way->backing) {
			command.throttle = command.brake = 0;
			command.steer = way->steer;
			command.reverse = std::clamp((RoadSectionFollow::kBackPace - std::fabs(speed)) * 2, 0.0f, 1.0f);
		}
		const bool seeking = RideDetour::Seeking(slot, vehicleID);
		if (seeking) {
			command.throttle = command.steer = command.reverse = 0;
			command.brake = 1;
		}
		p->stood = leg == RideDetour::Leg::Riding && std::fabs(speed) < kStoodSpeed && !seeking ? p->stood + dt : 0;
		if (leg == RideDetour::Leg::Rejoined)
			Log("%s %08X rejoined %s way %u at %.0f, re-seated on its lanes", kWho, vehicleID, lane.name, p->direction, own);
		else if (leg != RideDetour::Leg::Riding) {
			//blocked on its way round, or lost from it with the spot's tries spent, the spot is the ladder's
			if (leg == RideDetour::Leg::Blocked || p->tries >= kSpotTries) p->refusedTo = p->goal;
			Log("%s %08X back on its lanes at %.0f off its way round%s", kWho, vehicleID, own, p->refusedTo >= 0 ? ", the lanes' ladder answers there" : "");
		}
		if (leg != RideDetour::Leg::Riding) p->seen = -1;
		out.throttle = command.throttle;
		out.brake = command.brake;
		out.steer = command.steer;
		out.pace = command.pace;
		out.reverse = command.reverse;
		return true;
	}

	bool Away(UInt32 vehicle)
	{
		const Patrol* p = Find(vehicle);
		return p && p->seen >= 0 && Unridden(*p) <= kTakenAfter && RideDetour::Way(SlotOf(*p), vehicle);
	}

	bool Stood(UInt32 vehicle)
	{
		const Patrol* p = Find(vehicle);
		return p && Away(vehicle) && p->stood >= kStoodAfter;
	}

	void Forget(UInt32 vehicle, const char* why)
	{
		if (Patrol* p = Find(vehicle)) Clear(*p, why);
	}

	void Update(float dt)
	{
		s_clock += dt;
		s_step = dt;
		RideDetour::Settle(dt);
	}

	void Reset()
	{
		RideDetour::Release(kFirst, kRides);
		for (Patrol& p : s_patrols) p = Patrol{};
		s_clock = s_step = 0;
	}
}

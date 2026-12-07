#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/JourneyPilot.h"
#include "drivables/ArcPilot.h"
#include "drivables/Config.h"
#include "drivables/DriveActions.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/JourneyContent.h"
#include "drivables/Log.h"
#include "drivables/PatrolDetour.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include "dynamics/RoadCorridor.h"
#include "src/RoadTrafficAccess.h"
#include <algorithm>
#include <cmath>

namespace Drivables::JourneyPilot {
	constexpr UInt32 kRides = 16;
	//the ground under its lane is read every this many seconds, this far on and what it takes to stop. held there this long its road is blocked
	constexpr float kEdgeEvery = .25f, kEdgeAhead = 600, kEdgeBlocked = 20;
	//m/s under which a ride at its road's end has arrived
	constexpr float kArrivedSpeed = .3f;

	struct Ride {
		UInt32 vehicle = 0, serial = 0, trip = 0;
		UInt8 direction = 0;
		//seconds to its next read of the ground ahead, whether the last found none and how long it has been held for that
		float edgeIn = 0, edgeFor = 0;
		bool edge = false;
	};

	static Ride s_rides[kRides];
	static UInt32 s_serial = 0;

	static Ride* Find(UInt32 vehicle)
	{
		for (Ride& r : s_rides)
			if (vehicle && r.vehicle == vehicle) return &r;
		return nullptr;
	}

	static UInt32 Serial(UInt32 vehicle)
	{
		const Ride* r = Find(vehicle);
		return r ? r->serial : 0;
	}

	void Forget(UInt32 vehicle, const char* why)
	{
		Ride* r = Find(vehicle);
		if (!r) return;
		PatrolDetour::Forget(vehicle, why);
		ArcPilot::Forget(vehicle);
		*r = {};
	}

	void Reset()
	{
		for (Ride& r : s_rides)
			if (r.vehicle) Forget(r.vehicle, "journeys reset");
	}

	//its entry for this road of this trip, one for another road forgotten and made afresh
	static Ride* Own(UInt32 vehicle, UInt32 trip, UInt8 direction)
	{
		Ride* r = Find(vehicle);
		if (r && r->trip == trip && r->direction == direction) return r;
		if (r) Forget(vehicle, "its road changed");
		for (Ride& free : s_rides)
			if (!free.vehicle) {
				if (!++s_serial) ++s_serial;
				free.vehicle = vehicle;
				free.serial = s_serial;
				free.trip = trip;
				free.direction = direction;
				return &free;
			}
		return nullptr;
	}

	//the trip's road as lanes, laid when first ridden
	static const Lanes::Road* Laned(const JourneyContent::Trip& trip, UInt8 direction)
	{
		auto& laned = trip.lanes[direction];
		if (!laned.tried) {
			laned.tried = true;
			if (const char* why = ArcPilot::Lay(trip.roads[direction], laned.road))
				Log("journey pilot: %s way %u is no road for the pilot (%s), its follower rides it", trip.name.c_str(), direction, why);
		}
		return laned.road.ready ? &laned.road : nullptr;
	}

	bool Controls(TESObjectREFR* veh, const Config& config, const JourneyContent::Trip& trip, UInt8 direction, float progress, float heading, float speed,
		float cruise, float dt, bool held, DriveActions& out, Frame& frame)
	{
		frame = {};
		frame.progress = progress;
		const UInt32 vehicleID = veh ? veh->refID : 0;
		const Lanes::Road* road = vehicleID && direction < 2 && ArcPilot::Enabled() ? Laned(trip, direction) : nullptr;
		Ride* r = road ? Own(vehicleID, trip.index, direction) : nullptr;
		if (!r) {
			Forget(vehicleID, "its follower rides it");
			return false;
		}
		const UInt32 serial = r->serial;
		const RoadBinding on{road, trip.name.c_str(), 0, serial, Serial, trip.cruise > 0 ? cruise / trip.cruise : 1.0f};
		const auto continuation = RideContinuation::Capture();
		auto gone = [&] {
			r = Find(vehicleID);
			if (RideContinuation::Current(continuation) && r && r->serial == serial && LookupForm(vehicleID) == veh) return false;
			out = {};
			out.brake = 1;
			out.analogueSteer = true;
			return true;
		};
		const float pace = std::isfinite(cruise) ? std::clamp(cruise, 0.0f, 50.0f) : 4.0f;
		RideDetour::Leg leg = RideDetour::Leg::Riding;
		float own = -1;
		const bool away = PatrolDetour::Ride(veh, config, on, heading, speed, pace, dt, held, out, leg, own);
		if (gone()) return true;
		if (away) {
			if (own >= 0) frame.progress = Lanes::Forward(*road, 0, own);
			if (leg == RideDetour::Leg::Blocked) frame.phase = RoadSectionFollow::Phase::Blocked;
			frame.searching = PatrolDetour::Seeking(vehicleID);
			r->edge = false;
			r->edgeIn = r->edgeFor = 0;
			return true;
		}
		//the lanes are laid point for point on the trip's road and measure it as its follower does, a station on the one is an along on the other
		const float along = progress;
		//a body's sweep runs clear over no ground at all: where none lies under its lane a stop's length on is the end of what is loaded, it is held short of it
		if ((r->edgeIn -= dt) <= 0) {
			r->edgeIn = kEdgeEvery;
			const float there = (std::min)(road->length, along + kEdgeAhead + speed * speed * Lanes::kUnitsPerMetre / 6);
			const Lanes::Point at = Lanes::Place(*road, there, Lanes::LaneRight(*road, there, 0, RoadTrafficAccess::HalfWidth(vehicleID, config), ArcPilot::kLane));
			GroundProbePolicy policy;
			policy.above = 160;
			policy.below = 240;
			policy.ignoreWater = true;
			float floor = 0;
			UInt32 owner = 0;
			const bool ground = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(), {NiVector3(at.x, at.y, at.z), VehicleFilterInfo(veh, 37), veh, nullptr, &policy},
				{&floor, nullptr, nullptr, &owner, nullptr, nullptr});
			if (gone()) return true;
			r->edge = !ground && !owner;
		}
		r->edgeFor = r->edge ? r->edgeFor + dt : 0;
		frame.edge = r->edge;
		ArcPilot::Report report;
		const bool mayAsk = PatrolDetour::MayAsk(vehicleID, serial, Lanes::Own(*road, 0, along));
		if (!ArcPilot::Controls(veh, config, on, along, heading, speed, pace, dt, held || r->edge, mayAsk, out, report)) {
			if (!gone()) Forget(vehicleID, "its follower rides it");
			return false;
		}
		if (gone()) return true;
		frame.progress = report.along;
		frame.blocker = report.blocker;
		//a static on its lane ahead, or one it pulled up short of, is asked a way round as a patrol ride's is
		if (report.ask) {
			frame.askOn = report.askOn;
			LaneRuntime::Outcome asked;
			asked.ask = true;
			asked.along = report.along;
			asked.askOn = report.askOn;
			asked.askGap = report.askGap;
			asked.askTo = report.askTo;
			PatrolDetour::Ask(veh, config, on, asked, report.askHeading, pace, ArcPilot::kLane, true, &report.askFrom);
			if (gone()) return true;
		}
		if (report.clear) PatrolDetour::Drop(vehicleID, "its lane ahead runs clear");
		frame.searching = PatrolDetour::Seeking(vehicleID);
		//stood long with nothing living in its way, no way round sought and none left to ask for, or held long where the ground ends, its road is blocked
		if (report.arrived) {
			if (std::fabs(speed) < kArrivedSpeed) frame.phase = RoadSectionFollow::Phase::Arrived;
		} else if (r->edgeFor >= kEdgeBlocked
			|| (report.stuck && !frame.searching && !(report.ask && PatrolDetour::MayAsk(vehicleID, serial, Lanes::Own(*road, 0, report.along)))))
			frame.phase = RoadSectionFollow::Phase::Blocked;
		return true;
	}
}

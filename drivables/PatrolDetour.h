#pragma once
#include "drivables/LaneRuntime.h"
#include "drivables/RideDetour.h"
#include "drivables/RoadBinding.h"

class TESObjectREFR;

namespace Drivables {
	struct Config;
	struct DriveActions;
}

//a ride bound to a road, a patrol's or a piloted trip's, that finds no line past a static asks the ride detour service for a way round, a way refused leaves the spot to its binder
namespace Drivables::PatrolDetour {
	//a way round may be asked for this bound ride at its own along: ways are planned, a slot is free and none was refused here
	bool MayAsk(UInt32 vehicle, UInt32 serial, float own);
	//seeks the way from where the ride stands back onto its lane at the ask's rejoin, its lane the given way right of the centre line when one is given.
	//piloted: its pilot asks, the way's legs are tested as the pilot tests its paths. from: where on its lane ahead its way starts, heading its lane's way there
	void Ask(TESObjectREFR* vehicle, const Config& config, const RoadBinding& lane, const LaneRuntime::Outcome& asked, float heading, float cruise,
		float keep = 0, bool piloted = false, const Lanes::Point* from = nullptr);
	//its way round is being sought, it stands unless it asked as it rolled on
	bool Seeking(UInt32 vehicle);
	//a search it asked for as it rolled on ends, what it was asked about no longer ahead
	void Drop(UInt32 vehicle, const char* why);
	//drives a ride on its way round, false when the lanes drive it. own is its own along on its road in step with the way
	bool Ride(TESObjectREFR* vehicle, const Config& config, const RoadBinding& lane, float heading, float speed, float cruise, float dt, bool held,
		DriveActions& out, RideDetour::Leg& leg, float& own);
	//on its way round and ridden on it a moment ago
	bool Away(UInt32 vehicle);
	//on its way round and stood long enough for any other ride to plan round it
	bool Stood(UInt32 vehicle);
	//its way round, its search and any refusal end: bound afresh, put back, turned round or unbound
	void Forget(UInt32 vehicle, const char* why);
	//once a frame before any ride drives, ticks the service unless a trip has
	void Update(float dt);
	void Reset();
}

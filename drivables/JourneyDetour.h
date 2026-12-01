#pragma once
#include "RideDetour.h"

//a trip rider its follower cannot get past asks the ride detour service for a way round back onto the trip's road, its slot its journey's
namespace Drivables::JourneyDetour {
	using RideDetour::Detour;
	using RideDetour::kBackPoints;
	using RideDetour::Leg;
	using RideDetour::Want;

	bool Enabled();
	//what the follower's state on the road it follows, the trip's or its way round, asks for after this frame, the slot keeps how long the ride has stood
	Want Wanted(unsigned slot, unsigned vehicle, const Config& config, const RoadSectionFollow::Route& road, const RoadSectionFollow::State& state,
		const JourneyNavigation::Trace& trace, bool held, float heading, float speed, float dt);
	//queues the search for this ride when it wants one, its interval has passed and no other search is running. progress is its place on the trip's road,
	//on its way round the search is made again from where it stands
	void Ask(unsigned slot, Want want, TESObjectREFR* vehicle, unsigned rider, const Config& config, const RoadSectionFollow::Route& road,
		float progress, const JourneyNavigation::Trace& trace, float heading);
	//carries the search on within this frame's budget, main thread outside the ride's own drive step
	void Update(float dt);
	//this ride's way round is being sought, it stands where the search began
	bool Searching(unsigned slot, unsigned vehicle);
	//why this ride asked for the search running or the way round it is on, empty when neither
	const char* Asked(unsigned slot, unsigned vehicle);
	//the way round this ride is on, null while its road steers it
	Detour* Route(unsigned slot, unsigned vehicle);
	//keeps the follower's state after a frame on the way round, main is where that puts the ride on the trip's road
	Leg Advance(unsigned slot, const RoadSectionFollow::State& state, const JourneyNavigation::Trace& trace, float heading, float dt, float& main);
	//the ride's way round and any search for it end
	void Drop(unsigned slot, const char* why);
	void Reset();
}

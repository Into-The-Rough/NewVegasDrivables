#pragma once
#include "dynamics/RoadSectionFollow.h"
#include "JourneyNavigation.h"

class TESObjectREFR;

namespace Drivables {
	struct Config;
}

//one search at a time for a way round over open ground, swept with the ride's body and ridden as a road of its own. trips and patrols each own a range of slots
namespace Drivables::RideDetour {
	constexpr unsigned kTripSlots = 16, kPatrolSlots = 16, kSlots = kTripSlots + kPatrolSlots;

	enum class Want : unsigned char {
		None,
		//stood behind a thing its own side and verge searches found no way past
		Held,
		//stood with no frame on its road, knocked or stopped beside the strip
		Beside,
		//a ride with a turning circle stood facing away from the road it follows
		Astern,
		//a ride meaning to move along a lane it reads gets nowhere, whatever stops it goes unsensed
		Stalled
	};
	//what a frame on the way round came to
	enum class Leg : unsigned char {
		Riding,
		Rejoined,
		Blocked,
		Lost
	};

	//points a wheeled ride backs through before it rides on forwards
	constexpr unsigned kBackPoints = 64;
	//a ride further than this from where its way starts, or from its line there, is no longer where its way starts
	constexpr float kStartDrift = 25;

	struct Detour {
		RoadSectionFollow::Route route;
		RoadSectionFollow::State state;
		//where on the road it left it leaves it and comes back, and the way round's own station of that join
		float leave = 0, join = 0, joinAt = 0;
		//the station on the road its search aimed for, a search made again from the way round keeps it
		float goal = 0;
		//seconds its follower has had no frame on it
		float lost = 0;
		//where a wheeled ride stood when its way was found and the points it backs through from there in order, the next of them
		RoadSectionFollow::Point backFrom, back[kBackPoints];
		unsigned backs = 0, backAt = 0;
		//seconds spent backing and allowed for it, the steer it backs with, the ride's heading on its last frame
		float backed = 0, backTime = 0, steer = 0, heading = 0;
		unsigned vehicle = 0;
		//which way round this is of all that were ever built, never 0
		unsigned laid = 0;
		//planned: the points carry a reverse opening the search laid, stopped: something stands behind the ride while it backs
		bool active = false, announced = false, backing = false, planned = false, stopped = false;
	};

	//what a way round is asked for, stations along the road it is asked on
	struct Request {
		Want want = Want::None;
		float progress = 0, heading = 0;
		//its way comes back onto the road at least this far along, a search made again from the way round keeps the first one's
		float goal = 0;
		//how far ahead what holds it stands, 0 where nothing named stands there
		float solid = 0;
		//half its body across, what it tows included, 0 for its profile's
		float halfWidth = 0;
		//a ridden mount standing in its way and the radius of its bounds, none at radius 0
		RoadSectionFollow::Point standing;
		float standingRadius = 0;
		//what its follower struck and where, none at 0
		unsigned struck = 0;
		RoadSectionFollow::Point contact;
		//a body towed behind it, it never backs
		bool towing = false;
		//asked by its pilot: each leg of its way is tested as the pilot tests its own paths
		bool piloted = false;
		//asked as it rolls on: its way starts at start on its lane ahead, the ride rides on there while it is sought and never backs
		bool rolling = false;
		RoadSectionFollow::Point start;
	};

	//what the follower's state on the road it follows, its own or its way round, asks for after this frame, the slot keeps how long the ride has stood
	Want Wants(unsigned slot, unsigned vehicle, const Config& config, const RoadSectionFollow::Route& road, const RoadSectionFollow::State& state,
		const JourneyNavigation::Trace& trace, bool held, float heading, float speed, float dt);
	//the request a follower's frame makes at this place on the road it was asked on
	Request Following(Want want, float progress, const JourneyNavigation::Trace& trace, float heading);
	//starts the search when its interval has passed and no other runs, who heads its log lines. on its way round it is made again from where it stands
	void Seek(unsigned slot, const char* who, TESObjectREFR* vehicle, unsigned rider, const Config& config, const RoadSectionFollow::Route& road,
		const Request& request);
	//carries the search on within this frame's budget, main thread outside the ride's own drive step
	void Tick(float dt);
	//ticks once a frame, after every consumer, unless one has this frame already
	void Settle(float dt);
	//this ride's way round is being sought, it stands where the search began
	bool Seeking(unsigned slot, unsigned vehicle);
	//no search for this ride could start now: one runs, or its interval since its last has not passed
	bool Busy(unsigned slot, unsigned vehicle);
	//this ride's last search ended with no way there, not for want of a reading
	bool Refused(unsigned slot, unsigned vehicle);
	//why this ride asked for the search running or the way round it is on, empty when neither
	const char* Why(unsigned slot, unsigned vehicle);
	//the way round this ride is on, null while its road steers it
	Detour* Way(unsigned slot, unsigned vehicle);
	//keeps the follower's state after a frame on the way round, main is where that puts the ride on the road it left
	Leg Follow(unsigned slot, const RoadSectionFollow::State& state, const JourneyNavigation::Trace& trace, float heading, float dt, float& main);
	//every way round a ride is on now, for the developer view
	unsigned Ways(const Detour** out, unsigned max);
	//the ride's way round and any search for it end
	void Abandon(unsigned slot, const char* why);
	//every ride of these slots is forgotten
	void Release(unsigned first, unsigned count);
}

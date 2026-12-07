#pragma once
#include "dynamics/RoadSectionFollow.h"

class TESObjectREFR;

namespace Drivables {
	struct Config;
	struct DriveActions;
}

namespace Drivables::JourneyContent {
	struct Trip;
}

//a trip ride on its road as the pilot rides a patrol road: the trip's road laid as lanes, its ways round asked and ridden as a patrol ride's are
namespace Drivables::JourneyPilot {
	struct Frame {
		//its station on the trip's road
		float progress = 0;
		RoadSectionFollow::Phase phase = RoadSectionFollow::Phase::Driving;
		//what it stands behind, 0 when it moves
		UInt32 blocker = 0;
		//a static on its lane ahead that asked for a way round
		UInt32 askOn = 0;
		//its way round is sought where it stands
		bool searching = false;
		//held where no ground lies under its lane a stop's length on, the end of what is loaded
		bool edge = false;
	};

	//false when its follower rides it: the pilot is off, its road makes no lanes or no slot is free. progress is its station on the trip's road
	bool Controls(TESObjectREFR* vehicle, const Config& config, const JourneyContent::Trip& trip, UInt8 direction, float progress, float heading, float speed,
		float cruise, float dt, bool held, DriveActions& out, Frame& frame);
	//its pilot's state and its way round end: its road changed, it was moved or it rides no more
	void Forget(UInt32 vehicle, const char* why);
	void Reset();
}

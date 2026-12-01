#pragma once
#include "drivables/RoadBinding.h"
#include "dynamics/RoadSectionFollow.h"

class TESObjectREFR;

namespace Drivables {
	struct Config;
	struct DriveActions;
}

//the pilot of patrol and trip rides, the lanes and the trip follower drive them with it off: its paths are its lane and its lane moved over to either side, each the shape of its road. it rides the one nearest its lane that its body sweeps clear, the navmesh carries and that gives people on foot their berth
namespace Drivables::ArcPilot {
	struct Report {
		//its forward along on the road
		float along = 0;
		//what stops it, 0 when it moves
		UInt32 blocker = 0;
		//stood long against something that is no ride and no person
		bool stuck = false;
		//a static met on its lane ahead, or pulled up short of a static or the navmesh's edge none of its paths runs clear of: the static, 0 for the edge, how far ahead of where its way starts, the forward along past it where a way round comes back
		bool ask = false;
		UInt32 askOn = 0;
		float askGap = 0, askTo = 0;
		//where its way round starts, on its lane ahead or where it stands, and the way it faces there
		Lanes::Point askFrom;
		float askHeading = 0;
		//its lane ahead swept clear as far as it looks
		bool clear = false;
		//what it pulled up short of, where it met it
		Lanes::Point askAt;
		//it stands nowhere on the road it rides
		bool lost = false;
		//it has come to its road's end
		bool arrived = false;
	};

	//its lane's centre lies this far right of the centre line however wide the ground beside the road is
	constexpr float kLane = 85;

	bool Enabled();
	void Enable(bool on);
	//a followed road's points as a road of lanes, as wide either side as each point gives it. why not, null when it is ready
	const char* Lay(const RoadSectionFollow::Route& from, Lanes::Road& road);
	//false when it has no slot for the ride or its road is not ready, its binder drives it another way then. mayAsk: a way round may be planned for it where it stands
	bool Controls(TESObjectREFR* vehicle, const Config& config, const RoadBinding& on, float along, float heading, float speed, float cruise, float dt, bool held,
		bool mayAsk, DriveActions& out, Report& report);
	//rides its way round as a road of its own, along its centre line and no further over than the way was proven. laid tells one way from the next,
	//report.along is its along on the way. false when the follower rides it: no slot, or a way no road can be made of
	bool Way(TESObjectREFR* vehicle, const Config& config, const RoadBinding& on, const RoadSectionFollow::Route& way, UInt32 laid, float heading, float speed,
		float cruise, float dt, bool held, bool mayAsk, DriveActions& out, Report& report);
	void Forget(UInt32 vehicle);
	void Reset();
}

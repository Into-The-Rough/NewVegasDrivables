#pragma once
#include "Config.h"

class Actor;
class TESObjectREFR;
namespace Drivables::CompanionMounts { struct FollowTarget; }

namespace Drivables::CompanionCatchupAccess
{
	struct Progress
	{
		float speed;
		unsigned recoveries;
	};
	struct Destination
	{
		UInt32 leaderID;
		float heading;
		UInt8 slot;
	};
	struct Ride
	{
		bool driving;
		UInt32 horseID;
	};
	bool FollowingTarget(CompanionMounts::FollowTarget& target);
	Progress ReadProgress();
	Destination ReadDestination();
	Ride ReadRide();
	Actor* OwnedRider();
	TESObjectREFR* CurrentHorse();
	void Hold(Actor* mount);
	void PrepareMove(float heading);
}

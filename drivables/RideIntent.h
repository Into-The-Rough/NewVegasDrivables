#pragma once
#include "Config.h"

class Actor;
class TESObjectREFR;
namespace Drivables::RideNavigation { struct State; }

namespace Drivables::RideIntent
{
	struct State
	{
		bool enabled = false;
		float timer = 0;
		UInt8 mode = 0;
		UInt32 targetID = 0;
	};
	struct Driver
	{
		UInt32 refID;
		const UInt8& dismountStage;
		UInt32 bankIndex;
		Actor* (*resolve)();
		bool traffic = false;
	};
	enum Disposition { Unchanged, PullUp, Parked };
	struct Result
	{
		Disposition disposition = Unchanged;
		UInt32 driverID = 0;
		bool arrived = false;
	};
	//chaseLeash is the global fChaseLeash, a ride's own leash overrides it
	Result Update(State& state, RideNavigation::State& navigation, TESObjectREFR* vehicle,
		const Config& config, float chaseLeash, Driver driver, float dt);
}

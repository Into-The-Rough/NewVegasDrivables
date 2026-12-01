#pragma once
#include "LivingMount.h"
namespace Drivables
{
	struct Config;
	struct DriveActions;
}
namespace Drivables::MountGaitInput
{
	struct State
	{
		UInt8 livingMountGait = 2;		//0 walk 1 trot 2 canter 3 gallop, the latched rein
		bool livingMountBoostDown = false;
		bool livingMountBackDown = false;
		bool livingMountBackStep = false; //a back press made while moving, a tap release steps down
		float livingMountBoostHeld = 0;
		float livingMountBackHeld = 0;
		bool swimming = false;
	};
	LivingMount::Input Read(State& state, DriveActions& actions, const Config& config,
		bool enabled, bool mounting, bool patting, bool rearChord, float speed, float steer, float dt,
		bool swimming = false);
}

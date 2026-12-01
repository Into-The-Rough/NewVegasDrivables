#pragma once
#include "nvse/GameObjects.h"
#include "drivables/DriveActions.h"

namespace Drivables::AirCombat
{
	//an ai rotorcraft on a chase: holds height over its target, breaks off when the
	//target turns into it, climbs away when hurt, and shoots when lined up
	//actions are the ai's drive controls this frame, a dying bird spirals through them
	void Update(TESObjectREFR* vehicle, DriveActions& actions, float dt);
	void Reset();
}

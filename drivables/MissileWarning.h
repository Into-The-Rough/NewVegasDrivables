#pragma once
#include "nvse/GameObjects.h"

namespace Drivables::MissileWarning
{
	//warns the player of a guided missile locked on their ride and dumps flares on the flare key
	void Update(TESObjectREFR* vehicle, float dt);
	void Reset();
	//a guided missile is locked on the player's ride right now
	bool Inbound();
}

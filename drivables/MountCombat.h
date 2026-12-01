#pragma once

class TESObjectREFR;

namespace Drivables::MountCombat
{
	void InitHooks();
	//a ride's motion for attackers leading its occupants, slot 0 the player's ride, 1 + bank an ai ride
	void TrackRide(unsigned slot, TESObjectREFR* ride, float dt, float leadScale);
	void Update();
}

#pragma once

class TESObjectREFR;

namespace Drivables::RaceWeapons
{
	bool InitHooks();
	void Set(unsigned long world, const unsigned long* driverBases, unsigned count);
	bool Blocked(TESObjectREFR* actor);
}

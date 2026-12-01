#pragma once

namespace Drivables::MountLineOfSight
{
	void InitHooks();
	void Update();
	void WatchCarTarget(unsigned target, unsigned hull);
	void WatchCarOccupant(unsigned occupant, unsigned hull);
	void WatchCarRiders(const unsigned* riders, unsigned count);
}

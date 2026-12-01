#pragma once

class Actor;

namespace Drivables::TravellerSources
{
	void InitOrReload();
	bool Allows(Actor* actor);
	const char* Origin(UInt32 refID);
	bool Ready();
	bool HorseAllowed(UInt32 base);
	UInt32 PickHorse();
}

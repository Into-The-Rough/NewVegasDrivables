#pragma once
#include "ParkedDiscovery.h"

namespace Drivables
{
	struct Config;
	Config* ProfileForVehicle(TESObjectREFR* vehicle);

	namespace HoodDamageAccess
	{
		struct Ride { bool driving; float velocityX, velocityY; };
		Ride RideFor(UInt32 refID);
		void ResetTearTimer(UInt32 refID);
		UInt32 LegacyPropFormID();
		const char* DefaultTearSound();
	}
}

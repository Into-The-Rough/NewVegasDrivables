#pragma once
#include "ParkedDiscovery.h"

namespace Drivables
{
	struct Config;
	Config* ProfileForForm(UInt32 formID);
	TESObjectREFR* NearestKnownVehicle(const NiVector3& position, float maxDistance);
	const char* DefaultGlassSound();
}

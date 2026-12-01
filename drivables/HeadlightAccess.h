#pragma once
#include "ParkedDiscovery.h"

namespace Drivables
{
	struct Config;
	Config* ProfileForForm(UInt32 formID);
	UInt32 SiblingFormID(TESObjectREFR* vehicle, UInt32 lowID);
	void PlayVehicleSound(const char* path, float volume);
	void CornerMessage(const char* message);
	const char* DefaultHeadlampSound();
	void DamageMountedLamp(TESObjectREFR* veh, UInt32 side, UInt8 dead, bool announce);
}

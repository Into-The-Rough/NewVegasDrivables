#pragma once
#include "ParkedDiscovery.h"

namespace Drivables
{
	struct Config;
	bool DoorDamageEnabled();
	bool DoorDamagePlayerDriving(UInt32 id);
	void DoorLaunchVelocity(UInt32 id, float& x, float& y);
	Config* ProfileForForm(UInt32 formID);
	UInt32 SiblingFormID(TESObjectREFR* vehicle, UInt32 lowID);
	void PlayVehicleSound(const char* path, float volume);
}

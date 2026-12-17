#pragma once
#include "HorseCommandMenu.h"

class TESObjectREFR;
namespace Drivables
{
	struct Config;
	bool VehicleMenuOpenFor(UInt32 refID);
	void ForgetVehicleService(UInt32 refID);
	void ClearVehicleServiceSession(const char* reason);
	bool OpenVehicleServiceOverview(TESObjectREFR* vehicle, const Config& config);
	//the car's own container, opened from the service menu or at its boot
	bool OpenVehicleStorage(TESObjectREFR* vehicle, const Config& config);
	void HandleVehicleCommandAction(HorseCommandMenu::Action action, UInt32 refID);
	void UpdateVehicleServiceMenu();
}

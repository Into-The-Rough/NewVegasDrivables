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
	void HandleVehicleCommandAction(HorseCommandMenu::Action action, UInt32 refID);
	void UpdateVehicleServiceMenu();
}

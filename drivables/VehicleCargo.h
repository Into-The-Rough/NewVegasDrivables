#pragma once

class TESObjectREFR;

namespace Drivables
{
	bool VehicleCargoWeight(TESObjectREFR* vehicle, float& weight);
}

namespace Drivables::VehicleCargo
{
	void InitHooks();
	bool Ready();
}

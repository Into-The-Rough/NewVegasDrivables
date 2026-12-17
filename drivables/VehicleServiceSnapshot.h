#pragma once
#include "Config.h"
#include "VehicleServicePolicy.h"

class TESObjectREFR;

namespace Drivables
{
	VehicleServicePolicy::VehicleClass VehicleClassFor(const Config& config);
	bool SaddlebagWeight(TESObjectREFR* mount, float& weight);
	bool VehicleCargoWeight(TESObjectREFR* vehicle, float& weight);
	VehicleServicePolicy::RefuelQuote BuildVehicleRefuelQuote(TESObjectREFR* vehicle,
		const Config& config);
	bool BuildVehicleServiceSnapshot(TESObjectREFR* vehicle, const Config& config,
		VehicleServicePolicy::ServiceSnapshot& output);
	TESObjectREFR* ResolveVehicleServiceRef(UInt32 refID, Config*& config);
}

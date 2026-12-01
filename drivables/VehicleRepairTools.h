#pragma once

#include "VehicleServicePolicy.h"

class TESObjectREFR;

namespace Drivables
{
	struct Config;
	namespace VehicleRepairTools
	{
		void Count(TESObjectREFR* vehicle, const Config& config, int& cargo, int& carried);
		bool Repair(TESObjectREFR* vehicle, const Config& config,
			const VehicleServicePolicy::RepairQuote& quote);
	}
}

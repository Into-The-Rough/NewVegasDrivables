#pragma once
#include "VehiclePackLoader.h"
#include "../audio/VehicleAudioProfile.h"
#include "../audio/VehicleImpactProfile.h"

namespace Drivables::VehicleAddons
{
	struct ImpactBanks {
		std::string id;
		VehicleImpact::ImpactProfile profile;
		unsigned classMask = 0;
	};
	bool ParseImpactBanks(const VehiclePacks::Pack& pack, std::vector<ImpactBanks>& output,
		std::vector<VehiclePacks::Diagnostic>& errors);
	bool ParseAudio(const VehiclePacks::Pack& pack, std::vector<VehicleAudio::Profile>& output,
		std::vector<VehiclePacks::Diagnostic>& errors);
}

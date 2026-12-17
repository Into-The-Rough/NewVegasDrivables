#pragma once
#include "VehicleAddonProfiles.h"
#include "VehicleAddonAudio.h"
#include "VehicleFeatureDefinitions.h"
#include "../audio/VehicleAudioProfile.h"

namespace Drivables::VehicleAddons
{
	struct Profile {
		std::string id;
		UInt32 formID = 0;
		Config authored;
		std::vector<std::string> ownDefaults; //the Defaults keys its vehicle.ini sets
	};
	const std::vector<Profile>& Load(const std::string& root, const Config& global,
		const ResolveForm& resolve, const std::function<bool(const std::string&)>& pluginLoaded,
		const std::vector<UInt32>& reservedForms,
		const std::vector<VehicleAudio::Profile>& sharedAudio = {});
	const VehicleFeatures::Definitions& Features();
	const std::vector<VehicleAudio::Profile>& AudioProfiles();
	const std::vector<ImpactBanks>& ImpactProfiles();
}

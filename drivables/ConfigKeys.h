#pragma once

#include "Config.h"

#include <string>
#include <vector>

namespace Drivables
{
	struct RawConfigKey
	{
		std::string section;
		std::string key;
		std::string value;
	};

	struct RawVehicleConfig
	{
		std::string section;
		std::string spec;
		std::vector<RawConfigKey> keys;
	};

	bool ClusterStyleKnown(const char* style);
	bool ApplyKey(Config& c, const std::string& key, const std::string& val,
		bool vehicleSection = false, bool* recognized = nullptr);
	bool ParseConfigUInt(const std::string& value, int base, UInt32& result);
	std::string TrimConfigToken(const std::string& value);
	bool ParseConfigFloat(const std::string& value, float& result);
	bool ConfigValueValid(const std::string& key, const std::string& value);
	bool ApplyLoadedKey(Config& config, const RawConfigKey& raw, bool vehicleSection,
		UInt32& unknown, UInt32& invalid);
	void ApplyLivePresentationConfig(Config& active, const Config& loaded);
	void ApplyDeformationGate(Config& config);
	void ApplyLiveDamageConfig(Config& active, const Config& profile);
	bool RawHasKey(const std::vector<RawConfigKey>& keys, const char* key);
	void ValidateLoadedProfile(const char* name, const Config& config);
}

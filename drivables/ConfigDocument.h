#pragma once
#include "ConfigKeys.h"
#include <istream>

namespace Drivables
{
	struct ConfigDocument
	{
		std::vector<RawVehicleConfig> rawVehicles;
		std::vector<RawConfigKey> globals, rawDestructibles;
		std::vector<std::string> debugSpecs;
		UInt32 schemaVersion = 0;
		bool schemaPresent = false;
		UInt32 unknown = 0, invalid = 0, missing = 0;

		void ApplyGlobals(Config& config);
		bool VehicleSpec(const RawVehicleConfig& vehicle, std::string& mod, UInt32& lowID);
		Config AuthoredProfile(const RawVehicleConfig& vehicle, const Config& global);
	};

	class ConfigSource
	{
		UInt32 hash = 2166136261u;
	public:
		void Reset() { hash = 2166136261u; }
		UInt32 Hash() const { return hash; }
		ConfigDocument Read(std::istream& file);
	};
}

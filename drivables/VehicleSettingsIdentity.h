#pragma once
#include "ConfigKeys.h"
#include <map>
#include <string>

namespace Drivables::VehicleSettingsIdentity
{
	std::string StableID(const std::string& plugin, UInt32 localForm);
	void Bind(const std::string& legacySection, const std::string& stableID);
	void Migrate(std::vector<RawVehicleConfig>& values);
	struct CameraTrim { float height = 0, dist = 0; bool heightSet = false, distSet = false; };
	void MigrateCameraTrims(std::map<std::string, CameraTrim>& values);
	std::string Resolve(const std::string& section);
}

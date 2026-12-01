#pragma once
#include "Config.h"
#include "VehiclePackLoader.h"
#include <functional>

namespace Drivables::VehicleAddons
{
	using ResolveForm = std::function<UInt32(const std::string&, const char*)>;
	bool Build(const VehiclePacks::Vehicle& vehicle, const Config& global,
		const ResolveForm& resolve, UInt32& base, Config& config,
		std::vector<VehiclePacks::Diagnostic>& errors);
}

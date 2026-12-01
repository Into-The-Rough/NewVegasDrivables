#pragma once
#include "Config.h"

namespace Drivables
{
	DrivingDynamics::Parameters BuildDynamicsParameters(const Config& config, bool occupied = true);
	const char* HandlingPresetName(UInt32 preset);
	void ApplyHandlingPreset(Config& config);
	void ValidateGlobalConfig(const Config& config);
	Config FinishLoadedProfile(const char* section, const Config& authored);
}

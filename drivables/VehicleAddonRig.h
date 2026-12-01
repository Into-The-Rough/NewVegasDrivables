#pragma once

class TESObjectREFR;
namespace Drivables { struct Config; }

namespace Drivables::VehicleAddonRig
{
	bool CanMount(TESObjectREFR* vehicle, const Config& config);
}

#pragma once

class TESObjectREFR;
namespace Drivables
{
	struct Config;
	namespace DashboardAccess
	{
		float Fuel(UInt32 refID, const Config& config);
		UInt32 Tier(UInt32 refID, const Config& config);
		float HealthPercent(TESObjectREFR* vehicle);
		float GroundAltitude(TESObjectREFR* vehicle);
	}
}

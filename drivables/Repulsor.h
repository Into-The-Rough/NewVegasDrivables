#pragma once

namespace Drivables { struct Config; }

namespace Drivables::Repulsor
{
	bool Fire(TESObjectREFR* vehicle, PlayerCharacter* player, const Config& config);
	float Flash(UInt32 refID);
	void Reset();
}

#pragma once

namespace Drivables::StreetCleaner
{
	void Update(UInt32 vehicleID, UInt8* root, bool engineOn, bool active, float dt);
	void Reset();
	bool Running();
}

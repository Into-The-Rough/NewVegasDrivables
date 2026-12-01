#pragma once

class TESObjectREFR;

namespace Drivables::RoadsideSigns { struct Profile; }

namespace Drivables::RoadsideRemains
{
	bool Ready(const RoadsideSigns::Profile& profile, unsigned char modIndex);
	bool Place(TESObjectREFR* source, const RoadsideSigns::Profile& profile, unsigned char modIndex);
	void Update(float dt, unsigned char modIndex);
	void Reset();
}

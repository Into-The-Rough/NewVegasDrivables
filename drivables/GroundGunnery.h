#pragma once
//an ai driver on the ground fires its vehicle's turret or fixed gun at the ride it hunts

class TESObjectREFR;

namespace Drivables::GroundGunnery {
	//called under the ai session's bank scope from the drive frame
	void Update(TESObjectREFR* vehicle, float dt);
	void Reset();
}

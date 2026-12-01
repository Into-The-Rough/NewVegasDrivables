#pragma once

class Actor;
class TESObjectREFR;

//passengers seated as real bodies fire their own guns at what their seat can see, the rules live in SeatFirePolicy.h,
//switched in DrivablesDriveBy.ini [SeatFire] bSeatFire
namespace Drivables::SeatFire {
	void Init();
	bool Enabled();
	//per frame under the ai ride's bank scope, after its driving pass, driver null for a ghost ride
	void UpdateForSession(TESObjectREFR* vehicle, Actor* driver, float dt);
	void Reset();
}

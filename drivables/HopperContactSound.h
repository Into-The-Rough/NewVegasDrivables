#pragma once

namespace Drivables::HopperContactSound
{
	void InitHooks();
	//main thread, every frame a hopper is ridden: its routine landings stay silent while the lease holds
	void Lease(UInt8* worldObject, float hopVelocity);
	//main thread: running count of landing contacts the solver reported for this body and the last one's speed
	bool Contacts(UInt8* worldObject, int& count, float& speed);
}

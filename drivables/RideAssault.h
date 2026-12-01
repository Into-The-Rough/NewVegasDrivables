#pragma once

//a hit on a ride is an attack on whoever rides or owns it. hit handlers only queue the
//pair, the main update hands it to the engine's attacked-by after the impact unwinds

namespace Drivables::RideAssault
{
	void Queue(UInt32 rideRefID, UInt32 attackerRefID);
	void Drain();
	void Clear();
}

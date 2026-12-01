#pragma once

class PlayerCharacter;

namespace Drivables::RideTravelWatch
{
	//true when a script moved the player off the ride, which then stays where it stands
	bool Observe(PlayerCharacter* player, UInt32 vehicleID, bool livingMount);
}

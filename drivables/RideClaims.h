#pragma once

//a ride the player has asked for: a handover pending on the npc riding it, or the player's own
//transition onto it. no npc takes a claimed ride

namespace Drivables::RideClaims
{
	//the ai bank riding this ride carries a handover the player asked for
	bool HandoverPending(unsigned long rideID);
	//a pending handover or the player's own transition onto this ride
	bool PlayerClaims(unsigned long rideID);
	//every ai bank's pending handover but the one on keepRideID lapses
	void DropHandovers(unsigned long keepRideID);
}

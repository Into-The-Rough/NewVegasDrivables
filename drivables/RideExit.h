#pragma once
#include "RideStop.h"

//how the current ai bank's crew and rider leave a ride that has pulled up: passengers out of their seats, the rider
//through the exit clip its pack carries (the one the player gets, at the stop's pace), its door following the clip

namespace Drivables::RideExit {
	//passengers still seated in the ride
	unsigned Aboard();
	//the next of them in seat order gets out once its door stands open, false while it opens or when none could
	bool PassengerOut(RideStop::Plan& plan, float speed);
	//the most seconds the stop waits for the rider's exit clip, 0 when it steps out at once
	float BeginDriverClip(const RideStop::Plan& plan);
	bool DriverClipPlaying();
	//after animation: the driver's door follows the exit clip, each passenger's door its own swing
	void PresentDoors();
	//the ride ends: a door the clip or a passenger left open shuts
	void CloseDoors();
}

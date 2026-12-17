#pragma once

#include "drivables/PlayerSide.h"
#include "drivables/RideCrews.h"
#include "drivables/RiderBrain.h"
#include "drivables/SeatOccupancy.h"

namespace Drivables::RideImpact {
	inline bool Protected(Actor* actor, UInt32 vehicle, bool playerSide)
	{
		if (playerSide && PlayerSide::Holds(actor)) return true;
		UInt32 id = actor->refID;
		//the seat stays assigned while root motion is withdrawn for boarding or release
		if (SeatOccupancy::OccupantVehicle(id) == vehicle || RiderBrain::IsParked(id, vehicle)) return true;
		UInt32 crew[RideCrews::kSeats];
		if (RideCrews::Members(vehicle, crew)) {
			for (UInt32 member : crew)
				if (member == id) return true;
		}
		return false;
	}
}

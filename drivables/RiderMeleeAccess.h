#pragma once
#include "internal/base_defs.h"

namespace Drivables::RiderMeleeAccess
{
	bool IsMainThread();
	bool PlayerDriving();
	struct Occupant { UInt32 vehicleID, riderID; };
	bool ReadOccupant(UInt32 index, Occupant& out);
	struct Seat { float heading, forwardOffset, heightOffset; };
	Seat ReadSeat(UInt32 index);
}

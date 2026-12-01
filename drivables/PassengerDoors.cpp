#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/PassengerDoors.h"
#include "drivables/DoorAnimation.h"
#include "drivables/DoorDamageRuntime.h"
#include "drivables/RideTransitionInternal.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleAddonParts.h"
#include "drivables/VehicleProfiles.h"

namespace Drivables::PassengerDoors {
	UInt8 SeatDoor(UInt32 vehicleID, UInt32 seat)
	{
		SeatOccupancy::OccupantInfo info;
		if (!seat || seat > kPassengerCapacity || !SeatOccupancy::Inspect(vehicleID, seat - 1, info) || info.enclosed)
			return 0;
		TESObjectREFR* vehicle = SeatOccupancy::ResolveVehicle(vehicleID);
		Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!config || !config->animatedDoors || config->passengerSeats[seat - 1].doorNode[0]) return 0;
		//a model with no generated door profile has its front doors only
		const auto* profile = VehicleAddonParts::FindDoorProfile(DoorProfileID(vehicle));
		const unsigned door = profile ? DoorAnimation::SeatDoor(*profile, info.seatX, info.seatY)
			: info.seatY >= 0         ? DoorAnimation::kFrontLeft
									  : DoorAnimation::kFrontRight;
		return RideTransition::PresentDoors(vehicle, (UInt8)door);
	}
}

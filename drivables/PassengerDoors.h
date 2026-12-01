#pragma once

//the animated door a passenger leaves a ride by, the one of its seat's side nearest the seat. a seat with its own door
//node keeps that node's show and hide, an enclosed seat has no door to swing

namespace Drivables::PassengerDoors {
	//seat counted from 1, a DoorAnimation door bit the ride's model has and has not lost, 0 for none
	UInt8 SeatDoor(UInt32 vehicleID, UInt32 seat);
}

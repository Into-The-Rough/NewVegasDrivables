#pragma once

namespace Drivables::DrivingHudAccess
{
	bool Driving();
	bool FlyingVehicle();
	//a ride whose map key opens the chart instead of the pip-boy: aircraft and the tank
	bool ChartVehicle();
	UInt32 VehicleID();
	bool BicycleMovementOwned();
	//the player holds a passenger seat: its walking controls are the seat's, its hud stays the fight's
	bool PassengerSeated();
}

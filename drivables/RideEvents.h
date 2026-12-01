#pragma once

namespace Drivables
{
	struct VehicleEvent { UInt32 vehRefID; UInt32 actorRefID; UInt8 kind; };
	//SeatEnter and SeatExit carry the passenger, Arrive the driver of a ride holding where its route ended
	enum VehicleEventKind : UInt8 {
		kVev_Mount = 0,
		kVev_Dismount,
		kVev_Wrecked,
		kVev_SeatEnter,
		kVev_SeatExit,
		kVev_Arrive
	};
	struct RideEndEvent { UInt32 vehRefID; UInt32 driverRefID; UInt8 reason; };
	//a route mark a ride reached, stands set while the ride has pulled up at it
	struct WaypointEvent {
		UInt32 vehRefID;
		UInt32 driverRefID;
		char name[32];
		bool stands;
	};

	void QueueVehicleEvent(UInt32 vehRefID, UInt32 actorRefID, UInt8 kind);
	UInt32 DrainVehicleEvents(VehicleEvent* out, UInt32 max);
	UInt32 DrainRideEndEvents(RideEndEvent* out, UInt32 max);
	UInt32 DrainWaypointEvents(WaypointEvent* out, UInt32 max);

	namespace RideEvents
	{
		void QueueEnd(UInt32 vehicle, UInt32 driver, UInt8 reason);
		void QueueWaypoint(UInt32 vehicle, UInt32 driver, const char* name, bool stands);
		void ClearEnds();
		void ClearVehicles();
	}
}

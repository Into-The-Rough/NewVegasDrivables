#pragma once

typedef unsigned char UInt8;
typedef unsigned long UInt32;

//a ride's crew: which actor rides in which passenger seat, kept with the vehicle for as long as the ride lives,
//driving, halted, parked or waiting to resume after a load
namespace Drivables::RideCrews {
	constexpr UInt32 kSeats = 3;

	//a road group's lead asks for its crew, spawned from the pool once the ride is live
	bool Order(UInt32 vehicle, UInt32 pool, UInt32 count, UInt32 orders);
	//an actor seated in the ride outside the crew spawn, the debug command
	void Join(UInt32 vehicle, UInt32 seat, UInt32 actor);
	//a ride resumed after a load brings its crew back, ids already resolved, 0 for an empty seat
	void Restore(UInt32 vehicle, const UInt32 (&members)[kSeats]);
	//the crew as it stands, seat by seat
	UInt32 Members(UInt32 vehicle, UInt32 (&out)[kSeats]);
	//a ride traffic stops tracking leaves its crew to the leftovers ledger beside it
	void Leave(UInt32 vehicle, UInt8 kind);
	//a recycled ref id names a new form, every crew and ride record holding it lets it go
	void Forget(UInt32 refID);
	void Update(float dt);
	void Reset();
}

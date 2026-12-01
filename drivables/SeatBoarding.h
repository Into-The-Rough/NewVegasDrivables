#pragma once

class TESObjectREFR;

//a passenger seat taken on foot: the activate prompt at the door of a free door seat on a ride an npc drives
namespace Drivables::SeatBoarding {
	//game units from the player's feet to a door's bound
	constexpr float kDoorReach = 260.0f;

	//the seat, counted from 1, whose door the player on foot looks at, 0 when the driver would attack them
	UInt32 Offered(TESObjectREFR* ride);
	//the activation is the seat's whether or not it could be taken
	void Board(TESObjectREFR* ride);
}

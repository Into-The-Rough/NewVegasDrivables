#pragma once

#include "drivables/SeatOccupancy.h"

class Actor;
class TESForm;
class TESObjectREFR;

namespace Drivables {
	struct Config;
}

namespace Drivables::NpcPassengers {
	//the free authored seats of a profile a real body can sit in
	UInt32 Seats(const Config& cfg);
	//a fresh actor of the base in a free authored seat of an ai-driven open cab, seat 0 picks the first free one,
	//orders when set give a created base the road's packages as they do the driver
	UInt32 Spawn(TESObjectREFR* vehicle, TESForm* base, UInt32 seat, TESForm* orders, UInt32* seatOut, const char** error);
	//the debug command: a spawn that joins the ride's crew
	UInt32 Add(TESObjectREFR* vehicle, TESForm* base, UInt32 seat, const char** error);
	//an actor of the crew back in its own seat
	bool Seat(TESObjectREFR* vehicle, Actor* actor, UInt32 seat, const char** error);
	//a living body of this kind in an authored seat a real body can hold, seat 0 picks the first free one
	bool SeatBody(TESObjectREFR* vehicle, Actor* body, UInt32 seat, SeatOccupancy::Kind kind, UInt32* seatOut,
		const char** error);
}

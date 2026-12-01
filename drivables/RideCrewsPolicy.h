#pragma once

#include <cstdint>

//a ride's crew rides in its passenger seats: spawned once the ride is live, out of the seats with the driver
//whatever takes the driver off, back in them when the ride is live again, the rules are pure over what the caller reads
namespace Drivables::RideCrewsPolicy {
	//units from its ride a crew member may be to be seated again when the ride sets off, further off it is left behind
	constexpr float kReach = 1000.0f;

	//a crew never outnumbers the free authored seats its ride can hold a real body in
	inline uint32_t CrewSize(int32_t wanted, uint32_t seats)
	{
		if (wanted <= 0) return 0;
		return uint32_t(wanted) < seats ? uint32_t(wanted) : seats;
	}

	//a passenger holds no ai session and rides inside its ride's budget entry, the driver cap and the rider
	//budgets count rides, only the seat table bounds a crew
	inline uint32_t SessionsHeld(uint32_t rides, uint32_t crew)
	{
		(void)crew;
		return rides;
	}

	enum class Board : uint8_t {
		Keep, //already in its seat
		Seat, //seated again
		Wait, //down or not loaded yet, asked again on the next set off
		LeaveBehind, //alive but out of reach, or its seat would not take it
		Drop //dead or gone, no longer crew
	};

	struct Member {
		bool resolved = false; //the ref still names the same actor
		bool dead = false;
		bool seated = false; //in its seat of this ride
		bool elsewhere = false; //driving, or seated in another ride
		bool loaded = false;
		bool down = false; //knocked down or ragdolled
		float distance = 0;
	};

	//what becomes of a crew member when its ride sets off
	inline Board Boarding(const Member& m)
	{
		if (!m.resolved || m.dead) return Board::Drop;
		if (m.seated) return Board::Keep;
		if (m.elsewhere) return Board::LeaveBehind;
		if (!(m.distance <= kReach)) return Board::LeaveBehind;
		if (!m.loaded || m.down) return Board::Wait;
		return Board::Seat;
	}

	//one crew spawn a frame, only while the ride is live and the seat table has room for it
	inline bool SpawnDue(bool live, uint32_t wanted, bool spawnedThisFrame, bool tableRoom)
	{
		return live && wanted && !spawnedThisFrame && tableRoom;
	}
}

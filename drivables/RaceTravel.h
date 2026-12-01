#pragma once
#include "Racing.h"

struct NVSESerializationInterface;

//the trip to a race world and back: start from anywhere, arrive on the grid, return to the spot you left
namespace Drivables::RaceTravel
{
	enum class OriginMode { KeepHome, Departure };
	struct Arrival
	{
		UInt32 ref = 0;
		float dx = 0, dy = 0, dz = 0;
		float x = 0, y = 0, z = 0, heading = 0;
		unsigned laps = 0, playerVehicle = 0;
	};
	//the grid of a course read from its route file, usable before its world is loaded
	bool CourseArrival(unsigned course, Arrival& out);
	bool CourseDefaults(unsigned course, Racing::StartRequest& request);
	bool Begin(unsigned course, const Racing::StartRequest& request);
	//a trip to a world with no race, arriving at arrival.ref plus its offset, home is the fallback when no origin was kept
	bool Go(UInt32 world, const Arrival& arrival, UInt32 home, bool bringRide = true, OriginMode origin = OriginMode::KeepHome);
	bool Reposition(UInt32 world, const Arrival& arrival, UInt32 home);
	bool InPlainWorld();
	//ends the running race and lines the same field up again on the grid
	bool Restart();
	bool CanReturn();
	bool Return();
	bool Busy();
	//the marker is the current way home or one kept for an earlier trip
	bool KeepsOrigin(UInt32 marker);
	void Update(float dt);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length);
}

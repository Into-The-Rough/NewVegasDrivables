#pragma once

//a ride route laid down by going along it: the player's ride, or the player on foot, leaves a point every step and
//the route is written where DrvStartRide reads it. a mark names the spot the player is at, a ride announces it there
namespace Drivables::RouteRecorder {
	//units between two points
	constexpr float kStep = 250.0f;
	constexpr unsigned kPointLimit = 20000;

	//name is the route's file name without folder or extension, false with error set
	bool Begin(const char* name, const char** error);
	//the spot the player is at becomes a named point of the route being recorded. wait is the seconds a ride stands
	//there, 0 passes it, below zero stands until the ride is sent on. false with error set
	bool Mark(const char* name, float wait, const char** error);
	//the route written, its point count, 0 when nothing was written
	unsigned End();
	bool Active();
	const char* Name();
	void Update();
	void Reset();
}

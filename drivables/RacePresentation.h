#pragma once

#include "RaceFlybyPolicy.h"

struct NiVector3;

namespace Drivables::RacePresentation
{
	void Reset();

	//grid[0] is the player, heading is the player's yaw
	bool StartFlyby(bool enabled, const char* course, unsigned laps, unsigned entrants);
	bool FlybyRunning();
	//false once the pass is finished, skipped or never picked up by the camera
	bool StepFlyby(float dt, const RaceFlyby::Vec* grid, unsigned count, float heading);
	bool FlybyView(NiVector3& position, NiVector3& target, float& weight);

	void Countdown(unsigned number);
	//course keys the lap record, ride is the player's Racing::VehicleKind
	void Go(const char* course, unsigned ride);
	//lapsDone is the player's completed laps, a banner shows each time it rises
	void Laps(unsigned lapsDone, unsigned laps, float time, bool finished);
	//the player's best lap of this race for the results board, empty before the first lap
	void BestLap(char* out, unsigned size);
}

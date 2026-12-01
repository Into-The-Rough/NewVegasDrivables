#pragma once
#include "dynamics/RaceCore.h"

namespace Drivables::RaceAudio
{
	void ReloadSettings(const char* path);
	//track null silences the crowd; racers are the cars of the running race
	void Update(const RaceCore::Track* track, const RaceCore::Point* racers, unsigned count, float dt);
	void Start();
	void Count(unsigned number);
	void Go();
	bool CountdownSounds();
	void Finished(unsigned racer);
	//the player starts the last lap: one cheer, and the crowd rests louder until the next race
	void FinalLap();
	void Checkpoint();
	//a crowd roar where the leader passes the spectators, spaced out so it never piles up
	void Roar(const RaceCore::Point& at);
	void Cancel();
	void Reset();
}

#pragma once

#include "dynamics/BalloonCourse.h"

class TESWorldSpace;

//the balloon courses worlds publish in Data\config\drivables\balloon: their key pole and cross placed
//while the player is near, the run judged for the player's balloon
namespace Drivables::BalloonField {
	struct Inputs {
		bool balloon = false; //the player flies a balloon
		TESWorldSpace* world = nullptr;
		//the basket floor when flying, the player otherwise
		BalloonCourse::Vec position;
	};

	void Update(const Inputs& inputs, float dt);
	//a load or a new game: what was placed belongs to the old game, forget it without touching it
	void Reset();
}

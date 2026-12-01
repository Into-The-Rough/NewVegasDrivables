#pragma once

#include "dynamics/StuntGates.h"

class TESWorldSpace;

//the set pieces worlds publish in Data\config\drivables\stunts, judged for the player's ride
namespace Drivables::StuntCourse
{
	struct Inputs
	{
		bool riding = false;
		bool aircraft = false;
		bool airborne = false;
		bool imperial = true;
		TESWorldSpace* world = nullptr;
		//the ride's body in world space
		StuntGates::Vec position, up = { 0, 0, 1 };
	};

	void Update(const Inputs& inputs, float dt);
	//the next update reads the course files again
	void Reload();
}

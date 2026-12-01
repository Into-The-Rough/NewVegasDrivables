#pragma once

#include "dynamics/CrushCourse.h"

class TESWorldSpace;

//the car crush pieces worlds publish in Data\config\drivables\crush, with their cars spawned for the piece
//the player is at and judged for the player's ride
namespace Drivables::CrushArena
{
	struct Inputs
	{
		bool riding = false;
		//the ride can press cars flat
		bool crusher = false;
		bool airborne = false;
		TESWorldSpace* world = nullptr;
		//the ride's body when riding, the player otherwise
		CrushCourse::Vec position;
	};

	void Update(const Inputs& inputs, float dt);
	//the next update reads the course files again, the cars of the piece in use are removed first
	void Reload();
	//a load or a new game: the cars spawned so far belong to the old game, forget them without touching them
	void Reset();
}

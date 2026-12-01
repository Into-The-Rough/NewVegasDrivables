#pragma once
#include "CrowdFigures.h"
#include "dynamics/RaceCore.h"

namespace Drivables
{
	enum class CrowdState : UInt8 { Watching, Fleeing, Ducking, Down, Returning };

	struct Spectator
	{
		NiVector3 home, position;
		float homeHeading, heading, scale;
		unsigned figure;
		//a bench seat: the figure sits between cars and rises to cheer
		bool bench, sitting;
		//a terrace spot keeps its built height, lift is how far home stands above the landscape
		bool terrace;
		float lift;
		//where the ground under a spectator off its spot was last read
		float readX, readY;
		CrowdFigures::Role role, from;
		float time, fromTime, blend, phase, rate;
		float excitement, burst, calm;
		CrowdState state;
		float stateTime;
		NiVector3 flee;
		int mesh;
		UInt32 actor;
		bool grounded, gone;
	};

	//what every spectator reacts to this frame
	struct CrowdScene
	{
		const RaceCore::Point* racers = nullptr;
		unsigned racerCount = 0;
		bool leaderValid = false;
		RaceCore::Point leader{};
		UInt32 vehicle = 0;
		NiVector3 vehiclePosition{}, vehicleDirection{};
		float vehicleSpeed = 0;
		//the landscape height under a point, false outside a loaded cell
		bool (*ground)(float x, float y, float& z) = nullptr;
		unsigned groundReads = 0;
	};
}

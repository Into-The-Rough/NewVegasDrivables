#pragma once
#include "HordeElementPolicy.h"

struct NiVector3;

namespace Drivables::HordeImpostors
{
	struct Params
	{
		unsigned count = 300;
		float ring = 1200.0f;
		float speed = 330.0f;
		float spawnNear = 2600.0f;
		float spawnFar = 3800.0f;
		float cull = 4600.0f;
		float spriteDistance = 1800.0f;
		//only this many of the nearest bodies stay meshes, the rest are sprites wherever they stand
		unsigned meshBudget = 500;
		//the player or their ride, impostors stay outside it and a fast ride knocks
		//the ones it reaches into contact promotions
		float obstacleX = 0, obstacleY = 0, obstacleRadius = 40.0f, obstacleSpeed = 0;
		unsigned obstacleVehicle = 0;
		float obstacleDirX = 0, obstacleDirY = 0;
		//a ride is a capsule along its heading, a walker a circle with no length
		float obstacleForwardX = 0, obstacleForwardY = 1, obstacleHalfLength = 0;
		//the sea presses in to this distance, inside it the ground belongs to the real ghouls
		float standoff = 320.0f;
		//real ghouls free to trade places with struck impostors this frame
		unsigned swaps = 0;
	};

	void Update(float dt, const Params& params);
	bool Prepare();
	void Clear(bool keepPoses = false);
	//hands over the impostor nearest the player inside the ring and removes it
	bool TakeNearest(float ring, NiVector3& position, float& heading);
	//hands over an impostor the ride ran into and removes it
	bool TakeContact(NiVector3& position, float& heading);
	void Add(const NiVector3& position, float heading);
	bool PickSpawnPoint(float nearest, float farthest, NiVector3& out, float* heading);
	unsigned Count();
	unsigned Squashed();
	unsigned Wipeout();
	unsigned Element(const NiVector3& centre, HordeElementPolicy::Kind kind);
	//bodies clawing at the player's ride this frame and where one of them is
	unsigned Clawing(NiVector3& at);
}

#pragma once

//how far from the player a ride appears, by how fast it travels, and the rings a spawn search walks out from there

namespace Drivables::SpawnRings {
	struct Tunables {
		float slow = 2000.0f; //fSpawnDistance
		float fast = 3000.0f; //fSpawnDistanceFast
		float slowSpeed = 700.0f; //fSpawnSlowSpeed
		float fastSpeed = 2100.0f; //fSpawnFastSpeed
	};

	constexpr float kNearShare = 0.7f;
	constexpr float kLeastDistance = 1000.0f;

	inline Tunables Clamped(Tunables tune)
	{
		if (!(tune.slow >= kLeastDistance)) tune.slow = kLeastDistance;
		if (!(tune.fast >= tune.slow)) tune.fast = tune.slow;
		if (!(tune.slowSpeed >= 0)) tune.slowSpeed = 0;
		if (!(tune.fastSpeed > tune.slowSpeed)) tune.fastSpeed = tune.slowSpeed + 1.0f;
		return tune;
	}

	//game units for a ride of this top speed in game units a second
	inline float Nearest(const Tunables& tune, float topSpeed)
	{
		float share = (topSpeed - tune.slowSpeed) / (tune.fastSpeed - tune.slowSpeed);
		if (!(share > 0)) share = 0;
		if (share > 1) share = 1;
		return tune.slow + (tune.fast - tune.slow) * share;
	}

	//the nearest ring first, then steps of it over kNearShare out to the reach. a reach of 0 or less is one step out,
	//a caller's shorter reach pulls the nearest ring in to kNearShare of it
	inline int Radii(const Tunables& tune, float topSpeed, float reach, float* radii, int capacity)
	{
		float nearest = Nearest(tune, topSpeed);
		if (!(reach > 0)) reach = nearest / kNearShare;
		if (reach < kLeastDistance) reach = kLeastDistance;
		if (nearest > reach * kNearShare) nearest = reach * kNearShare;
		float step = nearest / kNearShare;
		int rings = 0;
		if (capacity > 0) radii[rings++] = nearest;
		for (float r = step; r <= reach + 1.0f && rings < capacity; r += step) radii[rings++] = r;
		return rings;
	}
}

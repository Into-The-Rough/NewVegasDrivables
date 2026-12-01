#pragma once

namespace Drivables::RaceGridRevs {
	//seconds per blip slot, chance a slot blips, then blip length and throttle ranges
	struct Mood {
		float cell, chance, tapMin, tapMax, depthMin, depthMax;
	};

	constexpr Mood kCalm = {1.15f, 0.80f, 0.15f, 0.40f, 0.55f, 1.0f};
	constexpr Mood kUrgent = {0.30f, 0.92f, 0.14f, 0.24f, 0.80f, 1.0f};
	constexpr float kUrgentSeconds = 1.0f;
	constexpr float kUrgentFloor = 0.25f;
	constexpr float kAttackSeconds = 0.03f;
	constexpr float kReleaseSeconds = 0.06f;
	constexpr float kUnknownTimeToGo = 1e9f;

	float Pattern(UInt32 seed, float clock, float timeToGo);

	void Reset();
	//grid runs from the fly-by to GO, timeToGo stays kUnknownTimeToGo until the count starts
	void Advance(float dt, bool grid, float timeToGo);
	bool Running();
	float Throttle(UInt32 slot);
}

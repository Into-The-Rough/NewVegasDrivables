#pragma once
#include "TempParticle.h"

class TESObjectREFR;

namespace Drivables::RoadsideFx
{
	using Point = TempParticle::Point;
	using Matrix = TempParticle::Matrix;
	struct Impact { Point point, direction; float speed; };
	static_assert(sizeof(Point) == 12 && sizeof(Matrix) == 36, "native particle value arguments");
	constexpr unsigned kBandCount = 13;
	constexpr float kSpeedStep = 5.0f;
	constexpr float kForwardKick = 4.0f;
	constexpr const char* kPaths[kBandCount] = {
		"drivables\\effects\\plant_crush.nif",
		"drivables\\effects\\plant_crush_5.nif",
		"drivables\\effects\\plant_crush_10.nif",
		"drivables\\effects\\plant_crush_15.nif",
		"drivables\\effects\\plant_crush_20.nif",
		"drivables\\effects\\plant_crush_25.nif",
		"drivables\\effects\\plant_crush_30.nif",
		"drivables\\effects\\plant_crush_35.nif",
		"drivables\\effects\\plant_crush_40.nif",
		"drivables\\effects\\plant_crush_45.nif",
		"drivables\\effects\\plant_crush_50.nif",
		"drivables\\effects\\plant_crush_55.nif",
		"drivables\\effects\\plant_crush_60.nif"
	};
	constexpr unsigned kReuseOrClone = 3;
	constexpr const char* kWoodPaths[kBandCount] = {
		"drivables\\effects\\crate_smash.nif",
		"drivables\\effects\\crate_smash_5.nif",
		"drivables\\effects\\crate_smash_10.nif",
		"drivables\\effects\\crate_smash_15.nif",
		"drivables\\effects\\crate_smash_20.nif",
		"drivables\\effects\\crate_smash_25.nif",
		"drivables\\effects\\crate_smash_30.nif",
		"drivables\\effects\\crate_smash_35.nif",
		"drivables\\effects\\crate_smash_40.nif",
		"drivables\\effects\\crate_smash_45.nif",
		"drivables\\effects\\crate_smash_50.nif",
		"drivables\\effects\\crate_smash_55.nif",
		"drivables\\effects\\crate_smash_60.nif"
	};
	constexpr float kLifetime = 3.0f;
	void Warm();
	bool Spawn(TESObjectREFR* plant, const Impact& impact, bool wood = false);
}

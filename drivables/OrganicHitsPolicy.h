#pragma once
#include <cmath>

namespace Drivables::OrganicHits {
	//kg by TESCreature type: animal, mutated animal, insect, abomination, super mutant,
	//feral ghoul, robot, giant
	constexpr float kCreatureMass[8] = {45.0f, 90.0f, 40.0f, 350.0f, 250.0f, 60.0f, 250.0f, 800.0f};
	constexpr float kHumanMass = 80.0f;
	constexpr float kHorseMass = 450.0f;
	//a struck body is thrown aside rather than carried, only this share of its mass takes the ride's momentum
	constexpr float kMomentumShare = 0.35f;
	//a crowd slows a ride by at most this fraction of its speed per second, it never stops it outright
	constexpr float kMaxLossPerSecond = 0.3f;

	inline float BodyMass(bool creature, unsigned type, bool horse, float scale)
	{
		if (!std::isfinite(scale) || scale <= 0) scale = 1.0f;
		if (horse) return kHorseMass * scale * scale * scale;
		if (!creature) return kHumanMass * scale;
		float mass = type < 8 ? kCreatureMass[type] : kHumanMass;
		return mass * scale * scale * scale;
	}

	//log speed already given up, refilling at the per-second rate up to one second's worth
	struct LossBudget {
		float spent = 0;
	};

	inline float LossCapacity()
	{
		return -std::log(1.0f - kMaxLossPerSecond);
	}

	inline float Retain(LossBudget& budget, float vehicleMass, float struck, float elapsed)
	{
		float capacity = LossCapacity();
		if (std::isfinite(elapsed) && elapsed > 0) budget.spent -= capacity * elapsed;
		if (!(budget.spent > 0)) budget.spent = 0;
		if (!std::isfinite(struck) || !std::isfinite(vehicleMass) || struck <= 0 || vehicleMass <= 0) return 1.0f;
		float want = std::log((vehicleMass + struck) / vehicleMass);
		float room = capacity - budget.spent;
		float take = want < room ? want : room;
		if (!(take > 0)) return 1.0f;
		budget.spent += take;
		return std::exp(-take);
	}
}

#pragma once

namespace Drivables::WalkerPush {
	struct Tuning {
		float rate;
		float fullMass;
		float stopMass;
	};

	//the engine doubles a walker's shove on every body but props, traps and projectiles
	constexpr float kEngineGain = 2.0f;

	inline float Authority(const Tuning& tuning, float mass)
	{
		if (!(tuning.stopMass > tuning.fullMass)) return mass < tuning.stopMass ? 1.0f : 0.0f;
		float share = (tuning.stopMass - mass) / (tuning.stopMass - tuning.fullMass);
		if (share < 0) return 0.0f;
		return share > 1.0f ? 1.0f : share;
	}

	//share of the engine's pace-matching shove a hull of this mass takes in one step
	inline float Share(const Tuning& tuning, float mass, float dt)
	{
		if (!(mass > 0) || !(dt > 0) || !(tuning.rate > 0)) return 0.0f;
		float share = tuning.rate * dt / mass;
		return (share > 1.0f ? 1.0f : share) * Authority(tuning, mass);
	}
}

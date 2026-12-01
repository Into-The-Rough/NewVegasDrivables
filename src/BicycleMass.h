#pragma once
#include "../drivables/Config.h"
#include <cstdint>

class hkpRigidBody;

namespace Drivables::BicycleMass {
	inline bool Supports(const Config& config)
	{
		return config.bicycle && !config.motorcycle && !config.rigidDeck
			&& !config.deckPropulsion && !config.hoverBike;
	}

	inline float RiderMass(const Config& config, bool occupied)
	{
		return occupied && Supports(config) ? 80.0f : 0.0f;
	}

	void Apply(hkpRigidBody* body, const Config& config, bool occupied, uint32_t refID);
	void Release(uint32_t refID, const Config& config);
}

#pragma once
#include <cstdint>

class hkpRigidBody;

namespace Drivables::HullTouchTrace {
	struct Contact {
		float position[3] = {}, normal[3] = {}, gap = 0;
		bool oursIsA = true;
		uint32_t layer = 0;
	};

	void Update(const hkpRigidBody* body, const Contact* fresh, float dt);
}

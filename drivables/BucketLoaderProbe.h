#pragma once
#include <cstdint>

class hkpRigidBody;
struct hkTransform;

namespace Drivables::BucketLoaderProbe
{
	struct WakeTarget { UInt32 id = 0; std::uintptr_t reference = 0, body = 0, shape = 0; bool load = false; };
	struct WakeList { WakeTarget targets[16]; unsigned count = 0; };
	bool Clear(hkpRigidBody* body, const hkTransform& target, float arcMargin,
		const hkpRigidBody* const ownBodies[4], WakeList* wake = nullptr);
	bool Wake(const WakeTarget& target);
}

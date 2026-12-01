#pragma once

class NiAVObject;

namespace Drivables {
	struct BicycleRider;

	namespace WheelchairRider {
		void Reset();
		bool Apply(BicycleRider& rider, NiAVObject* frame, float speed, float dt, bool weaponArm);
	}
}

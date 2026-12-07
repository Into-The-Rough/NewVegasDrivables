#pragma once

#include <cmath>

namespace DeckCarve {
	struct Trucks {
		float leanLimit = 0;
		float targetLean = 0;
		float response = 1;
		float lockTangent = 0;
		float speedAtLockSquared = 0;

		float Angle(float lean, float speedSquared) const
		{
			return leanLimit > 0 && speedAtLockSquared > 0
				? std::atan(-lean / leanLimit * lockTangent * speedAtLockSquared / (speedAtLockSquared + speedSquared))
				: 0;
		}
	};

	inline Trucks Prepare(float pressure, float support, float leanLimit, float truckLock,
		float wheelbase, float lateralG, float speedSquared)
	{
		Trucks trucks;
		trucks.lockTangent = std::tan(truckLock);
		//opposing trucks produce curvature 2*tan(angle)/wheelbase
		if (trucks.lockTangent > 0 && wheelbase > 0 && lateralG > 0)
			trucks.speedAtLockSquared = 0.5f * wheelbase * lateralG * 9.81f / trucks.lockTangent;
		float lowSpeed = trucks.speedAtLockSquared > 0
			? trucks.speedAtLockSquared / (trucks.speedAtLockSquared + speedSquared)
			: 0;
		trucks.leanLimit = leanLimit;
		trucks.targetLean = -leanLimit * pressure * (0.5f + 0.5f * std::fabs(pressure)) * support;
		trucks.response = 1.20f + 0.45f * lowSpeed;
		return trucks;
	}
}

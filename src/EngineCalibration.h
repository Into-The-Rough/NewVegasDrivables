#pragma once

#include "../dynamics/DynamicsCore.h"

namespace DrivingDynamics {
	inline void FitEngine(Parameters& p, bool pedalBike, float inertia)
	{
		p.engineInertia = pedalBike ? 0.15f : 0.32f + p.engineTorque * 0.0002f;
		if (pedalBike) {
			p.engineFriction = 0.30f;
			p.engineFrictionRPM = 0.10f;
			p.engineIdleTorque = 0;
			p.engineIdleGain = 0;
		} else if (!p.bicycle && p.engineTorque < 110.0f) {
			//car-sized pumping losses would consume a small engine's entire output
			float scale = p.engineTorque / 110.0f;
			p.engineFriction *= scale;
			p.engineFrictionRPM *= scale;
			p.engineIdleTorque *= scale;
			p.engineIdleGain *= scale;
			p.engineInertia *= scale;
		}
		if (Finite(inertia) && inertia > 0) p.engineInertia = inertia;
		p.clutchCapacity = p.engineTorque * 1.65f;
	}
}

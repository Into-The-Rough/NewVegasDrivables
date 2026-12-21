#pragma once

#include "../dynamics/DynamicsCore.h"

namespace DrivingDynamics {
	//seconds of full power the flywheel holds at the redline
	constexpr float kFlywheelSeconds = 0.45f;

	inline void FitEngine(Parameters& p, bool pedalBike, float inertia, bool tyreDriven = true)
	{
		p.engineInertia = pedalBike ? 0.15f : 0.32f + p.engineTorque * 0.0002f;
		if (pedalBike) {
			p.engineFriction = 0.30f;
			p.engineFrictionRPM = 0.10f;
			p.engineIdleTorque = 0;
			p.engineIdleGain = 0;
		} else {
			if (p.engineTorque < 110.0f) {
				//car-sized pumping losses would consume a small engine's entire output
				float scale = p.engineTorque / 110.0f;
				p.engineFriction *= scale;
				p.engineFrictionRPM *= scale;
				p.engineIdleTorque *= scale;
				p.engineIdleGain *= scale;
				p.engineInertia *= scale;
			}
			if (tyreDriven && p.gearCount > 1 && p.engineMaxRPM > 1.0f) {
				float sized = kFlywheelSeconds * 2.0f * p.engineTorque / RPMToOmega(p.engineMaxRPM);
				if (sized < p.engineInertia) p.engineInertia = sized;
			}
		}
		if (Finite(inertia) && inertia > 0) p.engineInertia = inertia;
	}

	//clutch grip as a multiple of the engine's rated torque and of its boosted torque
	constexpr float kClutchRated = 1.65f;
	constexpr float kClutchBoosted = 1.1f;

	inline void FitClutch(Parameters& p, bool boost)
	{
		float boosted = boost ? p.boostTorque * kClutchBoosted : 0;
		p.clutchCapacity = p.engineTorque * (boosted > kClutchRated ? boosted : kClutchRated);
	}
}

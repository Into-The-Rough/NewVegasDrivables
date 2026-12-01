#pragma once
#include "nvse/GameObjects.h"

namespace Drivables { struct Config; }

namespace Drivables::BrakeGlow
{
	struct Wheel
	{
		float brakeTorque = 0;	//applied, Nm
		float wheelOmega = 0;	//rad/s
	};
	//heats each disc from its braking power against a quarter of the car's weight at the reference speed,
	//cools it with airflow, lights the rotor glow map by emissive colour
	void Update(TESObjectREFR* vehicle, const Config& config, const Wheel* wheels, unsigned count,
		float speed, float dt);
	float Heat(unsigned wheel);
}

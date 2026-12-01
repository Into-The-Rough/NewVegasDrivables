#pragma once
#include "../dynamics/BoatDynamics.h"

class TESObjectREFR;

namespace Drivables
{
	struct Config;

	namespace BoatRuntime
	{
		bool Step(BoatDynamics::State& state, const Config& config,
			TESObjectREFR* vehicle, float dt, float throttle, float steer);
	}
}

#pragma once
#include "nvse/GameObjects.h"

namespace Drivables { struct Config; }

namespace Drivables::TyreSparks
{
	struct Wheel
	{
		float flat = 0;
		float support = 0;
		unsigned char surface = 0;
	};
	//drives the authored TyreSparks emitters under each road wheel, rims on hard ground throw sparks
	void Update(TESObjectREFR* vehicle, const Config& config, const Wheel* wheels, unsigned count,
		float speed, float dt);
	void Silence(TESObjectREFR* vehicle);
}

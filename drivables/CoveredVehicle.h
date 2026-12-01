#pragma once
#include "Config.h"

class TESObjectREFR;

namespace Drivables::CoveredVehicle
{
	constexpr UInt32 kHotrodParentLocal = 0xCB7;
	constexpr UInt32 kInterceptorParentLocal = 0xCC4;
	void Bind(UInt8 modIndex);
	bool Activate(TESObjectREFR* target, TESObjectREFR* activator);
	void Update(float dt);
	void Reset();
}

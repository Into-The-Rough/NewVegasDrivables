#pragma once
#include "Config.h"

class TESObjectREFR;

namespace Drivables::BuriedHighwayman
{
	constexpr UInt32 kWreck = 0x15492B;
	void Bind(UInt8 modIndex);
	bool Activate(TESObjectREFR* target, TESObjectREFR* activator);
	void Update();
	void Reset();
}

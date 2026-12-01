#pragma once

class TESObjectREFR;

namespace Drivables::PrimmDeathCar
{
	void Bind(UInt8 modIndex);
	void Reset();
	void Update(float dt);
	bool Activate(TESObjectREFR* target, TESObjectREFR* activator);
}

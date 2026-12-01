#pragma once
#include "RoadsideFx.h"

namespace Drivables::RoadsideMailbox
{
	void Bind(unsigned char modIndex);
	bool Damage(TESObjectREFR* ref, const RoadsideFx::Impact& impact);
	void Reset();
}

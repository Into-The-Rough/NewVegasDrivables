#pragma once
#include "internal/base_defs.h"

class Actor;
class TESObjectREFR;

namespace Drivables::ParkedDiscoveryAccess
{
	bool Occupied(UInt32 refID);
	void ConvertSeed(Actor* actor);
	void UpdateSmoke(TESObjectREFR* vehicle);
	UInt8 FlatMask(UInt32 refID);
	bool GlassEnabled();
	bool DoorsEnabled();
}

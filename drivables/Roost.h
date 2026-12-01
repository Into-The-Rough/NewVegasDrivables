#pragma once
#include "nvse/GameObjects.h"

class NiAVObject;

namespace Drivables::Roost {
	//per ride frame, drives the clod and dust emitters from rear slip on loose ground and
	//peppers actors standing in the fan behind the player's bike
	void Update(TESObjectREFR* vehicle, float dt);
	void Reset(NiAVObject* root);
}

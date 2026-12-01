#pragma once
#include "nvse/GameObjects.h"

namespace Drivables::CombatTargetWatch {
	void InitHooks();
	//rider 0 is the player, the rest its seated companions
	void WatchPlayerRiders(Actor* const* riders, UInt32 count);
	void ClearPlayerRiders();
	void WatchAiDriver(UInt32 bank, Actor* driver);
	void ClearAll();
	bool TakeAiWake(UInt32 bank);
	UInt32 TakePlayerAttackers(UInt32* refIDs, UInt32 capacity);
	UInt32 TakeHits();
}

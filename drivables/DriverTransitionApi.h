#pragma once
#include "DriverSeatApi.h"

class Actor;
class TESObjectREFR;
struct NiVector3;

namespace Drivables
{
	void BeginSeatedRiderExitBlend(Actor* player);
	void BeginHorseRiderExitBlend(Actor* player, const NiVector3& landing);
	//rate 0 plays the clip at the rider's own pace
	float BeginSeatedRiderDismount(Actor* rider, float rate = 0);
	float SeatedRiderTransitionSeconds();
	bool SeatedRiderTransitionActive();
	void HolsterCarDriverWeapon(Actor* player);
}

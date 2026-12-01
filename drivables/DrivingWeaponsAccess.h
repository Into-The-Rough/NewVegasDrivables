#pragma once
#include "ShipWeapons.h"

class TESForm;
struct NiVector3;

namespace Drivables
{
	bool KeyHeld(UInt32 scancode);
	bool CameraAimRay(NiVector3& origin, NiVector3& direction);
	ShipWeapons::Shot FireAimedVehicleWeapon(TESObjectREFR* vehicle, TESForm* weapon,
		const float* direction, bool valid, bool missile, UInt32 targetID,
		const ShipWeapons::LaunchOptions& options);
}

#pragma once
#include "ShipWeapons.h"

class TESForm;
class TESObjectREFR;

namespace Drivables::MissileRideAccess
{
	struct Token
	{
		unsigned generation;
		const void* bank;
		UInt32 vehicleID, identity;
	};

	Token Capture(TESObjectREFR* vehicle);
	TESObjectREFR* Resolve(const Token& token);
	ShipWeapons::Shot FireAimed(TESObjectREFR* vehicle, TESForm* weapon, const float* direction,
		bool valid, UInt32 targetID, const ShipWeapons::LaunchOptions& options);
	void ApplyRecoil(bool bomb);
	void OnGuidedLaunch(UInt32 vehicleID, ShipWeapons::Shot shot);
}

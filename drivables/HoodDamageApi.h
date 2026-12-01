#pragma once

namespace Drivables
{
	bool HoodDamageEnabled(TESObjectREFR* vehicle);
	bool MissingHood(UInt32 refID);
	UInt8* FindHoodBone(TESObjectREFR* vehicle);
	void ApplyHoodShot(TESObjectREFR* vehicle);
	bool HoodHitCheck(TESObjectREFR* vehicle, const NiVector3& position);
}

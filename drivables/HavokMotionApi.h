#pragma once

class TESObjectREFR;
struct AlignedVector4;
typedef AlignedVector4 hkVector4;

namespace Drivables
{
	constexpr float kHavokPerGameVel = 0.0699219f;
	bool HkActive();
	void HkApplyBodyImpulse(const hkVector4& linear, const hkVector4& angular);
	bool HkFollowerUpdate(TESObjectREFR* vehicle, float dt);
	void HkPoseVehicle(TESObjectREFR* vehicle);
}

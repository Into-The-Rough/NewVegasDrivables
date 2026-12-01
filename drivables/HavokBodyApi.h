#pragma once
#include "HavokMotionApi.h"

namespace Drivables
{
	constexpr UInt32 kFunc_ApplyLinearImpulse = 0x9B0C50;
	constexpr UInt32 kFunc_ActivateEntity = 0xC9C1D0;
	extern float s_hkImpScale;
	bool HkSetVerticalVelocity(float metresPerSecond);
	//changes the body's linear velocity by these m/s along each world axis
	void HkApplySpeedChange(UInt8* worldObject, float massInv, float x, float y, float z);
	//m/s2 a hull falls at, in the m/s HkSetVerticalVelocity takes
	float HkFallGravity();
	//both outputs are required, including when no body is found
	UInt8* HkResolveBody(TESObjectREFR* ref, UInt8** outWorldObj, NiAVObject** outRoot);
	UInt8* HkResolveBodyByID(UInt32 refID, UInt8** outWorldObj, NiAVObject** outRoot,
		TESObjectREFR** outRef = nullptr);
	UInt32 VehicleFilterInfo(TESObjectREFR* veh, UInt8 layer);
	void HkApplySuspensionImpulse(UInt8* worldObject, float vertical, float torqueX, float torqueY);
	//the ride's next frame samples its spring and drive rates afresh
	void HkForgetRates();
	//actors whose standing capsule the hull passed through this frame, main thread
	UInt32 HkBipedContactsThisFrame(UInt32* refIDs, UInt32 max);
}

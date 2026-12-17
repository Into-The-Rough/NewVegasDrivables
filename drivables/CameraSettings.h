#pragma once

namespace Drivables
{
	constexpr UInt32 kSetting_ChaseCameraMax = 0x11CD568;		//Setting, float value at +4
	constexpr UInt32 kSetting_VanityWheelMin = 0x11CDA94;
	constexpr UInt32 kSetting_OverShoulderPosX = 0x11CDC5C;
	constexpr UInt32 kSetting_OverShoulderPosZ = 0x11CDC44;
	//engine third person zoom distance, the chase point the camera direction is taken from
	constexpr UInt32 kEngine_ChaseZoom = 0x11E0B5C;
	constexpr UInt32 kAddr_TogglePOV = 0x950110;				//thiscall(pc, bool firstPerson)

	void BlendOnFootFraming(float weight, float& distance, float& shoulderX, float& shoulderZ);
}

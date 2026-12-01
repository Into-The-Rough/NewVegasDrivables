#pragma once

#include "drivables/BicycleHandPoseData.h"

namespace Drivables
{
	static_assert(BicycleHandPose::kBoneCount <= sizeof(UInt32) * 8);
	struct BicycleHandGrip
	{
		NiNode* root = nullptr;
		NiAVObject* bones[BicycleHandPose::kBoneCount] = {};
		NiAVObject* hands[2] = {};
		NiMatrix33 base[BicycleHandPose::kBoneCount];
		UInt32 written = 0;
		UInt32 epoch = 0;
		bool resolved = false;
	};
}

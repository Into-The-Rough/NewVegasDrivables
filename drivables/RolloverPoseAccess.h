#pragma once
#include "RolloverPose.h"

namespace Drivables::RolloverPoseAccess
{
	void Settled(TESObjectREFR* vehicle);
	void RetainRecoveryMotion(RolloverPose::Motion motion);
	void FinishRecoveryPresentation(RolloverPose::Attitude& attitude);
}

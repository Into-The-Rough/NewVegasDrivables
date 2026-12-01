#pragma once

//dev diagnostic: npc bicycle rider skeleton and skin health per visual pass

namespace Drivables {
	struct BicycleRider;
}

namespace RiderVisualDiag {
	enum BoneOutcome : unsigned {
		kBoneRestored,
		kBoneFresh,
		kBoneSameFrame,
		kBoneNew,
		kBoneUntracked,
		kBoneOutcomes
	};

	void PassBegin(Drivables::BicycleRider& r, Actor* actor, void* caller);
	void PassEnd(Drivables::BicycleRider& r, Actor* actor, bool applied);
	//foreign is the angle between the bone's local rotation and our last write when the restore was refused
	void Bone(Drivables::BicycleRider& r, NiAVObject* node, BoneOutcome outcome, float foreignDegrees, UInt32 poseFrame);
	void Forget(Drivables::BicycleRider& r);
	float AngleDegrees(const NiMatrix33& a, const NiMatrix33& b);
}

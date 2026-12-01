#pragma once

class NiAVObject;
struct NiVector3;
struct NiMatrix33;

namespace Drivables
{
	struct BicycleRider;
	bool AimBicycleRiderNode(BicycleRider* rider, NiAVObject* node, const NiVector3& childWorld,
		const NiVector3& targetWorld);
	//a rider gets its arm writes recorded so the next pass solves from the pose it found
	bool SolveRiderArm(NiAVObject* upperArm, NiAVObject* forearm, NiAVObject* hand,
		const NiVector3& target, const NiVector3& pole, const NiVector3& poleFallback,
		const NiMatrix33* handWorldRotation, float& miss, BicycleRider* rider = nullptr);
	float SolveRiderLeg(BicycleRider& rider, bool left, const NiVector3& target,
		const NiVector3& forward, const NiVector3& up, const NiVector3& outward);
}

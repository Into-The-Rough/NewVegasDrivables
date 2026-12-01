#pragma once

namespace Drivables::BicycleFall
{
	constexpr unsigned kPoseCapacity = 24;
	struct Pose
	{
		NiNode* root = nullptr;
		NiTransform world;
		NiTransform local[kPoseCapacity];
		bool present[kPoseCapacity] = {};
		hkVector4 linear, angular, centre;
	};
	bool CapturePose(Actor* actor, NiNode* ridingRoot, Pose& pose);
	bool Capture(Actor* actor, NiNode* ridingRoot, hkpRigidBody* vehicle, Pose& pose);
	bool Restore(Actor* actor, const Pose& pose);
	unsigned InheritMotion(Actor* actor, const Pose& pose);
	bool Separated(Actor* actor, hkpRigidBody* vehicle, bhkCharacterController* controller);
}

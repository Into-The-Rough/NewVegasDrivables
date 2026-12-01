#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/RiderAnim.h"
#include "drivables/CycleAnim.h"
#include "drivables/CycleMountPose.h"
#include "camera/CameraRotation.h"
#include <cstring>

namespace Drivables::CycleMountPose {
	//an npc rider's own pack carries its transition, the player's is the player machine
	static const CycleTransition::State* TransitionOf(const BicycleRider* rider, Actor* actor)
	{
		if (rider && rider->cyclePack) return CycleAnim::Active(*rider->cyclePack) ? &CycleAnim::Transition(*rider->cyclePack) : nullptr;
		return actor == PlayerCharacter::GetSingleton() && CycleAnim::Active() ? &CycleAnim::Transition() : nullptr;
	}

	static float SeatWeight(const CycleTransition::State* transition)
	{
		return transition ? CycleTransition::SeatWeight(*transition) : 1;
	}

	static float HandWeight(const CycleTransition::State* transition, bool left)
	{
		if (!transition) return 1;
		bool right = transition->kind == CycleTransition::kMount && transition->fromRight;
		return left != right ? CycleTransition::LeftHandWeight(*transition) : SeatWeight(transition);
	}

	float SeatWeight(Actor* actor) { return SeatWeight(TransitionOf(nullptr, actor)); }
	float HandWeight(Actor* actor, bool left) { return HandWeight(TransitionOf(nullptr, actor), left); }
	float SeatWeight(const BicycleRider& rider, Actor* actor) { return SeatWeight(TransitionOf(&rider, actor)); }
	float HandWeight(const BicycleRider& rider, Actor* actor, bool left) { return HandWeight(TransitionOf(&rider, actor), left); }

	static void Blend(BicycleRider& rider, NiAVObject* node, float weight)
	{
		if (!node || weight >= 1) return;
		for (uint32_t id = 0; id < kRiderLedgerBones; ++id) {
			if (RiderLedgerNode(rider, id) != node) continue;
			if (!(rider.ledger.committed & (1u << id))
				|| memcmp(&node->LocalRotate(), &rider.ledger.written[id], sizeof(NiMatrix33))) return;
			NiMatrix33 rotation(rider.ledger.base[id]);
			if (weight > 0) BlendCameraRotation(rotation, node->LocalRotate(), weight, rotation);
			node->LocalRotate() = rotation;
			CommitRiderBone(rider, node);
			return;
		}
	}

	void Arms(BicycleRider& rider, Actor* actor)
	{
		float left = HandWeight(rider, actor, true), right = HandWeight(rider, actor, false);
		if (left >= 1 && right >= 1) return;
		auto& nodes = rider.nodes;
		NiAVObject* arms[] = {nodes.clavicleL, nodes.upperArmL, nodes.upArmTwistL, nodes.forearmL, nodes.handL,
			nodes.clavicleR, nodes.upperArmR, nodes.upArmTwistR, nodes.forearmR, nodes.handR};
		for (uint32_t i = 0; i < 10; ++i) Blend(rider, arms[i], i < 5 ? left : right);
		if (nodes.clavicleL) UpdateSceneObject((UInt8*)nodes.clavicleL);
		if (nodes.clavicleR) UpdateSceneObject((UInt8*)nodes.clavicleR);
	}

	void Legs(BicycleRider& rider, Actor* actor)
	{
		float weight = SeatWeight(rider, actor);
		if (weight >= 1) return;
		auto& nodes = rider.legNodes;
		NiAVObject* legs[] = {nodes.thighL, nodes.calfL, nodes.footL, nodes.toeL,
			nodes.thighR, nodes.calfR, nodes.footR, nodes.toeR};
		for (auto node : legs) Blend(rider, node, weight);
		if (nodes.thighL) UpdateSceneObject((UInt8*)nodes.thighL);
		if (nodes.thighR) UpdateSceneObject((UInt8*)nodes.thighR);
	}
}

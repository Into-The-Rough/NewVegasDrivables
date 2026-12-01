#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/BarPostureCore.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/RiderAnim.h"
#include "drivables/BarPosture.h"
#include "drivables/Log.h"

namespace Drivables::BarPosture {
	using namespace BarPostureCore;

	struct Last {
		Chest chest;
		Collar collar[2];
		float held = 0;
		bool seated[2] = {};
	};

	static Last s_last;

	static Vec3 ToCore(const NiVector3& v) { return {v.x, v.y, v.z}; }

	static Mat3 ToCore(const NiMatrix33& m)
	{
		Mat3 out;
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) out.m[r][c] = m.cr[r][c];
		return out;
	}

	//world rotation from the parent, the cached one is stale after a restore
	static Mat3 World(NiAVObject* node)
	{
		return Mul(ToCore(node->m_parent->m_transformWorld.rotate), ToCore(node->m_transformLocal.rotate));
	}

	static void Write(BicycleRider& rider, NiAVObject* node, const Mat3& local)
	{
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				if (!std::isfinite(local.m[r][c])) return;
		ClaimRiderBone(rider, node);
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) node->m_transformLocal.rotate.cr[r][c] = local.m[r][c];
		CommitRiderBone(rider, node);
		UpdateSceneObject((UInt8*)node);
	}

	static void SetWorld(BicycleRider& rider, NiAVObject* node, const Mat3& world)
	{
		if (!node || !node->m_parent) return;
		Write(rider, node, Mul(Transposed(ToCore(node->m_parent->m_transformWorld.rotate)), world));
	}

	static void Turn(BicycleRider& rider, NiAVObject* node, const Mat3& delta)
	{
		if (!node || !node->m_parent) return;
		SetWorld(rider, node, Mul(delta, World(node)));
	}

	void SquareChest(BicycleRider& rider, const NiVector3& gripL, const NiVector3& gripR, const NiVector3& up, float held)
	{
		BicycleRiderNodes& n = rider.nodes;
		s_last.chest = Chest();
		s_last.held = held;
		if (held <= 0 || !n.upperArmL || !n.upperArmR) return;
		Vec3 u = ToCore(up), side = Sub(ToCore(gripL), ToCore(gripR));
		side = AddScaled(side, u, -Dot(side, u));
		if (!Normalize(side)) return;
		Vec3 forward = Cross(side, u);
		Chest chest = Square(ToCore(n.upperArmL->m_transformWorld.translate), ToCore(n.upperArmR->m_transformWorld.translate), side, forward, u);
		chest.yaw *= held;
		chest.roll *= held;
		s_last.chest = chest;
		bool keepHead = n.head && n.head->m_parent;
		Mat3 head = keepHead ? World(n.head) : Mat3();
		NiAVObject* spine[] = {n.spine, n.spine1, n.spine2};
		Mat3 yaw = BarPostureCore::AxisAngle(u, chest.yaw / 3), roll = BarPostureCore::AxisAngle(forward, chest.roll / 3);
		for (NiAVObject* bone : spine) Turn(rider, bone, yaw);
		for (NiAVObject* bone : spine) Turn(rider, bone, roll);
		if (keepHead) SetWorld(rider, n.head, head);
	}

	void ShareCollar(BicycleRider& rider, bool left, const NiVector3& grip)
	{
		BicycleRiderNodes& n = rider.nodes;
		NiAVObject* collar = left ? n.clavicleL : n.clavicleR;
		NiAVObject* upper = left ? n.upperArmL : n.upperArmR;
		NiAVObject* fore = left ? n.forearmL : n.forearmR;
		NiAVObject* hand = left ? n.handL : n.handR;
		Collar& out = s_last.collar[left ? 0 : 1];
		out = Collar();
		if (!collar || !upper || !fore || !hand || !n.spine2) return;
		Vec3 root = ToCore(collar->m_transformWorld.translate), shoulder = ToCore(upper->m_transformWorld.translate);
		Vec3 elbow = ToCore(fore->m_transformWorld.translate), target = ToCore(grip);
		Vec3 along = Sub(shoulder, root);
		if (!Normalize(along)) return;
		float arm = Length(Sub(elbow, shoulder)) + Length(Sub(ToCore(hand->m_transformWorld.translate), elbow));
		Mat3 turn = CollarTurn(Column(ToCore(n.spine2->m_transformWorld.rotate), 0), along, Sub(target, root),
			Length(Sub(target, shoulder)), arm, out);
		if (out.turn != 0 || out.lift != 0) Turn(rider, collar, turn);
	}

	void SeatArm(BicycleRider& rider, bool left, const NiMatrix33* handWorld)
	{
		BicycleRiderNodes& n = rider.nodes;
		NiAVObject* collar = left ? n.clavicleL : n.clavicleR;
		NiAVObject* upper = left ? n.upperArmL : n.upperArmR;
		NiAVObject* cap = left ? n.upArmTwistL : n.upArmTwistR;
		NiAVObject* fore = left ? n.forearmL : n.forearmR;
		NiAVObject* hand = left ? n.handL : n.handR;
		s_last.seated[left ? 0 : 1] = false;
		if (!collar || !upper || !fore || !hand || !hand->m_parent) return;
		Mat3 upperWorld, foreWorld, held = handWorld ? ToCore(*handWorld) : World(hand);
		if (!ArmFrames(ToCore(upper->m_transformWorld.translate), ToCore(fore->m_transformWorld.translate),
				ToCore(hand->m_transformWorld.translate), left, upperWorld, foreWorld))
			return;
		SetWorld(rider, upper, upperWorld);
		SetWorld(rider, fore, foreWorld);
		SetWorld(rider, hand, held);
		if (cap && cap->m_parent == upper) Write(rider, cap, CapLocal(ToCore(collar->m_transformWorld.rotate), upperWorld, left));
		s_last.seated[left ? 0 : 1] = true;
	}

	void Trace()
	{
		constexpr float kDeg = 57.29578f;
		Log("bar posture: held %.2f chest yaw %.1f roll %.1f collar turn %.1f/%.1f lift %.1f/%.1f arms on hinge %u/%u",
			s_last.held, s_last.chest.yaw * kDeg, s_last.chest.roll * kDeg, s_last.collar[0].turn * kDeg, s_last.collar[1].turn * kDeg,
			s_last.collar[0].lift * kDeg, s_last.collar[1].lift * kDeg, s_last.seated[0] ? 1u : 0u, s_last.seated[1] ? 1u : 0u);
	}
}

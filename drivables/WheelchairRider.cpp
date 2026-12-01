#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/SkidMarks.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/RiderAnim.h"
#include "drivables/RiderArmIK.h"
#include "drivables/Log.h"
#include "WheelchairRider.h"
#include "dynamics/WheelchairPose.h"
#include <cstdint>
#include <cstring>

namespace Drivables::WheelchairRider {
	static float s_phase = 0;
	static uint32_t s_frame = 0;
	static bool s_logged = false;
	static uint32_t s_samples = 0;
	constexpr float kElbowBack = -30.1f, kElbowOut = 3.5f, kElbowUp = -39.35f;

	void Reset()
	{
		s_phase = 0;
		s_frame = 0;
		s_logged = false;
		s_samples = 0;
	}

	static NiVector3 Point(const NiTransform& frame, const RiderIK::Vec3& local)
	{
		NiVector3 result = frame.translate;
		result.x += frame.scale * (frame.rotate.cr[0][0] * local.x + frame.rotate.cr[0][1] * local.y + frame.rotate.cr[0][2] * local.z);
		result.y += frame.scale * (frame.rotate.cr[1][0] * local.x + frame.rotate.cr[1][1] * local.y + frame.rotate.cr[1][2] * local.z);
		result.z += frame.scale * (frame.rotate.cr[2][0] * local.x + frame.rotate.cr[2][1] * local.y + frame.rotate.cr[2][2] * local.z);
		return result;
	}

	static bool AlignElbow(BicycleRider& rider, NiAVObject* upper, NiAVObject* fore, NiAVObject* hand,
		const NiVector3& target, const NiVector3& pole, const NiVector3& outward)
	{
		auto vector = [](const NiVector3& p) {
			return RiderIK::Vec3{p.x, p.y, p.z};
		};
		RiderIK::Vec3 shoulder = vector(upper->m_transformWorld.translate);
		RiderIK::TwoBone solve;
		if (!RiderIK::SolveTwoBone(shoulder, vector(fore->m_transformWorld.translate), vector(hand->m_transformWorld.translate),
				vector(target), vector(pole), vector(outward), solve)) return false;
		if (!AimBicycleRiderNode(&rider, upper, fore->m_transformWorld.translate, {solve.joint.x, solve.joint.y, solve.joint.z})) return false;
		RiderIK::Vec3 axis = RiderIK::Sub(solve.joint, shoulder);
		if (!RiderIK::Normalize(axis)) return false;
		//the vanilla elbow flexes toward local -y around local z
		const auto& rotation = upper->m_transformWorld.rotate;
		RiderIK::Vec3 bend = {-rotation.cr[0][1], -rotation.cr[1][1], -rotation.cr[2][1]};
		RiderIK::Vec3 desired = RiderIK::Sub(vector(target), shoulder);
		bend = RiderIK::AddScaled(bend, axis, -RiderIK::Dot(bend, axis));
		desired = RiderIK::AddScaled(desired, axis, -RiderIK::Dot(desired, axis));
		if (!RiderIK::Normalize(bend) || !RiderIK::Normalize(desired)) return false;
		constexpr float kAimDistance = 128.0f;
		auto point = [&](const RiderIK::Vec3& v) {
			return NiVector3{shoulder.x + v.x * kAimDistance, shoulder.y + v.y * kAimDistance, shoulder.z + v.z * kAimDistance};
		};
		if (RiderIK::Dot(bend, desired) < -0.99f) {
			RiderIK::Vec3 middle = {axis.y * bend.z - axis.z * bend.y, axis.z * bend.x - axis.x * bend.z, axis.x * bend.y - axis.y * bend.x};
			if (!AimBicycleRiderNode(&rider, upper, point(bend), point(middle))) return false;
			bend = middle;
		}
		return AimBicycleRiderNode(&rider, upper, point(bend), point(desired));
	}

	bool Apply(BicycleRider& rider, NiAVObject* frame, float speed, float dt, bool weaponArm)
	{
		if (!frame || !std::isfinite(frame->m_transformWorld.scale) || frame->m_transformWorld.scale <= 0) return false;
		if (s_frame != RiderPoseFrame()) {
			s_frame = RiderPoseFrame();
			if (s_samples < 120) ++s_samples;
			WheelchairPose::Advance(s_phase, speed, dt);
		}
		const NiTransform& world = frame->m_transformWorld;
		NiVector3 forward = {world.rotate.cr[0][0], world.rotate.cr[1][0], world.rotate.cr[2][0]};
		NiVector3 up = {world.rotate.cr[0][2], world.rotate.cr[1][2], world.rotate.cr[2][2]};
		NiVector3 plateUp = {up.x * WheelchairPose::kPlateRun - forward.x * WheelchairPose::kPlateRise,
			up.y * WheelchairPose::kPlateRun - forward.y * WheelchairPose::kPlateRise,
			up.z * WheelchairPose::kPlateRun - forward.z * WheelchairPose::kPlateRise};
		NiVector3 plateForward = {forward.x * WheelchairPose::kPlateRun + up.x * WheelchairPose::kPlateRise,
			forward.y * WheelchairPose::kPlateRun + up.y * WheelchairPose::kPlateRise,
			forward.z * WheelchairPose::kPlateRun + up.z * WheelchairPose::kPlateRise};
		NiAVObject* upper[2] = {rider.nodes.upperArmL, rider.nodes.upperArmR};
		NiAVObject* fore[2] = {rider.nodes.forearmL, rider.nodes.forearmR};
		NiAVObject* hand[2] = {rider.nodes.handL, rider.nodes.handR};
		float armMiss = 0, footMiss = 0;
		for (unsigned i = 0; i < 2; ++i) {
			float side = i ? -1.0f : 1.0f;
			NiVector3 outward = {world.rotate.cr[0][1] * side, world.rotate.cr[1][1] * side, world.rotate.cr[2][1] * side};
			float miss = SolveRiderLeg(rider, i == 0, Point(world, WheelchairPose::Ankle(i == 0)), plateForward, plateUp, outward);
			if (miss > footMiss) footMiss = miss;
			if (i == 1 && weaponArm) continue;
			if (!upper[i] || !fore[i] || !hand[i]) return false;
			NiVector3 pole = upper[i]->m_transformWorld.translate;
			pole.x += (forward.x * kElbowBack + outward.x * kElbowOut + up.x * kElbowUp) * world.scale;
			pole.y += (forward.y * kElbowBack + outward.y * kElbowOut + up.y * kElbowUp) * world.scale;
			pole.z += (forward.z * kElbowBack + outward.z * kElbowOut + up.z * kElbowUp) * world.scale;
			auto target = WheelchairPose::Hand(s_phase, i == 0);
			NiMatrix33 local, rotation(world.rotate);
			memcpy(&local, target.rotation, sizeof(local));
			rotation.MultiplyMatrices(local);
			NiVector3 wrist = Point(world, target.wrist);
			if (!AlignElbow(rider, upper[i], fore[i], hand[i], wrist, pole, outward)) return false;
			SolveRiderArm(upper[i], fore[i], hand[i], wrist,
				pole, outward, &rotation, miss, &rider);
			if (miss > armMiss) armMiss = miss;
		}
		if (!s_logged && s_samples >= 15 && ((armMiss < 0.5f && footMiss < 0.5f) || s_samples >= 120)) {
			s_logged = true;
			Log("wheelchair pose: palm residual %.2f feet %.2f after %u frames", armMiss, footMiss, s_samples);
		}
		return armMiss < 0.5f && footMiss < 0.5f;
	}
}

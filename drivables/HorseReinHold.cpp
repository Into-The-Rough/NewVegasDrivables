#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/netimmerse.h"
#include "drivables/HorseReinHold.h"
#include "drivables/HorseAnimTrace.h"
#include "drivables/SceneApi.h"
#include "dynamics/ReinHold.h"
#include <cmath>

namespace HorseReinHold {
	constexpr float kReinEase = 0.18f;
	constexpr float kMaxCatenarySag = 4.5f;
	struct BlendSlot {
		UInt32 horseID = 0;
		float blend[2] = {};
	};
	static BlendSlot s_blends[16];

	static BlendSlot* SlotFor(UInt32 horseID)
	{
		if (!horseID) return nullptr;
		BlendSlot* freeSlot = nullptr;
		for (auto& slot : s_blends) {
			if (slot.horseID == horseID) return &slot;
			if (!slot.horseID && !freeSlot) freeSlot = &slot;
		}
		if (!freeSlot) freeSlot = &s_blends[0];
		*freeSlot = {horseID, {0, 0}};
		return freeSlot;
	}

	void Clear(unsigned horseID)
	{
		if (!horseID) {
			for (auto& slot : s_blends) slot = {};
			return;
		}
		for (auto& slot : s_blends)
			if (slot.horseID == horseID) slot = {};
	}

	static void Orthonormalize(NiMatrix33& m)
	{
		float xLen = std::sqrt(m.cr[0][0] * m.cr[0][0] + m.cr[1][0] * m.cr[1][0] + m.cr[2][0] * m.cr[2][0]);
		if (!(xLen > 0.0001f)) return;
		for (unsigned r = 0; r < 3; r++) m.cr[r][0] /= xLen;
		float dot = m.cr[0][0] * m.cr[0][1] + m.cr[1][0] * m.cr[1][1] + m.cr[2][0] * m.cr[2][1];
		for (unsigned r = 0; r < 3; r++) m.cr[r][1] -= dot * m.cr[r][0];
		float yLen = std::sqrt(m.cr[0][1] * m.cr[0][1] + m.cr[1][1] * m.cr[1][1] + m.cr[2][1] * m.cr[2][1]);
		if (!(yLen > 0.0001f)) return;
		for (unsigned r = 0; r < 3; r++) m.cr[r][1] /= yLen;
		m.cr[0][2] = m.cr[1][0] * m.cr[2][1] - m.cr[2][0] * m.cr[1][1];
		m.cr[1][2] = m.cr[2][0] * m.cr[0][1] - m.cr[0][0] * m.cr[2][1];
		m.cr[2][2] = m.cr[0][0] * m.cr[1][1] - m.cr[1][0] * m.cr[0][1];
	}

	static bool Usable(NiAVObject* object)
	{
		if (!object) return false;
		const NiTransform& world = object->m_transformWorld;
		for (unsigned r = 0; r < 3; r++)
			for (unsigned c = 0; c < 3; c++)
				if (!std::isfinite(world.rotate.cr[r][c])) return false;
		return std::isfinite(world.translate.x) && std::isfinite(world.translate.y) && std::isfinite(world.translate.z)
			&& std::isfinite(world.scale) && world.scale > 0.001f;
	}

	static ReinHold::Vec3 At(NiAVObject* object)
	{
		const NiVector3& point = object->WorldTranslate();
		return {point.x, point.y, point.z};
	}

	static HorseAnimTrace::Point TracePoint(NiAVObject* object)
	{
		const NiVector3& point = object->WorldTranslate();
		return {point.x, point.y, point.z};
	}

	void Apply(TESObjectREFR* horse, Actor* rider, unsigned sideMask, float dt, float sag)
	{
		NiNode* horseRoot = horse ? horse->GetRefNiNode() : nullptr;
		NiNode* riderRoot = rider ? rider->GetRefNiNode() : nullptr;
		if (!horseRoot || !riderRoot) return;
		TempNiRefObject horseLease(horseRoot), riderLease(riderRoot);
		BlendSlot* blendSlot = SlotFor(horse->refID);
		//negative dt means immediate stateless apply; zero dt holds blend across repeat same-frame visual passes
		float step = !std::isfinite(dt) || dt < 0 ? 1.0f : dt > 0 ? dt / kReinEase
																  : 0.0f;
		float clampedSag = std::isfinite(sag) ? (sag < 0 ? 0.0f : sag > 1.0f ? 1.0f
																			 : sag)
											  : 0.0f;
		static NiFixedString names[2][6] = {
			{NiFixedString::Intern("DrvHorseReinGripL"), NiFixedString::Intern("DrvHorseReinGuideL"),
				NiFixedString::Intern("Bip01 L Finger1"), NiFixedString::Intern("Bip01 L Finger12"),
				NiFixedString::Intern("Bip01 L Finger4"), NiFixedString::Intern("Bip01 L Finger42")},
			{NiFixedString::Intern("DrvHorseReinGripR"), NiFixedString::Intern("DrvHorseReinGuideR"),
				NiFixedString::Intern("Bip01 R Finger1"), NiFixedString::Intern("Bip01 R Finger12"),
				NiFixedString::Intern("Bip01 R Finger4"), NiFixedString::Intern("Bip01 R Finger42")}};
		static NiFixedString neckName = NiFixedString::Intern("Bip01 Neck1"), headName = NiFixedString::Intern("Bip01 Head");
		static NiFixedString bitNames[2] = {NiFixedString::Intern("Reins_Bn_Head_L"), NiFixedString::Intern("Reins_Bn_Head_R")};
		NiAVObject* neck = horseRoot->GetObjectByName(&neckName);
		NiAVObject* head = horseRoot->GetObjectByName(&headName);
		bool neckReady = Usable(neck) && Usable(head);
		HorseAnimTrace::Frame* trace = HorseAnimTrace::Current(horse->refID);
		if (trace) {
			if (Usable(neck)) trace->neck = TracePoint(neck);
			if (Usable(head)) trace->head = TracePoint(head);
		}
		for (unsigned side = 0; side < 2; side++) {
			float targetBlend = (sideMask & (1u << side)) ? 1.0f : 0.0f;
			float w = targetBlend;
			if (blendSlot) {
				float& cur = blendSlot->blend[side];
				if (cur < targetBlend) cur = std::fmin(targetBlend, cur + step);
				else if (cur > targetBlend) cur = std::fmax(targetBlend, cur - step);
				w = cur;
			}
			if (w <= 0.001f) continue;
			float smoothW = w * w * (3.0f - 2.0f * w);
			NiAVObject* grip = horseRoot->GetObjectByName(&names[side][0]);
			NiAVObject* guide = horseRoot->GetObjectByName(&names[side][1]);
			bool ready = Usable(grip) && Usable(guide) && grip->m_parent && Usable(grip->m_parent) && !grip->m_collisionObject;
			NiAVObject* joints[4] = {};
			for (unsigned i = 0; i < 4 && ready; i++) {
				joints[i] = riderRoot->GetObjectByName(&names[side][2 + i]);
				ready = Usable(joints[i]);
			}
			if (!ready) continue;
			ReinHold::Hand fingers = {At(joints[0]), At(joints[1]), At(joints[2]), At(joints[3])};
			NiAVObject* bit = horseRoot->GetObjectByName(&bitNames[side]);
			ReinHold::Vec3 fist, run, placed;
			if (neckReady && Usable(bit) && guide->m_parent && Usable(guide->m_parent) && ReinHold::Grip(fingers, fist, run)
				&& ReinHold::PlaceGuide(fist, At(bit), At(neck), At(head), ReinHold::kGuideShare,
					ReinHold::kNeckClearance * neck->m_transformWorld.scale, placed)) {
				if (clampedSag > 0.001f)
					placed.z -= clampedSag * kMaxCatenarySag * neck->m_transformWorld.scale;
				const NiTransform& frame = guide->m_parent->m_transformWorld;
				float rel[3] = {placed.x - frame.translate.x, placed.y - frame.translate.y, placed.z - frame.translate.z};
				NiVector3& local = guide->LocalTranslate();
				for (unsigned r = 0; r < 3; r++) {
					float dst = (frame.rotate.cr[0][r] * rel[0] + frame.rotate.cr[1][r] * rel[1] + frame.rotate.cr[2][r] * rel[2]) / frame.scale;
					(&local.x)[r] += (dst - (&local.x)[r]) * smoothW;
				}
				Drivables::UpdateSceneObject((UInt8*)guide);
			}
			ReinHold::Pose pose;
			if (!ReinHold::Solve(side == 1, fingers, At(guide), pose)) continue;
			const NiTransform& parent = grip->m_parent->m_transformWorld;
			const ReinHold::Vec3& anchor = ReinHold::kEnds[side].anchor;
			//the solve places the strap at unit scale, a scaled horse carries the fixed point further from the bone
			float slack = 1.0f - parent.scale;
			float offset[3] = {};
			for (unsigned r = 0; r < 3; r++)
				offset[r] = (&pose.translate.x)[r] + slack * (pose.rotate[r][0] * anchor.x + pose.rotate[r][1] * anchor.y + pose.rotate[r][2] * anchor.z)
					- (&parent.translate.x)[r];
			NiMatrix33& rotate = grip->LocalRotate();
			NiVector3& translate = grip->LocalTranslate();
			NiMatrix33 targetRotate;
			for (unsigned r = 0; r < 3; r++) {
				for (unsigned c = 0; c < 3; c++)
					targetRotate.cr[r][c] = parent.rotate.cr[0][r] * pose.rotate[0][c] + parent.rotate.cr[1][r] * pose.rotate[1][c]
						+ parent.rotate.cr[2][r] * pose.rotate[2][c];
				float dst = (parent.rotate.cr[0][r] * offset[0] + parent.rotate.cr[1][r] * offset[1] + parent.rotate.cr[2][r] * offset[2])
					/ parent.scale;
				(&translate.x)[r] += (dst - (&translate.x)[r]) * smoothW;
			}
			if (smoothW >= 0.999f) rotate = targetRotate;
			else {
				for (unsigned r = 0; r < 3; r++)
					for (unsigned c = 0; c < 3; c++)
						rotate.cr[r][c] += (targetRotate.cr[r][c] - rotate.cr[r][c]) * smoothW;
				Orthonormalize(rotate);
			}
			Drivables::UpdateSceneObject((UInt8*)grip);
			if (trace) {
				const float* m = &pose.rotate[0][0];
				HorseAnimTrace::Rein& rein = trace->reins[side];
				rein.applied = 1;
				rein.target = {pose.translate.x + m[0] * anchor.x + m[1] * anchor.y + m[2] * anchor.z,
					pose.translate.y + m[3] * anchor.x + m[4] * anchor.y + m[5] * anchor.z,
					pose.translate.z + m[6] * anchor.x + m[7] * anchor.y + m[8] * anchor.z};
				rein.grip = TracePoint(grip);
				rein.guide = TracePoint(guide);
				if (Usable(bit)) rein.bit = TracePoint(bit);
				const NiMatrix33& turn = grip->m_transformWorld.rotate;
				for (unsigned r = 0; r < 3; r++)
					for (unsigned c = 0; c < 3; c++) rein.gripRotate[r * 3 + c] = turn.cr[r][c];
				static NiFixedString fingers[2][HorseAnimTrace::kFingerJoints];
				for (unsigned joint = 0; joint < HorseAnimTrace::kFingerJoints; joint++) {
					if (!fingers[side][joint]) {
						char name[32];
						if (joint % 3) sprintf_s(name, "Bip01 %c Finger%u%u", side ? 'R' : 'L', joint / 3, joint % 3);
						else sprintf_s(name, "Bip01 %c Finger%u", side ? 'R' : 'L', joint / 3);
						fingers[side][joint] = NiFixedString::Intern(name);
					}
					NiAVObject* finger = riderRoot->GetObjectByName(&fingers[side][joint]);
					if (Usable(finger)) rein.fingers[joint] = TracePoint(finger);
				}
				static NiFixedString hands[2] = {NiFixedString::Intern("Bip01 L Hand"), NiFixedString::Intern("Bip01 R Hand")};
				NiAVObject* hand = riderRoot->GetObjectByName(&hands[side]);
				if (Usable(hand)) {
					rein.hand = TracePoint(hand);
					const NiMatrix33& palm = hand->m_transformWorld.rotate;
					for (unsigned r = 0; r < 3; r++)
						for (unsigned c = 0; c < 3; c++) rein.handRotate[r * 3 + c] = palm.cr[r][c];
				}
			}
		}
	}
}

#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "HorseRiderTrace.h"
#include "HorseAnimTrace.h"
#include "OccupantSway.h"
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
#include "nvse/GameProcess.h"
#include "../dynamics/TumbleCore.h"
#include "../dynamics/SkidMarks.h"
#include "CoreState.h"
#include "Log.h"
#endif

namespace HorseRiderTrace
{
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
	void Dialogue(bool open, bool changed, bool padReady, bool previousPad)
	{
		constexpr unsigned kSettlePolls = 30, kChoiceInterval = 300, kLastPoll = 1800;
		static unsigned polls = 0;
		if (changed) {
			polls = 0;
			const auto& ride = Drivables::s_playerSession;
			const auto& gait = ride.mountMotion;
			Log("mount dialogue: open %u pad ready %u previous %u speed %.1f canter %u gallop %u sprint %u jumping %u",
				open, padReady, previousPad, ride.planarMotion.speed, gait.cantering, gait.galloping, gait.sprinting,
				ride.mountJump.livingMountJumping);
		} else {
			if (!open || polls >= kLastPoll) return;
			++polls;
			if (polls != kSettlePolls && polls % kChoiceInterval) return;
		}

		auto* pc = PlayerCharacter::GetSingleton();
		auto* root = pc ? pc->GetRefNiNode() : nullptr;
		if (!root) return;
		const char* phase = open ? "start" : "return";
		Log("mount dialogue: %s requested third %u anim third %u body flags %08X poll %u",
			changed ? phase : "settled", pc->byte64C, pc->IsThirdPerson(), root->m_flags, polls);
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 Head"), NiFixedString::Intern("BSFaceGenNiNodeBiped"),
			NiFixedString::Intern("BSFaceGenNiNodeSkinned"), NiFixedString::Intern("FaceGenFace"),
			NiFixedString::Intern("FaceGenEyeLeft")};
		for (auto& name : names) {
			auto* node = root->GetObjectByName(&name);
			if (!node) {
				Log("mount dialogue: %s absent", name.Get());
				continue;
			}
			const auto& world = node->m_transformWorld;
			const auto* bound = node->m_kWorldBound;
			Log("mount dialogue: %s flags %08X local %.4f world %.4f pos %.1f %.1f %.1f bound %.1f %.1f %.1f r %.1f",
				name.Get(), node->m_flags, node->m_transformLocal.scale, world.scale,
				world.translate.x, world.translate.y, world.translate.z,
				bound ? bound->center.x : 0.f, bound ? bound->center.y : 0.f,
				bound ? bound->center.z : 0.f, bound ? bound->radius : -1.f);
		}
	}
#endif

	void Eligibility(unsigned slot, bool enabled, bool eligible)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto* frame = slot ? nullptr : HorseAnimTrace::Current();
		if (!frame) return;
		frame->rider.enabled = enabled;
		frame->rider.ownerEligible = eligible;
	}
	void Capture(unsigned slot, NiNode* root)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto* frame = slot ? nullptr : HorseAnimTrace::Current();
		if (!frame || !root) return;
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 Spine1"),
			NiFixedString::Intern("Bip01 L UpperArm"), NiFixedString::Intern("Bip01 L Forearm"), NiFixedString::Intern("Bip01 L Hand"),
			NiFixedString::Intern("Bip01 R UpperArm"), NiFixedString::Intern("Bip01 R Forearm"), NiFixedString::Intern("Bip01 R Hand"),
			NiFixedString::Intern("Bip01 Spine"), NiFixedString::Intern("Bip01 Head")
		};
		static_assert(sizeof(names) / sizeof(*names) == HorseAnimTrace::kRiderNodes);
		for (unsigned i = 0; i < HorseAnimTrace::kRiderNodes; ++i) {
			auto* node = root->GetObjectByName(&names[i]);
			frame->rider.token[i] = reinterpret_cast<std::uintptr_t>(node);
			if (!node) continue;
			for (unsigned row = 0; row < 3; ++row)
				for (unsigned col = 0; col < 3; ++col)
					frame->rider.rotation[i][row * 3 + col] = node->LocalRotate().cr[row][col];
		}
	}
	void Adjustment(unsigned slot, const Drivables::OccupantSway::State& pose)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto* frame = slot ? nullptr : HorseAnimTrace::Current();
		if (!frame) return;
		static_assert(Drivables::OccupantSway::kBones == HorseAnimTrace::kAdjustedNodes);
		auto& out = frame->rider;
		out.sway = static_cast<unsigned>(pose.diagnostic.result);
		out.attempts = pose.diagnostic.attempts;
		out.gain = pose.diagnostic.gain;
		out.miss = pose.diagnostic.miss;
		out.beforeValid = pose.diagnostic.captured;
		if (!out.beforeValid) return;
		for (unsigned i = 0; i < HorseAnimTrace::kAdjustedNodes; ++i) {
			out.beforeToken[i] = pose.bones[i].identity;
			for (unsigned row = 0; row < 3; ++row)
				for (unsigned col = 0; col < 3; ++col)
					out.before[i][row * 3 + col] = pose.bones[i].before.cr[row][col];
		}
	}
}

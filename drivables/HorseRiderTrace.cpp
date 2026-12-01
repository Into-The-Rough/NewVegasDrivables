#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "HorseRiderTrace.h"
#include "HorseAnimTrace.h"
#include "OccupantSway.h"

namespace HorseRiderTrace
{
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

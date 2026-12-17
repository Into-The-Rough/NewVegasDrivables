#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/CycleAnim.h"
#include "drivables/CycleMountEntry.h"
#include "drivables/MountEntryAnchor.h"
#include <cmath>

namespace Drivables::CycleMountEntry {
	static MountEntryAnchor s_anchor;
	constexpr float kBlendSeconds = .35f;

	void Begin(Actor* actor)
	{
		s_anchor.Capture(actor && actor == PlayerCharacter::GetSingleton() && CycleAnim::Active()
					&& CycleAnim::Transition().kind == CycleTransition::kMount
				? actor->GetRefNiNode()
				: nullptr);
	}

	void Apply(Actor* actor, NiNode* root, NiAVObject* pivot)
	{
		if (!actor || actor != PlayerCharacter::GetSingleton() || !s_anchor.scene) return;
		const auto& transition = CycleAnim::Transition();
		if (!CycleAnim::Active() || transition.kind != CycleTransition::kMount || transition.done
			|| root != s_anchor.scene || !root || actor->GetRefNiNode() != root) {
			s_anchor.scene = nullptr;
			return;
		}
		float weight = transition.seen ? CycleTransition::Smooth(transition.time / kBlendSeconds) : 0;
		s_anchor.Apply(root, pivot, weight);
	}
}

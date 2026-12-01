#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/CycleAnim.h"
#include "drivables/CycleMountEntry.h"
#include "drivables/SceneApi.h"
#include <cmath>

namespace Drivables::CycleMountEntry {
	static NiNode* s_root = nullptr;
	static NiVector3 s_pelvis = {0, 0, 0};
	constexpr float kBlendSeconds = .35f;

	static NiAVObject* Pelvis(NiNode* root)
	{
		static NiFixedString key = NiFixedString::Intern("Bip01 Pelvis");
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	void Begin(Actor* actor)
	{
		s_root = nullptr;
		if (!actor || actor != PlayerCharacter::GetSingleton() || !CycleAnim::Active()
			|| CycleAnim::Transition().kind != CycleTransition::kMount) return;
		NiNode* root = actor->GetRefNiNode();
		NiAVObject* pelvis = Pelvis(root);
		if (!pelvis) return;
		s_root = root;
		s_pelvis = pelvis->m_transformWorld.translate;
	}

	void Apply(Actor* actor, NiNode* root, NiAVObject* pivot)
	{
		if (!actor || actor != PlayerCharacter::GetSingleton() || !s_root) return;
		const auto& transition = CycleAnim::Transition();
		if (!CycleAnim::Active() || transition.kind != CycleTransition::kMount || transition.done
			|| root != s_root || !root || actor->GetRefNiNode() != root) {
			s_root = nullptr;
			return;
		}
		float weight = transition.seen ? CycleTransition::Smooth(transition.time / kBlendSeconds) : 0;
		if (weight >= 1) {
			s_root = nullptr;
			return;
		}
		NiAVObject* pelvis = Pelvis(root);
		NiAVObject* parent = pivot ? pivot->m_parent : nullptr;
		if (!pelvis || !parent) return;
		const auto& at = pelvis->m_transformWorld.translate;
		NiVector3 delta = {(s_pelvis.x - at.x) * (1 - weight),
			(s_pelvis.y - at.y) * (1 - weight), (s_pelvis.z - at.z) * (1 - weight)};
		if (!std::isfinite(delta.x) || !std::isfinite(delta.y) || !std::isfinite(delta.z)) return;
		NiVector3 local = WorldDeltaToLocal(parent, delta);
		pivot->m_transformLocal.translate.x += local.x;
		pivot->m_transformLocal.translate.y += local.y;
		pivot->m_transformLocal.translate.z += local.z;
		UpdateSceneObject((UInt8*)pivot);
	}
}

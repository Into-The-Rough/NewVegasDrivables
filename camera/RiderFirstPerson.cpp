#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "RiderFirstPerson.h"
#include <cmath>

namespace Drivables::RiderFirstPerson
{
	static FirstPersonBone* s_owners[8] = {};

	static void Track(FirstPersonBone& bone)
	{
		for (FirstPersonBone*& owner : s_owners) {
			if (owner == &bone) return;
			if (!owner) {
				owner = &bone;
				return;
			}
		}
	}

	float VisibleScale(const NiAVObject* node)
	{
		float scale = node->m_transformLocal.scale;
		if (scale != kFirstPersonHiddenScale) return scale;
		for (FirstPersonBone* owner : s_owners)
			if (owner && owner->node == node) return owner->scale;
		return scale;
	}

	void SetFirstPersonBone(FirstPersonBone& bone, NiAVObject* node, bool hidden)
	{
		bool changed = false;
		if (bone.node && (bone.node != node || !hidden)) {
			if (bone.node->m_transformLocal.scale == kFirstPersonHiddenScale) {
				bone.node->m_transformLocal.scale = bone.scale;
				changed = bone.node == node;
			}
			NiReplaceObject(&bone.node, nullptr);
		}
		if (node && hidden && std::isfinite(node->m_transformLocal.scale)) {
			if (!bone.node) {
				//the restore value must be a visible scale, a head found already shrunk keeps the last one
				float current = node->m_transformLocal.scale;
				if (current == kFirstPersonHiddenScale) {
					if (!(bone.scale > kFirstPersonHiddenScale)) bone.scale = 1.0f;
					Log("rider camera: head %p already hidden at capture, restore scale %.3f kept", node, bone.scale);
				} else bone.scale = current;
				NiReplaceObject(&bone.node, node);
				Track(bone);
			}
			if (node->m_transformLocal.scale != kFirstPersonHiddenScale) {
				bone.scale = node->m_transformLocal.scale;
				node->m_transformLocal.scale = kFirstPersonHiddenScale;
				changed = true;
			}
		}
		if (changed && node) Drivables::UpdateSceneObject((UInt8*)node);
	}

	bool EyePosition(const NiAVObject* head, const NiAVObject* body, float yaw, NiVector3& out)
	{
		if (!head || !body) return false;
		float scale = body->m_transformWorld.scale;
		if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(yaw)) return false;
		//the head pivot is at the neck, not the eyes. enhanced camera uses this 14/6 offset.
		constexpr float kEyeForward = 14.0f;
		constexpr float kEyeUp = 6.0f;
		NiVector3 position = head->m_transformWorld.translate;
		position.x += sinf(yaw) * kEyeForward * scale;
		position.y += cosf(yaw) * kEyeForward * scale;
		position.z += kEyeUp * scale;
		if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
			return false;
		out = position;
		return true;
	}

	static NiAVObject* BodyHead(PlayerCharacter* pc)
	{
		if (!pc || !pc->baseProcess) return nullptr;
		NiNode* body = pc->GetRefNiNode();
		AnimData* anim = pc->baseProcess->GetAnimData();
		return body && anim && anim != pc->animData1stPerson && anim->nSceneRoot == body
			? anim->nHead : nullptr;
	}

	bool CameraPosition(PlayerCharacter* pc, NiVector3& out)
	{
		if (!pc || pc->IsThirdPerson()) return false;
		return BodyEyePosition(pc, out);
	}

	bool BodyEyePosition(PlayerCharacter* pc, NiVector3& out)
	{
		if (!pc) return false;
		NiAVObject* head = BodyHead(pc);
		return head && EyePosition(head, pc->GetRefNiNode(), pc->rotation.z, out);
	}

	static FirstPersonBone s_head;

	void Apply(PlayerCharacter* pc, bool enabled)
	{
		if (!enabled && !s_head.node) return;
		//the current head also needs its restored scale published when leaving first person
		NiAVObject* head = BodyHead(pc);
		bool hidden = enabled && head && !pc->IsThirdPerson();
		if (s_head.node && (s_head.node != head || !hidden))
			Log("rider camera: head release node %p current %u owned %u scale %.3f/%.3f saved %.3f",
				s_head.node, s_head.node == head ? 1u : 0u,
				s_head.node->m_transformLocal.scale == kFirstPersonHiddenScale ? 1u : 0u,
				s_head.node->m_transformLocal.scale, s_head.node->m_transformWorld.scale, s_head.scale);
		//head-bound skin and rigid headgear both inherit this transform
		SetFirstPersonBone(s_head, head, hidden);
	}

	bool Hidden()
	{
		return s_head.node != nullptr;
	}

	void Reset()
	{
		Apply(PlayerCharacter::GetSingleton(), false);
	}
}

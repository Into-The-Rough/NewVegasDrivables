#pragma once
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/SceneApi.h"
#include <cmath>

namespace Drivables {
	struct MountEntryAnchor {
		NiNode* scene = nullptr;
		NiVector3 position{};

		static NiAVObject* Pelvis(NiNode* root)
		{
			static NiFixedString key = NiFixedString::Intern("Bip01 Pelvis");
			return root ? root->GetObjectByName(&key) : nullptr;
		}

		void Capture(NiNode* root)
		{
			scene = nullptr;
			if (auto* pelvis = Pelvis(root)) {
				position = pelvis->m_transformWorld.translate;
				if (std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z)) scene = root;
			}
		}

		bool Apply(NiNode* root, NiAVObject* pivot, float weight)
		{
			if (!scene || scene != root || !(weight < 1)) {
				scene = nullptr;
				return false;
			}
			NiAVObject* pelvis = Pelvis(root);
			NiAVObject* parent = pivot ? pivot->m_parent : nullptr;
			if (!pelvis || !parent) return false;
			const auto& at = pelvis->m_transformWorld.translate;
			NiVector3 delta = {(position.x - at.x) * (1 - weight),
				(position.y - at.y) * (1 - weight), (position.z - at.z) * (1 - weight)};
			if (!std::isfinite(delta.x) || !std::isfinite(delta.y) || !std::isfinite(delta.z)) return false;
			NiVector3 local = WorldDeltaToLocal(parent, delta);
			pivot->m_transformLocal.translate.x += local.x;
			pivot->m_transformLocal.translate.y += local.y;
			pivot->m_transformLocal.translate.z += local.z;
			UpdateSceneObject((UInt8*)pivot);
			return true;
		}
	};
}

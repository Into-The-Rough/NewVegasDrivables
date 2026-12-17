#ifndef HORSE_EXIT_POSE_TEST
#include "nvse/GameObjects.h"
#include "camera/CameraRotation.h"
#include "drivables/SceneApi.h"
#include "drivables/VehicleProfiles.h"
#endif
#include "drivables/HorseExitPose.h"
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Drivables::HorseExitPose {
	namespace {
		enum Part {
			Wrapper,
			Pelvis,
			Spine,
			Spine1,
			Spine2,
			Neck,
			Neck1,
			Head,
			ClavL,
			ArmL,
			ForeL,
			HandL,
			ClavR,
			ArmR,
			ForeR,
			HandR,
			ThighL,
			CalfL,
			FootL,
			ToeL,
			ThighR,
			CalfR,
			FootR,
			ToeR,
			Count
		};

		struct Bone {
			const char* name;
			Part parent;
		};

		constexpr Bone kBones[Count] = {
			{"Bip01 NonAccum", Count}, {"Bip01 Pelvis", Wrapper}, {"Bip01 Spine", Wrapper},
			{"Bip01 Spine1", Spine}, {"Bip01 Spine2", Spine1}, {"Bip01 Neck", Spine2}, {"Bip01 Neck1", Neck},
			{"Bip01 Head", Neck1}, {"Bip01 L Clavicle", Neck}, {"Bip01 L UpperArm", ClavL},
			{"Bip01 L Forearm", ArmL}, {"Bip01 L Hand", ForeL}, {"Bip01 R Clavicle", Neck},
			{"Bip01 R UpperArm", ClavR}, {"Bip01 R Forearm", ArmR}, {"Bip01 R Hand", ForeR},
			{"Bip01 L Thigh", Pelvis}, {"Bip01 L Calf", ThighL}, {"Bip01 L Foot", CalfL},
			{"Bip01 L Toe0", FootL}, {"Bip01 R Thigh", Pelvis}, {"Bip01 R Calf", ThighR},
			{"Bip01 R Foot", CalfR}, {"Bip01 R Toe0", FootR}};

		struct Rotation {
			NiAVObject* node = nullptr;
			NiMatrix33 outgoing, native, written;
			bool owned = false;
		};

		struct Pose {
			Actor* player = nullptr;
			NiNode* root = nullptr;
			NiAVObject* pivot = nullptr;
			const TESObjectCELL* cell = nullptr;
			std::uint64_t generation = 0;
			Rotation bones[Count];
			NiVector3 landing{};
			float elapsed = 0;
			float progress = 0;
			float weight = -1;
			bool started = false;
			bool moving = false;
		};

		Pose s_pose;
		NiFixedString s_names[Count];

		bool Current(Actor* player, NiNode* root, NiAVObject* pivot)
		{
			if (!player || !root || !pivot || player != s_pose.player || root != s_pose.root || pivot != s_pose.pivot
				|| player->GetRefNiNode() != root || player->parentCell != s_pose.cell
				|| VehicleProfiles::LifetimeGeneration() != s_pose.generation) return false;
			static NiFixedString pivotName = NiFixedString::Intern(kRiderPivotName);
			return root->GetObjectByName(&pivotName) == pivot;
		}

		void Resolve(NiAVObject* pivot, NiAVObject* (&nodes)[Count], bool capture)
		{
			for (unsigned i = 0; i < Count; ++i) {
				if (!capture && !s_pose.bones[i].node) continue;
				auto* parent = kBones[i].parent == Count ? pivot : nodes[kBones[i].parent];
				if (!parent) continue;
				if (!s_names[i]) s_names[i] = NiFixedString::Intern(kBones[i].name);
				auto* found = parent->GetObjectByName(&s_names[i]);
				if (capture || found == s_pose.bones[i].node) nodes[i] = found;
			}
		}

		bool ValidRotation(const NiMatrix33& rotation)
		{
			const float* values = rotation;
			for (int i = 0; i < 9; i += 3) {
				float lengthSq = values[i] * values[i] + values[i + 1] * values[i + 1] + values[i + 2] * values[i + 2];
				if (!(lengthSq > .98f && lengthSq < 1.02f)) return false;
			}
			float det = values[0] * (values[4] * values[8] - values[5] * values[7])
				- values[1] * (values[3] * values[8] - values[5] * values[6])
				+ values[2] * (values[3] * values[7] - values[4] * values[6]);
			return det > .98f && det < 1.02f;
		}

		bool Restore(NiAVObject* const (&nodes)[Count])
		{
			bool changed = false;
			for (unsigned i = 0; i < Count; ++i) {
				auto& bone = s_pose.bones[i];
				if (bone.owned && nodes[i] && !std::memcmp(&nodes[i]->LocalRotate(), &bone.written, sizeof(NiMatrix33))) {
					nodes[i]->LocalRotate() = bone.native;
					changed = true;
				}
				bone.owned = false;
			}
			return changed;
		}

		bool Blend(NiAVObject* const (&nodes)[Count], float weight)
		{
			bool changed = false;
			for (unsigned i = 0; i < Count; ++i) {
				auto& bone = s_pose.bones[i];
				if (!nodes[i]) {
					bone.owned = false;
					bone.node = nullptr;
					continue;
				}
				auto& rotation = nodes[i]->LocalRotate();
				//an unevaluated bone can still hold our previous result on the next render pass
				bool ours = bone.owned && !std::memcmp(&rotation, &bone.written, sizeof(rotation));
				if (ours && weight == s_pose.weight) continue;
				if (!ours) {
					bone.owned = false;
					if (!ValidRotation(rotation) || !std::memcmp(&rotation, &bone.outgoing, sizeof(rotation))) continue;
					bone.native = rotation;
				}
				NiMatrix33 blended;
				BlendCameraRotation(bone.native, bone.outgoing, weight, blended);
				if (std::memcmp(&rotation, &blended, sizeof(rotation))) {
					rotation = blended;
					changed = true;
				}
				bone.written = blended;
				bone.owned = std::memcmp(&bone.native, &blended, sizeof(blended)) != 0;
			}
			return changed;
		}
	}

	bool Capture(Actor* player, NiNode* root, NiAVObject* pivot)
	{
		Clear(player, root, pivot);
		if (!player || !root || !pivot || player->GetRefNiNode() != root) return false;
		s_pose.player = player;
		s_pose.root = root;
		s_pose.pivot = pivot;
		s_pose.cell = player->parentCell;
		s_pose.generation = VehicleProfiles::LifetimeGeneration();
		if (!Current(player, root, pivot)) {
			s_pose.player = nullptr;
			return false;
		}
		NiAVObject* nodes[Count]{};
		Resolve(pivot, nodes, true);
		for (unsigned i = 0; i < Count; ++i)
			if (nodes[i] && !ValidRotation(nodes[i]->LocalRotate())) nodes[i] = nullptr;
		if (!nodes[Wrapper] || !nodes[Pelvis] || !nodes[Spine]) {
			s_pose.player = nullptr;
			return false;
		}
		for (unsigned i = 0; i < Count; ++i) {
			s_pose.bones[i].node = nodes[i];
			s_pose.bones[i].owned = false;
			if (nodes[i]) s_pose.bones[i].outgoing = nodes[i]->LocalRotate();
		}
		s_pose.elapsed = s_pose.progress = 0.f;
		s_pose.weight = -1.f;
		s_pose.started = s_pose.moving = false;
		return true;
	}

	float Apply(Actor* player, NiNode* root, NiAVObject* pivot, float elapsedSeconds)
	{
		if (!Current(player, root, pivot) || !std::isfinite(elapsedSeconds)) {
			Clear(player, root, pivot);
			return -1.f;
		}
		if (s_pose.progress >= 1.f) return 0.f;
		NiAVObject* nodes[Count]{};
		Resolve(pivot, nodes, false);
		if (!nodes[Wrapper] || !nodes[Pelvis] || !nodes[Spine]) {
			bool changed = Restore(nodes);
			s_pose.player = nullptr;
			if (changed && nodes[Wrapper]) UpdateSceneObject(reinterpret_cast<UInt8*>(nodes[Wrapper]));
			return -1.f;
		}
		if (!s_pose.started) {
			s_pose.landing = player->position;
			s_pose.started = true;
		}
		if (!s_pose.moving) {
			float dx = player->position.x - s_pose.landing.x;
			float dy = player->position.y - s_pose.landing.y;
			s_pose.moving = dx * dx + dy * dy >= 2.5f * 2.5f;
		}
		float now = std::fmax(s_pose.elapsed, elapsedSeconds);
		s_pose.progress = std::fmin(1.f, s_pose.progress + (now - s_pose.elapsed) / (s_pose.moving ? .18f : .30f));
		s_pose.elapsed = now;
		float t = s_pose.progress;
		float weight = 1.f - t * t * (3.f - 2.f * t);
		bool changed = t >= 1.f ? Restore(nodes) : Blend(nodes, weight);
		s_pose.weight = weight;
		if (changed) UpdateSceneObject(reinterpret_cast<UInt8*>(nodes[Wrapper]));
		return weight;
	}

	void Clear(Actor* player, NiNode* root, NiAVObject* pivot)
	{
		if (!s_pose.player) return;
		if (Current(player, root, pivot) && s_pose.progress < 1.f) {
			NiAVObject* nodes[Count]{};
			Resolve(pivot, nodes, false);
			Restore(nodes);
		}
		s_pose.player = nullptr;
	}
}

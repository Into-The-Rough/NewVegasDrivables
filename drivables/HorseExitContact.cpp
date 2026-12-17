#include "nvse/GameObjects.h"
#include "drivables/HorseExitContact.h"
#include "drivables/AiRideEnd.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "drivables/VehicleProfiles.h"
#include <algorithm>
#include <cmath>

namespace Drivables::HorseExitContact {
	namespace {
		struct Contact {
			NiAVObject* pivot = nullptr;
			const TESObjectCELL* cell = nullptr;
			std::uint64_t generation = 0;
			const char* toe = nullptr;
			NiVector3 offset{};
			float height = 0;
			float wrapperZ = 0;
			float groundZ = 0;
			bool applied = false;
#if DRIVABLES_BUILD_MODE == 0
			bool tracedBlend = false;
#endif
		};

		Contact s_contact;

		NiAVObject* Bone(NiNode* root, const char* name)
		{
			NiFixedString key = NiFixedString::Intern(name);
			return root ? root->GetObjectByName(&key) : nullptr;
		}

		NiVector3 Difference(const NiVector3& a, const NiVector3& b)
		{
			return {a.x - b.x, a.y - b.y, a.z - b.z};
		}
	}

	bool Active()
	{
		return s_contact.pivot != nullptr;
	}

	bool Applied()
	{
		return s_contact.applied;
	}

	bool Owns(Actor* player, NiAVObject* pivot)
	{
		return player && pivot && pivot == s_contact.pivot && player->parentCell == s_contact.cell
			&& VehicleProfiles::LifetimeGeneration() == s_contact.generation;
	}

	float Floor()
	{
		return s_contact.groundZ;
	}

	void Trace(Actor* player, const char* stage, float floor)
	{
		auto* root = player ? player->GetRefNiNode() : nullptr;
		auto* left = Bone(root, "Bip01 L Toe0");
		auto* right = Bone(root, "Bip01 R Toe0");
		if (!left || !right) return;
		Log("horse exit body %s: player %.2f ground %.2f toes %.2f/%.2f", stage,
			player->position.z, floor, left->m_transformWorld.translate.z, right->m_transformWorld.translate.z);
#if DRIVABLES_BUILD_MODE == 0
		auto* pelvis = Bone(root, "Bip01 Pelvis");
		auto* thighL = Bone(root, "Bip01 L Thigh");
		auto* thighR = Bone(root, "Bip01 R Thigh");
		if (pelvis && thighL && thighR) {
			auto hips = Difference(thighR->m_transformWorld.translate, thighL->m_transformWorld.translate);
			const auto& at = pelvis->m_transformWorld.translate;
			Log("horse exit posture %s: pelvis %.2f/%.2f/%.2f hip axis %.1f deg", stage,
				at.x, at.y, at.z, std::atan2(hips.y, hips.x) * 57.29578f);
		}
#endif
	}

#if DRIVABLES_BUILD_MODE == 0
	void TraceBlend(Actor* player, float poseWeight)
	{
		if (s_contact.tracedBlend || poseWeight <= 0.f || poseWeight > .5f) return;
		s_contact.tracedBlend = true;
		Trace(player, "blend", Floor());
	}
#endif

	bool Capture(Actor* player, NiNode* root, NiAVObject* pivot, const NiVector3& landing)
	{
		auto* left = Bone(root, "Bip01 L Toe0");
		auto* right = Bone(root, "Bip01 R Toe0");
		auto* pelvis = Bone(root, "Bip01 Pelvis");
		auto* wrapper = Bone(root, "Bip01 NonAccum");
		if (!player || !pivot || !left || !right || !pelvis || !wrapper) return false;
		const bool useLeft = left->m_transformWorld.translate.z < right->m_transformWorld.translate.z;
		const auto& toe = (useLeft ? left : right)->m_transformWorld.translate;
		auto offset = Difference(toe, landing);
		float height = pelvis->m_transformWorld.translate.z - toe.z;
		if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z)
			|| !std::isfinite(height) || height <= 1.f) return false;
		offset.z = std::fmax(-AiRideEnd::kStandLift, offset.z);
		s_contact = {pivot, player->parentCell, VehicleProfiles::LifetimeGeneration(),
			useLeft ? "Bip01 L Toe0" : "Bip01 R Toe0", offset, height, wrapper->m_transformLocal.translate.z, landing.z - AiRideEnd::kStandLift, false};
		Trace(player, "capture", Floor());
		return true;
	}

	float Weight(Actor* player, NiNode* root, NiAVObject* pivot, float pelvisWeight)
	{
		auto* wrapper = Bone(root, "Bip01 NonAccum");
		if (!wrapper) return 0;
		//the horse zeros nonaccum independently of the exit clip's pelvis displacement
		float rise = wrapper->m_transformLocal.translate.z - s_contact.wrapperZ;
		float weight = std::fmax(pelvisWeight, std::clamp(1.f - rise / s_contact.height, 0.f, 1.f));
		if (weight > 0) return weight;
		auto* toe = Bone(root, s_contact.toe);
		if (!toe || !pivot->m_parent) return 0;
		const auto& parent = pivot->m_parent->m_transformWorld;
		auto local = WorldDeltaToLocal(pivot, Difference(toe->m_transformWorld.translate, pivot->m_transformWorld.translate));
		const auto& z = parent.rotate.cr[2];
		float rawZ = parent.translate.z + parent.scale * pivot->m_transformLocal.scale * (z[0] * local.x + z[1] * local.y + z[2] * local.z);
		return rawZ < std::fmin(s_contact.groundZ, player->position.z) - .25f ? .001f : 0;
	}

	bool Place(Actor* player, NiNode* root, NiAVObject* pivot, float weight, float fade)
	{
		auto* foot = Bone(root, s_contact.toe);
		auto* parent = pivot->m_parent;
		if (!foot || !parent) return false;
		NiVector3 footLocal = WorldDeltaToLocal(pivot, Difference(foot->m_transformWorld.translate, pivot->m_transformWorld.translate));
		NiVector3 target = {player->position.x + s_contact.offset.x, player->position.y + s_contact.offset.y,
			std::fmax(std::fmin(s_contact.groundZ, player->position.z), player->position.z + s_contact.offset.z)};
		NiVector3 correct = WorldDeltaToLocal(parent, Difference(target, parent->m_transformWorld.translate));
		const auto& r = pivot->m_transformLocal.rotate.cr;
		float scale = pivot->m_transformLocal.scale;
		NiVector3 shift = {
			correct.x - scale * (r[0][0] * footLocal.x + r[0][1] * footLocal.y + r[0][2] * footLocal.z),
			correct.y - scale * (r[1][0] * footLocal.x + r[1][1] * footLocal.y + r[1][2] * footLocal.z),
			correct.z - scale * (r[2][0] * footLocal.x + r[2][1] * footLocal.y + r[2][2] * footLocal.z)};
		NiVector3 up = WorldDeltaToLocal(parent, {0, 0, 1});
		float upSq = up.x * up.x + up.y * up.y + up.z * up.z;
		float lift = upSq > 0 ? std::fmax(0.f, (shift.x * up.x + shift.y * up.y + shift.z * up.z) / upSq) : 0;
		lift *= std::fmax(0.f, std::fmin(1.f, fade) - weight);
		pivot->m_transformLocal.translate = {
			shift.x * weight + up.x * lift, shift.y * weight + up.y * lift, shift.z * weight + up.z * lift};
		s_contact.applied = true;
		return true;
	}

	void Reset()
	{
		s_contact = {};
	}
}

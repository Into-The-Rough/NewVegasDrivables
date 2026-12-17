#pragma once

#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/netimmerse.h"
#include "audio/SoundPlayback.h"
#include "CowboyLassoPolicy.h"
#include "HudApi.h"
#include "SceneApi.h"
#include <cmath>
#include <windows.h>

namespace Drivables::DumpsterHide {
	constexpr float kReach = 185.0f;
	constexpr float kCloseDelay = 0.42f;
	constexpr UInt32 kAddr_ReleaseGrab = 0x961280; //PlayerCharacter::ReleaseGrab

	inline bool IsDumpster(TESObjectREFR* ref)
	{
		if (!ref || ref->IsDeleted() || ref->GetDisabled() || !ref->baseForm) return false;
		TESForm* base = ref->baseForm;
		const char* modelPath = nullptr;
		const char* fullName = nullptr;
		switch (base->typeID) {
			case kFormType_TESObjectCONT: {
				auto* c = static_cast<TESObjectCONT*>(base);
				modelPath = c->model.nifPath.m_data;
				fullName = c->name.name.m_data;
				break;
			}
			case kFormType_TESObjectACTI: {
				auto* a = static_cast<TESObjectACTI*>(base);
				modelPath = a->modelTextureSwap.nifPath.m_data;
				fullName = a->fullName.name.m_data;
				break;
			}
			case kFormType_TESObjectSTAT: {
				auto* s = static_cast<TESObjectSTAT*>(base);
				modelPath = s->model.nifPath.m_data;
				break;
			}
			default:
				return false;
		}
		return CowboyLassoPolicy::IsDumpsterText(modelPath)
			|| (base->typeID == kFormType_TESObjectCONT && CowboyLassoPolicy::IsDumpsterText(fullName));
	}

	inline TESObjectREFR* ResolveDumpster(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		return IsDumpster(ref) ? ref : nullptr;
	}

	inline Actor* GrabbedCorpse(PlayerCharacter* pc)
	{
		if (!pc || !pc->grabbedRef || pc->grabbedRef->typeID != kFormType_Character) return nullptr;
		auto* actor = static_cast<Actor*>(pc->grabbedRef);
		if (actor->IsDeleted() || actor->GetDisabled() || !actor->GetDead()) return nullptr;
		return actor;
	}

	inline void ReleasePlayerGrab(PlayerCharacter* pc)
	{
		if (!pc || (!pc->grabbedRef && !pc->ptr634)) return;
		ThisCall<void>(kAddr_ReleaseGrab, pc);
	}

	inline NiVector3 InteriorPos(TESObjectREFR* dumpster)
	{
		return {dumpster->position.x, dumpster->position.y, dumpster->position.z + 26.0f};
	}

	inline NiVector3 ExitPos(TESObjectREFR* dumpster, PlayerCharacter* pc)
	{
		if (pc && std::isfinite(pc->position.x) && std::isfinite(pc->position.y) && std::isfinite(pc->position.z)) {
			if (dumpster) {
				float x = pc->position.x - dumpster->position.x;
				float y = pc->position.y - dumpster->position.y;
				float dist = std::sqrt(x * x + y * y);
				if (std::isfinite(dist) && dist > 1.0f)
					return {pc->position.x + x * 54.0f / dist, pc->position.y + y * 54.0f / dist, pc->position.z};
			}
			float yaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0.0f;
			return {pc->position.x - std::sin(yaw) * 54.0f, pc->position.y - std::cos(yaw) * 54.0f, pc->position.z};
		}
		if (dumpster)
			return {dumpster->position.x + 72.0f, dumpster->position.y, dumpster->position.z};
		return {};
	}

	inline void SetActorHidden(Actor* actor, bool hidden)
	{
		if (!actor || actor->IsDeleted()) return;
		NiNode* root = actor->GetRefNiNode();
		if (!root) return;
		if (hidden) root->m_flags |= NiAVObject::kNiFlag_Hidden;
		else root->m_flags &= ~NiAVObject::kNiFlag_Hidden;
	}

	inline void PlayLidSound(const NiVector3& at, bool open)
	{
		const char* path = open
			? "Data\\Sound\\fx\\drs\\containers\\drs_dumpster_open.wav"
			: "Data\\Sound\\fx\\drs\\containers\\drs_dumpster_close.wav";
		NiVector3 pos = at;
		float gain = SoundPlayback::ListenerGainTo(pos);
		SoundPlayback::Source source{0, true, false, false, gain, 1.0f, false};
		SoundPlayback::PlayOneShotVol(source, path, 0.85f, &pos);
	}

	inline void SyncJamPrompt(bool suppressJlm, const char* jlmTitleOverride)
	{
		UInt8* root = HudRootTile();
		if (!root) return;
		UInt8* jlm = HudTileChild(root, "JLM");
		UInt8* infoWrap = HudTileChild(root, "InfoWrap");
		UInt8* info = infoWrap ? HudTileChild(infoWrap, "Info") : nullptr;
		if (suppressJlm) {
			if (jlm) TileFloat(jlm, "_JLMVisible", 0.0f);
			if (info) TileFloat(info, "visible", 1.0f);
			return;
		}
		if (jlmTitleOverride && jlmTitleOverride[0]) {
			float jlmVis = 0.0f;
			if (jlm && TileGetFloat(jlm, TileTraitID("_JLMVisible"), jlmVis) && jlmVis > 0.5f) {
				TileString(jlm, "_JLMTitle", jlmTitleOverride);
			} else if (info) {
				TileFloat(info, "visible", 1.0f);
			}
		}
	}
}

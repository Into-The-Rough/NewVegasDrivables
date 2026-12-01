#ifndef ROADSIDE_MAILBOX_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/Log.h"
#include "drivables/RoadsideSafety.h"
#endif
#include "RoadsideMailbox.h"
#include <cmath>
#include <cstring>

namespace Drivables::RoadsideMailbox
{
	constexpr unsigned kTemplateLow = 0x000C06;
	constexpr char kModel[] = "drivables\\roadside\\MailboxCollapsed.nif";
	static bool s_installed = false, s_warmed = false, s_busy = false;
	static unsigned s_generation = 0;

	static bool Matches(BGSDestructibleObjectForm* component)
	{
		auto data = component ? component->data : nullptr;
		if (!data || data->health != 100 || data->stageCount != 1 || !data->stages) return false;
		auto stage = data->stages[0];
		if (!stage || stage->healthPrc != 50 || stage->flags != DestructionStage::kFlags_CapDamage
			|| stage->selfDmgSec || stage->explosion || stage->debris || !stage->replacement) return false;
		auto model = stage->replacement->GetModelPath();
		return model && !_stricmp(model, kModel);
	}

	void Bind(unsigned char modIndex)
	{
		if (s_busy) return;
		s_installed = false;
		auto base = LookupForm(RoadsideSafety::kMailboxBase);
		auto donor = modIndex == 0xFF ? nullptr : LookupForm((unsigned(modIndex) << 24) | kTemplateLow);
		if (!base || base->typeID != kFormType_TESObjectCONT || !base->GetEditorID()
			|| std::strcmp(base->GetEditorID(), "MailboxDestroyed") || ((TESObjectCONT*)base)->scriptForm.script
			|| !donor || donor->typeID != kFormType_BGSMovableStatic || !donor->GetEditorID()
			|| std::strcmp(donor->GetEditorID(), "DrvRoadsideMailboxDamage")) return;
		auto source = donor->GetDestructibleForm();
		auto destination = base->GetDestructibleForm();
		if (!destination || !Matches(source)) return;
		//copy only the engine-owned destruction component, never overwrite another mod's container inventory.
		if (!destination->data) destination->CopyFromBase(source);
		s_installed = Matches(destination);
		Log("mailbox: native damage stage %s; original container/inventory unchanged",
			s_installed ? "ready" : "conflicts with existing destruction data");
	}

	static TESObjectREFR* Resolve(unsigned id)
	{
		auto form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->baseForm && ref->baseForm->refID == RoadsideSafety::kMailboxBase
			&& !RoadsideSafety::Rejection(ref, true) ? ref : nullptr;
	}

	bool Damage(TESObjectREFR* ref, const RoadsideFx::Impact& impact)
	{
		if (s_busy || !s_installed || !ref || RoadsideSafety::Rejection(ref, true)
			|| !ref->baseForm || ref->baseForm->refID != RoadsideSafety::kMailboxBase
			|| !ref->parentCell || !ref->GetRefNiNode()) return false;
		NiVector3 point(impact.point.x, impact.point.y, impact.point.z);
		if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) return false;
		const unsigned id = ref->refID, generation = s_generation;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		if (!s_warmed) {
			auto loader = ModelLoader::GetSingleton();
			s_warmed = loader && loader->LoadModel(kModel, 0, true, false, false);
		}
		if (generation != s_generation || !s_warmed) return false;
		ref = Resolve(id);
		if (!ref || !Matches(ref->baseForm->GetDestructibleForm())) return false;
		auto health = GetExtraType(&ref->extraDataList, ExtraHealth);
		if (health && (!std::isfinite(health->health) || health->health <= 50.0f)) return false;
		//DamageObject checks this per-reference flag before looking up the base's native destruction data.
		bool wasDestructible = (ref->flags & TESForm::kFormFlag_Destructible) != 0;
		ref->flags |= TESForm::kFormFlag_Destructible;
		ref->DamageObject(60.0f, false);
		if (generation != s_generation) return false;
		//the native model swap adds ExtraModelSwap; resolve identity afresh without rejecting our own stage.
		auto form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESObjectREFR) return false;
		ref = (TESObjectREFR*)form;
		if (ref->IsDeleted() || !ref->baseForm
			|| ref->baseForm->typeID != kFormType_TESObjectCONT || ref->baseForm->refID != RoadsideSafety::kMailboxBase) return false;
		//do not leave previously indestructible loot containers vulnerable to later lethal gunfire.
		if (!wasDestructible) ref->flags &= ~TESForm::kFormFlag_Destructible;
		if (ref->GetDisabled()) return false;
		health = GetExtraType(&ref->extraDataList, ExtraHealth);
		if (!health || !std::isfinite(health->health) || health->health <= 0 || health->health > 50) return false;
		Log("mailbox: collapsed ref %08X native health %.1f; same loot container retained", id, health->health);
		if (VehicleImpact::Enabled())
			PlayRandomFromFolder("Data\\Sound\\fx\\fx\\melee\\sledge\\metal\\", .85f, &point);
		return generation == s_generation;
	}

	void Reset() { ++s_generation; }
}

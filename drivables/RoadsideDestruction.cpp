#include "nvse/GameAPI.h"
#include "audio/FnvImpactBackend.h"
#include "nvse/GameObjects.h"
#include "RoadsideDestruction.h"
#include "RoadsideSafety.h"
#include "RoadsideMailbox.h"
#include "RoadsideSigns.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "ConfigKeys.h"
#include "Tyres.h"
#include "Log.h"
#include <cmath>

namespace Drivables
{
	void PlayRandomFromFolder(const char* folder, float volume, const NiVector3* at);
	static DestructibleSpec s_destructibles[256];
	static UInt32 s_destructibleCount = 0;

	static const DestructibleSpec* FindDestructible(const char* editorID)
	{
		UInt32 first = 0, last = s_destructibleCount;
		while (first < last) {
			UInt32 middle = first + (last - first) / 2;
			int compare = _stricmp(editorID, s_destructibles[middle].editorID);
			if (compare < 0) last = middle;
			else if (compare > 0) first = middle + 1;
			else return &s_destructibles[middle];
		}
		return nullptr;
	}

	static void SpawnDestructionCloud(TESObjectREFR* refr)
	{
		SpawnSmokeEffect(refr);
	}


	struct PendingRoadsideDisable
	{
		UInt32 refID = 0, baseID = 0;
		size_t bodyIdentity = 0;
		float time = 0.15f;
	};
	static PendingRoadsideDisable s_deferDisable[8];
	static UInt32 s_deferDisableCount = 0;
	static UInt32 s_propGeneration = 0;
	static bool s_propDispatching = false;
	static float s_propProbeLogTimer = 0;
	static float s_propVetoLogTimer = 0;

	void TraceRoadsideProbe(UInt32 vehicleID, int column, bool hit, UInt32 actorID,
		TESObjectREFR* owner, int material, float distance, float reach, float available)
	{
		auto base = owner ? owner->baseForm : nullptr;
		const char* edid = base ? base->GetEditorID() : nullptr;
		const auto* spec = edid && *edid ? FindDestructible(edid) : nullptr;
		bool pending = false;
		if (owner) for (UInt32 i = 0; i < s_deferDisableCount; ++i)
			if (s_deferDisable[i].refID == owner->refID) pending = true;
		const char* veto = owner && base ? RoadsideSafety::Rejection(owner, base->refID == RoadsideSafety::kMailboxBase) : nullptr;
		const char* reason = !hit ? "miss" : actorID ? "actor" : distance >= reach ? "out-of-reach"
			: !owner ? "ownerless" : !base ? "no-base" : !edid || !*edid ? "no-editor-id"
			: veto ? veto : !spec ? "unlisted" : pending ? "pending"
			: available < spec->breakEnergyKJ ? "below-threshold" : "eligible";
		Log("prop probe: veh %08X col %d %s ref %08X base %08X edid %s actor %08X material %d dist %.1f available %.3f need %.3f work %.3f",
			vehicleID,column,reason,owner ? owner->refID : 0,base ? base->refID : 0,
			edid && *edid ? edid : "<none>",actorID,material,distance,available,
			spec ? spec->breakEnergyKJ : -1.0f,spec ? spec->impactWorkKJ : -1.0f);
	}

	static void LogRoadsideVeto(TESObjectREFR* ref, const char* reason, const char* stage)
	{
		if (s_propVetoLogTimer > 0) return;
		s_propVetoLogTimer = 0.5f;
		Log("prop protected: ref %08X base %08X reason %s stage %s",
			ref->refID, ref->baseForm ? ref->baseForm->refID : 0, reason, stage);
	}

	static TESObjectREFR* ResolveRoadsideProp(UInt32 refID, UInt32 baseID, UInt32 generation)
	{
		if (generation != s_propGeneration) return nullptr;
		auto form = LookupForm(refID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->baseForm && ref->baseForm->refID == baseID && !ref->IsDeleted()
			&& !ref->GetDisabled() ? ref : nullptr;
	}

	static void RestoreRoadsideCollision(const PendingRoadsideDisable& pending, UInt32 generation)
	{
		if (!pending.bodyIdentity) return;
		auto ref = ResolveRoadsideProp(pending.refID, pending.baseID, generation);
		if (!ref) return;
		UInt8* worldObject = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(ref, &worldObject, &root);
		//only undo our bit on the same live body, never copy stale filters or retain a body pointer.
		if (body && (size_t)body == pending.bodyIdentity
			&& (body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)) {
			body->filterFlags &= ~hkpWorldObject::kFilterFlag_NoCollision;
			((bhkWorldObject*)worldObject)->UpdateCollisionFilter();
		}
	}

	void ResetRoadsideDisables()
	{
		struct Guard { bool previous; ~Guard() { s_propDispatching = previous; } } guard{s_propDispatching};
		s_propDispatching = true;
		const UInt32 generation = ++s_propGeneration;
		PendingRoadsideDisable pending[8];
		UInt32 count = s_deferDisableCount;
		for (UInt32 i = 0; i < count; ++i) pending[i] = s_deferDisable[i];
		s_deferDisableCount = 0;
		s_propVetoLogTimer = s_propProbeLogTimer = 0;
		//pre-load still has the old world; restore our temporary collision suppression before leaving.
		for (UInt32 i = 0; i < count; ++i) RestoreRoadsideCollision(pending[i], generation);
	}

	void ProcessDeferredDisables(float dt)
	{
		if (s_propDispatching || !std::isfinite(dt) || dt < 0) return;
		if (s_propVetoLogTimer > 0) s_propVetoLogTimer -= dt;
		s_propDispatching = true;
		struct Guard { ~Guard() { s_propDispatching = false; } } guard;
		const UInt32 generation = s_propGeneration;
		for (UInt32 i = 0; i < s_deferDisableCount; ++i) s_deferDisable[i].time -= dt;
		for (UInt32 i = 0; i < s_deferDisableCount && generation == s_propGeneration;) {
			if (s_deferDisable[i].time > 0) { ++i; continue; }
			const auto pending = s_deferDisable[i];
			s_deferDisable[i] = s_deferDisable[--s_deferDisableCount];
			auto ref = ResolveRoadsideProp(pending.refID, pending.baseID, generation);
			if (!ref) continue;
			if (const char* veto = RoadsideSafety::Rejection(ref)) {
				LogRoadsideVeto(ref, veto, "deferred");
				RestoreRoadsideCollision(pending, generation);
				continue;
			}
			//remove the queue entry before disable can dispatch callbacks or reset the world.
			((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(ref);
		}
	}

	PropImpactResult DestroyRoadsideProp(TESObjectREFR* refr, float availableEnergyKJ,
		const RoadsideFx::Impact* impact)
	{
		PropImpactResult result;
		if (s_propDispatching || !refr || !refr->baseForm || refr->IsDeleted() || refr->GetDisabled()
			|| !std::isfinite(availableEnergyKJ) || availableEnergyKJ < 0) return result;
		for (UInt32 i = 0; i < s_deferDisableCount; ++i)
			if (s_deferDisable[i].refID == refr->refID) return result;
		const char* edid = refr->baseForm->GetEditorID();
		if (!edid) return result;
		result.spec = FindDestructible(edid);
		if (!result.spec) return result;
		if (const char* veto = RoadsideSafety::Rejection(refr, refr->baseForm->refID == RoadsideSafety::kMailboxBase)) {
			LogRoadsideVeto(refr, veto, "impact");
			return result;
		}
		if (availableEnergyKJ < result.spec->breakEnergyKJ) return result;
		const UInt32 refID = refr->refID, baseID = refr->baseForm->refID, generation = s_propGeneration;
		const float work = result.spec->impactWorkKJ;
		result.plant = result.spec->soundClass == VehicleImpact::kClass_Vegetation
			|| !_strnicmp(edid, "TreeJosh", 8);
		RoadsideFx::Impact fx = impact ? *impact : RoadsideFx::Impact{
			{refr->position.x,refr->position.y,refr->position.z + 20}, {0,1,0}, 0};
		s_propDispatching = true;
		struct Guard { ~Guard() { s_propDispatching = false; } } guard;
		auto revalidate = [&]() -> TESObjectREFR* {
			auto ref = ResolveRoadsideProp(refID, baseID, generation);
			if (ref) if (const char* veto = RoadsideSafety::Rejection(ref)) {
				LogRoadsideVeto(ref, veto, "after-effect");
				return nullptr;
			}
			return ref;
		};
		if (baseID == RoadsideSafety::kMailboxBase) {
			result.accepted = result.broke = RoadsideMailbox::Damage(refr, fx);
			if (result.broke) result.workKJ = work;
			return result;
		}
		if (RoadsideSigns::Supports(baseID)) {
			result.broke = RoadsideSigns::Strike(refr, fx, &result.accepted);
			if (result.accepted) result.workKJ = work;
			return result;
		}
		bool crate = baseID == RoadsideSafety::kCrateBase;
		if ((result.plant || crate) && VehicleImpact::Enabled()) {
			NiVector3 soundAt{fx.point.x,fx.point.y,fx.point.z};
			PlayRandomFromFolder("Data\\Sound\\fx\\fx\\melee\\sledge\\wood\\", .85f, &soundAt);
			Log("prop sound: ref %08X wood-smash requested gain 0.85 at %.1f/%.1f/%.1f",
				refID, soundAt.x, soundAt.y, soundAt.z);
		}
		auto current = revalidate();
		if (!current) return result;
		bool burst = (result.plant || crate) && RoadsideFx::Spawn(current, fx, crate);
		current = revalidate();
		if (!current) return result;
		if (crate && !burst) {
			LogRoadsideVeto(current, "crate-fx-not-ready", "impact");
			return result;
		}
		if (!burst) {
			SpawnDestructionCloud(current);
			current = revalidate();
			if (!current) return result;
		}
		//sound/fx callbacks finish before any source collision or visibility changes.
		bool deferred = !burst && s_deferDisableCount < 8;
		if (deferred) {
			auto& pending = s_deferDisable[s_deferDisableCount++];
			pending = PendingRoadsideDisable();
			pending.refID = refID;
			pending.baseID = baseID;
			UInt8* worldObject = nullptr;
			NiAVObject* root = nullptr;
			auto body = (hkpRigidBody*)HkResolveBody(current, &worldObject, &root);
			if (body && !(body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)) {
				pending.bodyIdentity = (size_t)body;
				body->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
				((bhkWorldObject*)worldObject)->UpdateCollisionFilter();
			}
		}
		else ((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(current);
		if (generation != s_propGeneration) return result;
		result.accepted = result.broke = true;
		result.workKJ = work;
		Log("prop: destroyed ref %08X base %08X energy %.3fkJ work %.3f hide %s",
			refID, baseID, availableEnergyKJ, work, deferred ? "150ms" : "immediate");
		if (result.plant) Log("prop fx: ref %08X %s speed %.2f point %.1f/%.1f/%.1f hide %s",
			refID,burst ? "burst" : "smoke-fallback",fx.speed,fx.point.x,fx.point.y,fx.point.z,
			deferred ? "150ms" : "immediate");
		return result;
	}

	void LoadDestructibles(const std::vector<RawConfigKey>& rawEntries, UInt32& invalid)
	{
		for (auto& raw : rawEntries) {
			float breakEnergy = 0, impactWork = 0;
			int soundClass = VehicleImpact::kClass_None;
			std::string reason;
			bool valid = !raw.key.empty() && raw.key.size() < sizeof(s_destructibles[0].editorID)
				&& VehicleImpact::ParseDestructibleValue(raw.value, breakEnergy, impactWork,
					soundClass, reason);
			if (!valid) {
				Log("config: [Destructibles] invalid %s=%s; expected breakKJ,workKJ[,class] with 0 < work <= break",
					raw.key.c_str(), raw.value.c_str());
				invalid++;
				continue;
			}
			UInt32 slot = s_destructibleCount;
			for (UInt32 i = 0; i < s_destructibleCount; i++)
				if (!_stricmp(raw.key.c_str(), s_destructibles[i].editorID)) {
					slot = i;
					Log("config: [Destructibles] duplicate %s; last value wins", raw.key.c_str());
					break;
				}
			if (slot == s_destructibleCount) {
				if (s_destructibleCount >= sizeof(s_destructibles) / sizeof(s_destructibles[0])) {
					Log("config: [Destructibles] table full; ignored %s", raw.key.c_str());
					invalid++;
					continue;
				}
				s_destructibleCount++;
			}
			DestructibleSpec& entry = s_destructibles[slot];
			strcpy_s(entry.editorID, sizeof(entry.editorID), raw.key.c_str());
			entry.breakEnergyKJ = breakEnergy;
			entry.impactWorkKJ = impactWork;
			entry.soundClass = soundClass;
			Log("prop config: %s break %.3f work %.3f class %d",entry.editorID,breakEnergy,impactWork,soundClass);
		}
		for (UInt32 i = 1; i < s_destructibleCount; i++) {
			DestructibleSpec entry = s_destructibles[i];
			UInt32 j = i;
			while (j > 0 && _stricmp(s_destructibles[j - 1].editorID, entry.editorID) > 0) {
				s_destructibles[j] = s_destructibles[j - 1];
				j--;
			}
			s_destructibles[j] = entry;
		}
		Log("config: loaded %u destructible prop definitions", s_destructibleCount);
	}

	void ClearDestructibles() { s_destructibleCount = 0; }
	bool RoadsideProbeDue(float dt)
	{
		s_propProbeLogTimer -= dt;
		if (s_propProbeLogTimer <= 0) {
			s_propProbeLogTimer = 0.5f;
			return true;
		}
		return false;
	}
}

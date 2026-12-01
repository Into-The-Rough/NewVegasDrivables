#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/Rotorcraft.h"
#include "drivables/RideApi.h"
#include "nvse/PluginAPI.h"
#include "audio/RotorcraftAudioState.h"
#include "dynamics/RotorWash.h"

#include "drivables/RotorWashActors.h"
#include "drivables/VehicleCombat.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "dynamics/RotorWashActors.h"

namespace Drivables::RotorWashActors
{
	static RotorWashActorsPolicy::Encounters s_encounters;
	static float s_timer = 0;
	static UInt32 s_generation = 0;
	static bool s_updating = false;
	static float s_logTimer = 0;
	static bool s_hadFields = false;
	static unsigned s_scanOffset = 0;

	void Reset()
	{
		s_encounters = {};
		s_timer = 0;
		s_logTimer = 0;
		s_hadFields = false;
		s_scanOffset = 0;
		++s_generation;
	}

	static Actor* Resolve(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	static const char* Rejection(Actor* actor, PlayerCharacter* pc)
	{
		if (!actor || actor == pc) return "missing/player";
		if (actor->IsDeleted() || actor->GetDisabled()) return "deleted/disabled";
		if (!actor->parentCell || !actor->GetRefNiNode()) return "unloaded";
		if (actor->lifeState != Actor::kLifeState_Alive) return "life state";
		if (!actor->baseProcess || actor->baseProcess->processLevel != 0) return "process";
		if (actor->GetIsGhost()) return "ghost";
		if (actor->GetHasKnockedState()) return "recovering";
		if (actor->GetSitSleepState()) return "seated";
		if (actor->IsInCombat(false)) return "combat";
		if (IsRegisteredVehicleActor(actor)) return "vehicle";
		if (IsLivingMountActor(actor)) return "mount";
		if (IsCombatSurrogate(actor->refID)) return "surrogate";
		return nullptr;
	}

	static void NoteRejection(UInt32 id, const char* reason, unsigned& budget)
	{
		if (!budget) return;
		--budget;
		Log("vertibird wash: skip actor %08X reason %s", id, reason);
	}

	static TESObjectREFR* Source(const Field& field, Actor* actor)
	{
		TESForm* form = LookupForm(field.hullID);
		TESObjectREFR* hull = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!hull || !hull->parentCell || !actor->parentCell || (hull->parentCell != actor->parentCell
			&& (!hull->parentCell->worldSpace || hull->parentCell->worldSpace != actor->parentCell->worldSpace))) return nullptr;
		return hull;
	}

	void Update(const Field* fields, unsigned count, float dt)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (s_updating || !ui || ui->currentMode != 1 || ConfigMenu::IsOpen() || ConsoleIsOpen()
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.5f) return;
		struct Scope {
			Scope() { s_updating = true; }
			~Scope() { s_updating = false; }
		} scope;
		s_timer += dt;
		if (s_timer < RotorWashActorsPolicy::kInterval) return;
		float elapsed = s_timer;
		s_timer = 0;
		s_encounters.Begin(elapsed);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		ProcessManager* pm = ProcessManager::Get();
		UInt32 ids[256];
		unsigned used = 0;
		//snapshot before hostility perks or ragdoll callbacks can change the actor list
		if (count && pc && pm) {
			unsigned walked = 0;
			for (auto n = pm->highActors.Head(); n && walked++ < 512; n = n->next) {
				if (n->data && used < _countof(ids)) ids[used++] = n->data->refID;
			}
		}
		UInt32 generation = s_generation;
		unsigned pushed = 0;
		unsigned inWashCount = 0;
		unsigned queries = 0;
		unsigned start = s_scanOffset;
		s_scanOffset = used ? (start + RotorWashActorsPolicy::kMaxQueries) % used : 0;
		s_logTimer -= elapsed;
		bool report = (count || s_hadFields) && s_logTimer <= 0;
		if (report) s_logTimer = 2;
		unsigned logBudget = report ? 4 : 0;
		if (count || report) s_hadFields = count != 0;
		for (unsigned scanned = 0; scanned < used; ++scanned) {
			unsigned i = (start + scanned) % used;
			Actor* actor = Resolve(ids[i]);
			if (!actor || actor == pc || !actor->parentCell) continue;
			const Field* best = nullptr;
			for (unsigned j = 0; j < count; ++j) {
				const Field& f = fields[j];
				if (RotorWashActorsPolicy::InWash(actor->position.x - f.surface.x,
					actor->position.y - f.surface.y, actor->position.z - f.surface.z,
					f.hub.z - f.surface.z, f.strength)
					&& (!best || f.strength > best->strength)) best = &f;
			}
			if (!best) continue;
			++inWashCount;
			if (!s_encounters.Ready(ids[i])) { NoteRejection(ids[i], "already rolled/cooldown/capacity", logBudget); continue; }
			if (const char* reason = Rejection(actor, pc)) { NoteRejection(ids[i], reason, logBudget); continue; }
			if (pushed >= RotorWashActorsPolicy::kMaxPushes) { NoteRejection(ids[i], "push budget; retry", logBudget); continue; }
			TESObjectREFR* hull = Source(*best, actor);
			if (!hull) { NoteRejection(ids[i], "source/world", logBudget); continue; }
			bool creature = actor->IsCreature();
			if (creature) {
				BSBound* bounds = actor->baseProcess->GetBoundingBox();
				float scale = actor->GetScale();
				if (!bounds || !RotorWashActorsPolicy::SmallCreature(bounds->dimensions.x * scale,
					bounds->dimensions.y * scale, bounds->dimensions.z * scale)) {
					NoteRejection(ids[i], "creature size", logBudget);
					continue;
				}
			}
			float frac = 1;
			UInt32 hitID = 0;
			bool complete = false;
			if (queries >= RotorWashActorsPolicy::kMaxQueries) { NoteRejection(ids[i], "query budget; retry", logBudget); continue; }
			++queries;
			bool hit = ProbeRay(best->hub.x, best->hub.y, best->hub.z,
				actor->position.x, actor->position.y, actor->position.z + 35,
				VehicleFilterInfo(hull, LAYER_CAMERAPICK), &frac, &hitID,
				nullptr, nullptr, nullptr, nullptr, true, &complete);
			if (!complete) { NoteRejection(ids[i], "query incomplete", logBudget); continue; }
			if (hit && hitID != ids[i] && frac < 0.98f) { NoteRejection(ids[i], "obstructed", logBudget); continue; }
			SInt32 reaction = 0;
			bool hostile = ThisCall<bool>(0x8B06D0, actor, pc, UInt8(0), &reaction, UInt8(0));
			if (generation != s_generation) return;
			actor = Resolve(ids[i]);
			pc = PlayerCharacter::GetSingleton();
			if (hostile) { NoteRejection(ids[i], "hostile", logBudget); continue; }
			if (!pc || Rejection(actor, pc) || !Source(*best, actor)) {
				NoteRejection(ids[i], "state changed", logBudget);
				continue;
			}
			if (!RotorWashActorsPolicy::InWash(actor->position.x - best->surface.x,
				actor->position.y - best->surface.y, actor->position.z - best->surface.z,
				best->hub.z - best->surface.z, best->strength)) {
				NoteRejection(ids[i], "moved out of wash", logBudget);
				continue;
			}
			float force = actor->AdjustPushForce(creature ? 2.5f : 1.5f);
			if (!std::isfinite(force) || force <= 0) { NoteRejection(ids[i], "invalid force", logBudget); continue; }
			//only a valid attempt consumes the encounter; a failed roll still stays failed
			if (!s_encounters.Enter(ids[i])) continue;
			if (!creature && GetRandomUInt(100) >= RotorWashActorsPolicy::kNPCChance) {
				NoteRejection(ids[i], "chance", logBudget);
				continue;
			}
			NiVector3 origin(best->surface.x, best->surface.y, actor->position.z - 8);
			Log("vertibird wash: push actor %08X hull %08X creature %u strength %.2f force %.2f",
				ids[i], best->hullID, creature, best->strength, force);
			actor->baseProcess->PushActorAway(actor, origin.x, origin.y, origin.z, force);
			if (generation != s_generation) return;
			actor = Resolve(ids[i]);
			if (actor && actor->baseProcess && actor->baseProcess->processLevel == 0)
				Log("vertibird wash: result actor %08X knocked %u", ids[i], actor->GetHasKnockedState() ? 1u : 0u);
			++pushed;
		}
		s_encounters.End(elapsed);
		if (report) Log("vertibird wash: scan fields %u actors %u in-wash %u queries %u pushes %u radius %.0f chance %u",
			count, used, inWashCount, queries, pushed, RotorWashActorsPolicy::kRadius, RotorWashActorsPolicy::kNPCChance);
	}
}

#include "nvse/GameAPI.h"
#include "Records.h"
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

#include "drivables/Config.h"
#include "drivables/Repulsor.h"
#include "drivables/VehicleCombat.h"
#include "drivables/HorseFalls.h"
#include "drivables/HorseOwnership.h"
#include "drivables/HorsePetting.h"
#include "drivables/HorseTethers.h"
#include "dynamics/RepulsorPolicy.h"

namespace Drivables::Repulsor
{
	using namespace RepulsorPolicy;
	static UInt32 s_vehicleID = 0;
	static DWORD s_firedTick = 0;
	static bool s_fired = false;
	static UInt32 s_generation = 0;

	enum Skip { kHit, kGone, kState, kCompanion, kSeated, kNoKnockdown, kVehicle, kHorseBusy,
		kRange, kBlocked, kRefused, kSkipCount };
	static const char* const kSkipNames[kSkipCount] = { "hit", "gone", "state", "companion",
		"seated", "no-knockdown", "vehicle", "horse-busy", "range", "blocked", "refused" };

	struct Victim
	{
		UInt32 refID;
		float distance;
	};

	float Flash(UInt32 refID)
	{
		if (!s_fired || !refID || refID != s_vehicleID) return 0;
		return FlashAt((GetTickCount() - s_firedTick) * 0.001f);
	}

	void Reset()
	{
		s_fired = false;
		s_vehicleID = 0;
		++s_generation;
	}

	static Actor* Resolve(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	//horses fall through the horse-fall registry, which lifts their no-knockdown flag
	static Skip Classify(Actor* actor, PlayerCharacter* pc)
	{
		if (!actor || !pc || actor == pc || actor->IsDeleted() || actor->GetDisabled()
			|| !actor->parentCell || !actor->GetRefNiNode()) return kGone;
		if (actor->lifeState != Actor::kLifeState_Alive || !actor->baseProcess
			|| actor->baseProcess->processLevel != 0 || actor->GetIsGhost()
			|| actor->GetHasKnockedState()) return kState;
		if (IsLivingMountActor(actor)) {
			UInt32 id = actor->refID;
			return AnySessionDriving(id) || SessionForVehicle(id) || HorseFalls::Holds(id)
				|| HorseTethers::Contains(id) || HorsePettingActive(id) ? kHorseBusy : kHit;
		}
		if (actor->isTeammate) return kCompanion;
		if (actor->GetSitSleepState()) return kSeated;
		TESActorBase* base = (TESActorBase*)actor->baseForm;
		if (base && (base->baseData.flags & (TESActorBaseData::kFlags_NoKnockdowns
			| TESActorBaseData::kFlags_NotPushable))) return kNoKnockdown;
		if (IsRegisteredVehicleActor(actor) || IsCombatSurrogate(actor->refID)
			|| IsAiSessionDriver(actor->refID)) return kVehicle;
		return kHit;
	}

	static bool SameWorld(TESObjectREFR* vehicle, Actor* actor)
	{
		TESObjectCELL* a = vehicle->parentCell;
		TESObjectCELL* b = actor->parentCell;
		return a && b && (a == b || (a->worldSpace && a->worldSpace == b->worldSpace));
	}

	bool Fire(TESObjectREFR* vehicle, PlayerCharacter* pc, const Config& config)
	{
		if (!vehicle || !pc || !vehicle->parentCell) return false;
		DWORD now = GetTickCount();
		if (!Ready(s_fired, (now - s_firedTick) * 0.001f, config.repulsorCooldown)) return false;
		float radius = Radius(config.repulsorRadius);
		float base = BaseForce(config.repulsorForce);
		s_fired = true;
		s_firedTick = now;
		s_vehicleID = vehicle->refID;
		UInt32 generation = ++s_generation;
		NiVector3 centre = vehicle->position;
		UInt32 ids[kMaxActors];
		unsigned used = 0;
		//snapshot before the attacked-by reactions or ragdoll callbacks can change the actor list
		if (ProcessManager* pm = ProcessManager::Get()) {
			unsigned walked = 0;
			for (auto n = pm->highActors.Head(); n && walked++ < 512 && used < kMaxActors; n = n->next)
				if (n->data) ids[used++] = n->data->refID;
		}
		Victim victims[kMaxPushes];
		unsigned count = 0, rays = 0;
		unsigned skips[kSkipCount] = {};
		UInt32 filter = VehicleFilterInfo(vehicle, LAYER_CAMERAPICK);
		for (unsigned i = 0; i < used && count < kMaxPushes; ++i) {
			Actor* actor = Resolve(ids[i]);
			if (!actor || actor == pc) continue;
			if (!SameWorld(vehicle, actor)) { ++skips[kGone]; continue; }
			float dx = actor->position.x - centre.x, dy = actor->position.y - centre.y,
				dz = actor->position.z - centre.z;
			float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (!std::isfinite(distance) || distance > radius) { ++skips[kRange]; continue; }
			Skip reason = Classify(actor, pc);
			if (reason != kHit) { ++skips[reason]; continue; }
			float planar = std::sqrt(dx * dx + dy * dy);
			if (planar > kRayStandoff) {
				if (rays >= kMaxRays) break;
				++rays;
				//the ray starts clear of the rider, the probe does not skip the player
				float out = kRayStandoff / planar;
				float frac = 1;
				UInt32 hitID = 0;
				bool complete = false;
				bool hit = ProbeRay(centre.x + dx * out, centre.y + dy * out, centre.z + kHubLift,
					actor->position.x, actor->position.y, actor->position.z + kTorsoLift, filter,
					&frac, &hitID, nullptr, nullptr, nullptr, nullptr, true, &complete);
				if (!complete || (hit && hitID != ids[i] && frac < 0.98f)) { ++skips[kBlocked]; continue; }
			}
			victims[count++] = { ids[i], distance };
		}
		unsigned pushed = 0, knocked = 0;
		for (unsigned v = 0; v < count; ++v) {
			UInt32 id = victims[v].refID;
			Actor* actor = Resolve(id);
			pc = PlayerCharacter::GetSingleton();
			if (Classify(actor, pc) != kHit) { ++skips[kRefused]; continue; }
			bool horse = IsLivingMountActor(actor);
			bool assault = !horse || !HorseOwnership::IsOwned(actor);
			if (assault) {
				//attacked-by owns aggression, faction and crime, and bails on a ragdolling actor
				ThisCall<void>(0x8987F0, actor, pc, nullptr);
				if (generation != s_generation) return true;
				actor = Resolve(id);
				pc = PlayerCharacter::GetSingleton();
				if (Classify(actor, pc) != kHit) { ++skips[kRefused]; continue; }
			}
			if (horse && !HorseFalls::BeginCrash(actor)) { ++skips[kRefused]; continue; }
			float force = actor->AdjustPushForce(ForceAt(victims[v].distance, radius, base));
			if (!std::isfinite(force) || force <= 0) { ++skips[kRefused]; continue; }
			actor->baseProcess->PushActorAway(actor, centre.x, centre.y,
				actor->position.z - kOriginDrop, force);
			if (generation != s_generation) return true;
			++pushed;
			actor = Resolve(id);
			bool down = actor && actor->GetHasKnockedState();
			if (down) ++knocked;
			Log("repulsor: hit %08X %s distance %.0f force %.1f assault %u knocked %u", id,
				horse ? "horse" : actor && actor->IsCreature() ? "creature" : "npc",
				victims[v].distance, force, assault ? 1u : 0u, down ? 1u : 0u);
		}
		char detail[256];
		int at = 0;
		for (unsigned k = 1; k < kSkipCount && at < (int)sizeof(detail); ++k)
			if (skips[k]) at += snprintf(detail + at, sizeof(detail) - at, " %s %u", kSkipNames[k], skips[k]);
		detail[at < (int)sizeof(detail) ? at : sizeof(detail) - 1] = 0;
		Log("repulsor: fire %08X radius %.0f actors %u rays %u pushed %u knocked %u skipped%s",
			s_vehicleID, radius, used, rays, pushed, knocked, at ? detail : " none");
		Records::Knockdowns(knocked);
		return true;
	}
}

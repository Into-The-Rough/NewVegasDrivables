#include "drivables/MountedMelee.h"
#include "drivables/CowboyLasso.h"
#include "drivables/HorseFalls.h"
#include "drivables/HorseGunfire.h"
#include "drivables/WeaponFire.h"
#include "drivables/Records.h"
#include "RideControls.h"
#include "drivables/MountInput.h"
#include "drivables/MountLineOfSight.h"
#include "drivables/SealedCab.h"
#include "drivables/MountProxyPair.h"
#include "nvse/GameAPI.h"
#include "drivables/PedestrianImpact.h"
#include "drivables/RaceActorCollision.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSettings.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/settings_enum.h"
#include "internal/havok.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "HavokBodyApi.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/EngineUI.h"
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
#include <atomic>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/CamTrim.h"
#include "drivables/DriveCamera.h"
#include "drivables/RideCameraInput.h"
#include "drivables/HorseGunPose.h"
#include "drivables/HorseGunPosePolicy.h"
#include "drivables/HorseMount.h"
#include "drivables/LivingMount.h"
#include "drivables/OneBody.h"
#include "drivables/AiGunnery.h"
#include "drivables/RiderAnim.h"
#include "drivables/CompanionPassenger.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/HavokPhysics.h"
#include "drivables/Log.h"
#include "drivables/VehicleDamageFx.h"
#include "drivables/VehicleCombat.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/RaceWeapons.h"
#include "drivables/CombatSurrogatePolicy.h"
#include "drivables/CombatTargetWatch.h"
#include "drivables/VehicleGlass.h"
#include "drivables/Traffic.h"
#include "drivables/RideAssault.h"
#include "drivables/RideApi.h"
#include "drivables/OrganicHits.h"
#include "drivables/RunOverPush.h"
#include "drivables/MountCharge.h"
#include "drivables/MountChargePolicy.h"
#include "drivables/ActorVelocity.h"
#include "drivables/PlayerSide.h"
#include "drivables/HungParts.h"

namespace Drivables {
	struct CombatProxyEntry {
		UInt32 refID;
		UInt8 reasons;
	};
	static CombatProxyEntry s_combatProxyQueue[64];
	UInt32 s_combatProxyCount = 0;
	UInt32 s_combatProxyDropped = 0;
	float s_combatProxyTimer = 0;
	bool s_combatProxyFirstScan = false;
	bool s_combatProxyReleasing = false;

	static Actor* ResolveActor(UInt32 refID)
	{
		TESForm* form = LookupForm(refID);
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	void LogCombatActorState(UInt32 refID, const char* reason)
	{
		Actor* actor = refID ? ResolveActor(refID) : nullptr;
		if (!actor || actor->IsDeleted()) return;
		int bankIndex = -1;
		UInt32 hullID = 0;
		bool owned = false, applied = false, exposed = false;
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			const VehicleSessionState& bank = s_aiSessions[i];
			if (!bank.aiNpc.Matches(refID, actor)) continue;
			bankIndex = (int)i;
			hullID = bank.vehRefID;
			owned = bank.aiNpc.GhostOwned();
			applied = bank.aiNpc.GhostApplied();
			exposed = HasExposedOccupants(bank.cfg);
			break;
		}
		const char* name = actor->baseForm ? actor->baseForm->GetName() : nullptr;
		Log("combat actor: reason %s ref %08X base %08X name %s hp %.1f dead %u disabled %u "
			"ghost-extra %u ghost-effective %u cache %u process %d bank %d hull %08X exposed %u owned %u applied %u surrogate %u cell %08X",
			reason, refID, actor->baseForm ? actor->baseForm->refID : 0, name ? name : "",
			actor->avOwner.GetActorValue(kAVCode_Health), actor->GetDead(), actor->GetDisabled(),
			actor->extraDataList.HasType(kXData_ExtraGhost), actor->GetIsGhost(),
			actor->baseProcess && actor->baseProcess->cachedValues,
			actor->baseProcess ? (int)actor->baseProcess->processLevel : -1, bankIndex, hullID, exposed, owned, applied,
			IsCombatSurrogate(refID), actor->parentCell ? actor->parentCell->refID : 0);
	}

	constexpr float kEnclosedHullAimLift = 60.0f;

	bool EnclosedAiPilot(UInt32 refID)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			const VehicleSessionState& bank = s_aiSessions[i];
			if (bank.driving && bank.aiNpc.RefID() == refID && HasEnclosedCabin(bank.cfg)) return true;
		}
		return false;
	}

	//the player's nose gun projectile sets the lead: a beam or hitscan round needs none
	float GunLeadSpeed()
	{
		if (!s_playerSession.driving || !s_playerSession.cfg.weaponLow) return 0;
		TESForm* vf = LookupForm(s_playerSession.vehRefID);
		TESForm* wf = vf ? LookupForm(SiblingFormID((TESObjectREFR*)vf, s_playerSession.cfg.weaponLow)) : nullptr;
		BGSProjectile* proj = wf && wf->typeID == kFormType_TESObjectWEAP ? ((TESObjectWEAP*)wf)->projectile : nullptr;
		//projectile types: 1 missile, 2 lobber, 4 beam, 8 flame, 16 continuous beam
		if (!proj || (proj->projFlags & BGSProjectile::kFlags_Hitscan) || proj->type == 4 || proj->type == 16) return 0;
		return proj->speed > 1 ? proj->speed : 0;
	}

	float ShipMissileSpeed() { return s_cfgGlobal.shipMissileSpeed; }

	void MissileHullHit(UInt32 hullID, UInt32 targetID)
	{
		if (!hullID || !targetID || !OneBody::IsHull(hullID) || !(s_cfgGlobal.airMissileHit > 0)) return;
		//a spawned chaser's hull carries no registry profile, the ride's own lookup falls back to its base
		TESForm* form = LookupForm(hullID);
		Config* profile = form && form->typeID == kFormType_TESObjectREFR ? ProfileForVehicle((TESObjectREFR*)form) : nullptr;
		if (!profile || !(IsVtolAircraft(*profile) || profile->fixedWing)) return;
		float before = OneBody::Health(hullID);
		float after = OneBody::Damage(hullID, s_cfgGlobal.airMissileHit);
		Log("air hit: hull %08X guided missile %.0f hp %.0f -> %.0f", hullID, s_cfgGlobal.airMissileHit, before, after);
	}

	bool HostileRideDriver(UInt32 refID)
	{
		if (!refID || !s_playerSession.driving) return false;
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			const VehicleSessionState& bank = s_aiSessions[i];
			if (bank.driving && bank.aiNpc.RefID() == refID
				&& (bank.navigation.chaseTargetID == s_playerSession.vehRefID
					|| bank.navigation.chaseTargetID == 0x14)) return true;
		}
		return false;
	}

	void AdjustExposedRiderAimPoint(Actor* actor, NiVector3& point)
	{
		if (!actor) return;
		//the player inside a closed cabin parks the body above the hull like an ai pilot does
		if (actor == (Actor*)PlayerCharacter::GetSingleton() && s_playerSession.driving
			&& HasEnclosedCabin(s_playerSession.cfg)) {
			TESForm* form = LookupForm(s_playerSession.vehRefID);
			if (form && form->typeID == kFormType_TESObjectREFR) {
				const TESObjectREFR* hull = (const TESObjectREFR*)form;
				point = {hull->position.x, hull->position.y, hull->position.z + kEnclosedHullAimLift};
			}
			return;
		}
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			const VehicleSessionState& bank = s_aiSessions[i];
			if (bank.driving && bank.aiNpc.Matches(actor->refID, actor) && HasEnclosedCabin(bank.cfg)) {
				//the pilot sits inside the hull, so a shot at the pilot is a shot at the hull
				TESForm* form = LookupForm(bank.vehRefID);
				if (form && form->typeID == kFormType_TESObjectREFR) {
					const TESObjectREFR* hull = (const TESObjectREFR*)form;
					point = {hull->position.x, hull->position.y, hull->position.z + kEnclosedHullAimLift};
				}
				return;
			}
			if (!bank.driving || !bank.aiNpc.Matches(actor->refID, actor) || !HasExposedOccupants(bank.cfg)
				|| !bank.seatedRiderWorldValid || !bank.seatedRiderVisualActive
				|| actor->GetRefNiNode() != bank.seatedRiderSceneRoot) continue;
			//the capsule parks above the ride; aim uses the visible body's translation
			point.x += bank.seatedRiderWorld.x - actor->position.x;
			point.y += bank.seatedRiderWorld.y - actor->position.y;
			point.z += bank.seatedRiderWorld.z - actor->position.z;
			return;
		}
	}

	static CombatActors* ActorCombatGroup(Actor* actor)
	{
		CombatController* controller = actor ? actor->GetCombatController() : nullptr;
		return controller ? controller->combatGroup : nullptr;
	}

	static bool CombatGroupHasTarget(CombatActors* group, Actor* target)
	{
		return group && target && ((bool(__thiscall*)(CombatActors*, Actor*))0x9865B0)(group, target);
	}

	static bool CombatGroupAddTarget(CombatActors* group, Actor* target)
	{
		return group && target && ((bool(__thiscall*)(CombatActors*, Actor*))0x986410)(group, target);
	}

	static void CombatGroupRemoveTarget(CombatActors* group, Actor* target)
	{
		if (group && target)
			((void(__thiscall*)(CombatActors*, Actor*))0x986500)(group, target);
	}

	static void CombatControllerSetTarget(CombatController* controller, Actor* target)
	{
		if (controller && target)
			((void(__thiscall*)(CombatController*, Actor*))0x980830)(controller, target);
	}

	//the proxy predates one-body hulls and re-resolves its vehicle internally, for a
	//hull session the combat actor is the glued surrogate instead
	static Actor* ResolveCombatActor()
	{
		Actor* veh = ResolveVehicle();
		return veh ? veh : ResolveSurrogate();
	}

	static bool ShouldAttackPlayer(Actor* actor, PlayerCharacter* pc)
	{
		SInt32 reaction = 0;
		return actor && pc && ((bool(__thiscall*)(Actor*, Actor*, UInt8, SInt32*, UInt8))0x8B06D0)(actor, pc, 0, &reaction, 0);
	}

	void QueueCombatProxy(UInt32 refID, UInt8 reason)
	{
		if (!refID || s_combatProxyReleasing || (HasExposedRider(s_cfg) && !s_cfg.livingMount)) return;
		for (UInt32 i = 0; i < s_combatProxyCount; i++) {
			if (s_combatProxyQueue[i].refID == refID) {
				s_combatProxyQueue[i].reasons |= reason;
				return;
			}
		}
		if (s_combatProxyCount >= 64) {
			s_combatProxyDropped++;
			return;
		}
		s_combatProxyQueue[s_combatProxyCount].refID = refID;
		s_combatProxyQueue[s_combatProxyCount].reasons = reason;
		s_combatProxyCount++;
	}

	static bool ValidCombatProxyActor(Actor* actor, Actor* veh, PlayerCharacter* pc)
	{
		return actor && actor != veh && actor != pc && actor->parentCell && actor->baseProcess
			&& actor->lifeState == Actor::kLifeState_Alive && !actor->isTeammate
			&& !IsRegisteredVehicleActor(actor) && !IsCombatSurrogate(actor->refID);
	}

	//the player and seated companions park their capsules above the ride, the surrogate stands in for them
	static UInt32 RideOccupants(PlayerCharacter* pc, UInt32* refs)
	{
		refs[0] = pc ? pc->refID : 0;
		return 1 + SeatedCompanions(refs + 1, kPassengerCapacity);
	}

	//compares pointers only, a stored combat target can outlive its actor
	static bool IsRideOccupant(Actor* actor, PlayerCharacter* pc)
	{
		if (!actor) return false;
		UInt32 refs[1 + kPassengerCapacity];
		UInt32 count = RideOccupants(pc, refs);
		for (UInt32 i = 0; i < count; i++)
			if (refs[i] && ResolveActor(refs[i]) == actor) return true;
		return false;
	}

	static bool GroupHoldsOccupant(CombatActors* group, PlayerCharacter* pc)
	{
		UInt32 refs[1 + kPassengerCapacity];
		UInt32 count = RideOccupants(pc, refs);
		for (UInt32 i = 0; i < count; i++) {
			Actor* occupant = refs[i] ? ResolveActor(refs[i]) : nullptr;
			if (occupant && CombatGroupHasTarget(group, occupant)) return true;
		}
		return false;
	}

	static void RemoveOccupantTargets(UInt32 actorID, PlayerCharacter* pc)
	{
		UInt32 refs[1 + kPassengerCapacity];
		UInt32 count = RideOccupants(pc, refs);
		for (UInt32 i = 0; i < count; i++) {
			Actor* actor = ResolveActor(actorID);
			Actor* veh = ResolveCombatActor();
			Actor* occupant = refs[i] ? ResolveActor(refs[i]) : nullptr;
			if (!occupant || !veh || !ValidCombatProxyActor(actor, veh, pc)) continue;
			CombatActors* group = ActorCombatGroup(actor);
			if (CombatGroupHasTarget(group, occupant)) CombatGroupRemoveTarget(group, occupant);
		}
	}

	//an exposed rider is the player in person, the proxy queue only drains for a proxied ride.
	//a knocked actor refuses combat until it is back on its feet, so the provoke waits for that
	struct RiderProvocation {
		UInt32 refID;
		UInt8 reason;
		float remaining, nextTry;
	};
	static RiderProvocation s_riderProvocations[16];
	static UInt32 s_riderProvocationCount = 0;
	constexpr float kRiderProvocationWindow = 8.0f;
	constexpr float kRiderProvocationRetry = 0.5f;

	//true once the actor is fighting the rider or can never be made to
	static bool TryProvokeRider(RiderProvocation& entry)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Actor* actor = ResolveActor(entry.refID);
		if (!pc || !actor || actor == pc || !actor->parentCell || !actor->baseProcess
			|| actor->lifeState != Actor::kLifeState_Alive || PlayerSide::Holds(actor)
			|| IsRegisteredVehicleActor(actor) || IsCombatSurrogate(actor->refID))
			return true;
		if (actor->GetCombatTarget() == pc) return true;
		SInt32 knocked = actor->baseProcess->GetKnockedState();
		if (knocked != 0) {
			if (entry.remaining <= 0)
				Log("combat: %08X still down after %.0fs, provoke dropped", entry.refID, kRiderProvocationWindow);
			return false;
		}
		//someone the ride has just bowled over knows exactly where the rider is
		DetectionData* detection = actor->baseProcess->GetDetectionData(pc, 0);
		if (detection) {
			detection->detectionValue = 100;
			detection->detectionLevel = 3;
			detection->detectedLocation = pc->position;
			detection->inLOS = true;
			detection->byte1F = 1;
		}
		bool grouped = CombatGroupHasTarget(ActorCombatGroup(actor), pc);
		if (!grouped) actor->ForceAttackActor(pc, nullptr, 0, 0, 0, 0, 1, 0);
		actor = ResolveActor(entry.refID);
		if (!actor) return true;
		grouped = CombatGroupHasTarget(ActorCombatGroup(actor), pc);
		if (grouped && actor->GetCombatTarget() != pc && actor->GetCombatController())
			CombatControllerSetTarget(actor->GetCombatController(), pc);
		actor = ResolveActor(entry.refID);
		Actor* after = actor ? actor->GetCombatTarget() : nullptr;
		float dx = actor ? actor->position.x - pc->position.x : 0, dy = actor ? actor->position.y - pc->position.y : 0;
		Log("combat: %08X reason %02X turns on the rider, target %08X group %d combat %d sit %u detect %d/%u los %d dist %.0f",
			entry.refID, entry.reason, after ? after->refID : 0, grouped ? 1 : 0,
			actor && actor->isInCombat ? 1 : 0, actor ? actor->GetSitSleepState() : 0,
			detection ? detection->detectionValue : -999, detection ? detection->detectionLevel : 0,
			detection ? (detection->inLOS ? 1 : 0) : -1, sqrtf(dx * dx + dy * dy));
		return after == pc;
	}

	void ProvokeRider(UInt32 refID, UInt8 reason)
	{
		if (!s_aiDriving && PlayerSide::Holds(ResolveActor(refID))) return;
		if (s_aiDriving || !HasExposedRider(s_cfg)) {
			QueueCombatProxy(refID, reason);
			return;
		}
		for (UInt32 i = 0; i < s_riderProvocationCount; i++)
			if (s_riderProvocations[i].refID == refID) {
				s_riderProvocations[i].reason |= reason;
				s_riderProvocations[i].remaining = kRiderProvocationWindow;
				return;
			}
		if (s_riderProvocationCount >= 16) return;
		s_riderProvocations[s_riderProvocationCount++] = {refID, reason, kRiderProvocationWindow, 0};
	}

	void UpdateRiderProvocations(float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		for (UInt32 i = 0; i < s_riderProvocationCount;) {
			RiderProvocation& entry = s_riderProvocations[i];
			entry.remaining -= dt;
			entry.nextTry -= dt;
			bool done = false;
			if (entry.nextTry <= 0) {
				entry.nextTry = kRiderProvocationRetry;
				done = TryProvokeRider(entry);
			}
			if (done || entry.remaining <= 0)
				s_riderProvocations[i] = s_riderProvocations[--s_riderProvocationCount];
			else
				i++;
		}
	}

	static bool RedirectCombatProxy(UInt32 actorID, UInt8 reasons)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Actor* veh = ResolveCombatActor();
		Actor* actor = ResolveActor(actorID);
		if (!veh || !ValidCombatProxyActor(actor, veh, pc)) return false;

		Actor* before = actor->GetCombatTarget();
		UInt32 beforeID = before ? before->refID : 0;
		CombatActors* group = ActorCombatGroup(actor);
		bool groupAttempted = group != nullptr;
		bool added = group && CombatGroupAddTarget(group, veh);

		actor = ResolveActor(actorID);
		veh = ResolveCombatActor();
		if (added && veh && ValidCombatProxyActor(actor, veh, pc)) {
			group = ActorCombatGroup(actor);
			if (group && CombatGroupHasTarget(group, veh)) {
				RemoveOccupantTargets(actorID, pc);

				actor = ResolveActor(actorID);
				veh = ResolveCombatActor();
				if (veh && ValidCombatProxyActor(actor, veh, pc)) {
					group = ActorCombatGroup(actor);
					if (group && CombatGroupHasTarget(group, veh) && !GroupHoldsOccupant(group, pc)) {
						CombatControllerSetTarget(actor->GetCombatController(), veh);
						actor = ResolveActor(actorID);
						veh = ResolveCombatActor();
						Actor* after = actor ? actor->GetCombatTarget() : nullptr;
						if (actor && veh && after == veh) {
							Log("combat proxy: actor %08X reason %02X group swap target %08X -> %08X",
								actorID, reasons, beforeID, after->refID);
							return true;
						}
					}
				}
			}
		}

		actor = ResolveActor(actorID);
		veh = ResolveCombatActor();
		if (!veh || !ValidCombatProxyActor(actor, veh, pc)) return false;
		if (actor->isInCombat || actor->GetCombatTarget())
			actor->StopCombat(nullptr);

		actor = ResolveActor(actorID);
		veh = ResolveCombatActor();
		if (!veh || !ValidCombatProxyActor(actor, veh, pc)) return false;
		actor->ForceAttackActor(veh, nullptr, 0, 0, 0, 0, 1, 0);

		actor = ResolveActor(actorID);
		veh = ResolveCombatActor();
		Actor* after = actor ? actor->GetCombatTarget() : nullptr;
		bool ok = actor && veh && (after == veh || CombatGroupHasTarget(ActorCombatGroup(actor), veh));
		Log("combat proxy: actor %08X reason %02X fallback %d/%d target %08X -> %08X ok %d",
			actorID, reasons, groupAttempted ? 1 : 0, added ? 1 : 0,
			beforeID, after ? after->refID : 0, ok ? 1 : 0);
		return ok;
	}

	//the car takes the riders' places in the attacker's group list, the attacker keeps its own target
	static bool ListCarForRiders(UInt32 actorID, PlayerCharacter* pc)
	{
		Actor* veh = ResolveCombatActor();
		Actor* actor = ResolveActor(actorID);
		if (!veh || !ValidCombatProxyActor(actor, veh, pc)) return false;
		CombatActors* group = ActorCombatGroup(actor);
		if (!group || (!CombatGroupHasTarget(group, veh) && !CombatGroupAddTarget(group, veh))) return false;
		RemoveOccupantTargets(actorID, pc);
		actor = ResolveActor(actorID);
		veh = ResolveCombatActor();
		if (!veh || !ValidCombatProxyActor(actor, veh, pc)) return false;
		group = ActorCombatGroup(actor);
		if (!group || !CombatGroupHasTarget(group, veh) || GroupHoldsOccupant(group, pc)) return false;
		Actor* target = actor->GetCombatTarget();
		Log("combat proxy: actor %08X group lists %08X in the riders' place, target %08X kept",
			actorID, veh->refID, target ? target->refID : 0);
		return true;
	}

	//per-attacker motion between scans, the engine's stored target location and its
	//distance from the live target tell approach failures apart
	struct AttackerTrace {
		UInt32 refID;
		NiVector3 position;
	};
	static AttackerTrace s_attackerTrace[64];
	static unsigned s_attackerTraceCount = 0;

	static float AttackerDisplacement(Actor* actor)
	{
		for (unsigned i = 0; i < s_attackerTraceCount; i++) {
			if (s_attackerTrace[i].refID != actor->refID) continue;
			float dx = actor->position.x - s_attackerTrace[i].position.x;
			float dy = actor->position.y - s_attackerTrace[i].position.y;
			s_attackerTrace[i].position = actor->position;
			return sqrtf(dx * dx + dy * dy);
		}
		if (s_attackerTraceCount < 64)
			s_attackerTrace[s_attackerTraceCount++] = {actor->refID, actor->position};
		return -1.0f;
	}

	//a stored record keeps its actor pointer after that actor is deleted, a retired
	//combat target among them, so the pointer is only read when the process lists still hold it
	static bool LiveActorPointer(Actor* candidate, Actor* veh, PlayerCharacter* pc)
	{
		if (!candidate) return false;
		if (candidate == veh || candidate == (Actor*)pc) return true;
		ProcessManager* pm = ProcessManager::Get();
		if (!pm) return false;
		for (auto node = pm->highActors.Head(); node; node = node->next)
			if (node->data == candidate) return true;
		return false;
	}

	static void LogStoredTarget(Actor* actor, CombatController* controller, Actor* veh, PlayerCharacter* pc)
	{
		//CombatState +0xE8 holds the current CombatTarget (0x97FB60), its element layout is
		//target +0x00, stored world locations +0x08/+0x18, los counters +0x64/+0x65
		CombatState* state = controller ? controller->combatState : nullptr;
		UInt8* ct = state ? *(UInt8**)((UInt8*)state + 0xE8) : nullptr;
		if (!ct) {
			Log("car stored: actor %08X no current combat target record", actor->refID);
			return;
		}
		Actor* target = *(Actor**)ct;
		if (target && !LiveActorPointer(target, veh, pc)) {
			Log("car stored: actor %08X record target %p is no longer a live actor", actor->refID, target);
			return;
		}
		const float* locA = (const float*)(ct + 0x08);
		const float* locB = (const float*)(ct + 0x18);
		float gap = -1;
		if (target) {
			float dx = locA[0] - target->position.x, dy = locA[1] - target->position.y;
			gap = sqrtf(dx * dx + dy * dy);
		}
		Log("car stored: actor %08X record target %08X locA %.0f/%.0f/%.0f locB %.0f/%.0f/%.0f live %.0f/%.0f/%.0f gap %.0f los %u/%u",
			actor->refID, target ? target->refID : 0, locA[0], locA[1], locA[2], locB[0], locB[1], locB[2],
			target ? target->position.x : 0, target ? target->position.y : 0, target ? target->position.z : 0,
			gap, ct[0x64], ct[0x65]);
	}

	static void ReconcileCombatProxy(Actor* veh)
	{
		constexpr UInt32 kMaxDiagnosticActors = 16;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool diagnoseCar = veh == ResolveSurrogate();
		if (diagnoseCar && veh->baseProcess && pc && pc->baseProcess)
			Log("car light: proxy %08X light %.1f player %.1f radius %.1f", veh->refID,
				veh->baseProcess->GetLightAmount(), pc->baseProcess->GetLightAmount(),
				veh->baseProcess->cachedValues ? veh->baseProcess->cachedValues->height : 0.0f);
		UInt32 diagnosticRows = 0;
		UInt32 actorIDs[256];
		UInt32 actorCount = 0;
		ProcessManager* pm = ProcessManager::Get();
		if (pm) {
			auto iter = pm->highActors.Head();
			do {
				Actor* actor = iter->data;
				if (actor && actorCount < 256) actorIDs[actorCount++] = actor->refID;
			} while (iter = iter->next);
		}

		UInt32 inRange = 0, listed = 0, queued = 0;
		UInt32 onPlayer = 0, onCompanion = 0, onProxy = 0;
		for (UInt32 i = 0; i < actorCount; i++) {
			Actor* actor = ResolveActor(actorIDs[i]);
			veh = ResolveCombatActor();
			if (!veh || !ValidCombatProxyActor(actor, veh, pc)) continue;
			float dx = actor->position.x - veh->position.x;
			float dy = actor->position.y - veh->position.y;
			float dz = actor->position.z - veh->position.z;
			if (dx * dx + dy * dy + dz * dz > 7840000.0f) continue;
			inRange++;

			CombatActors* group = ActorCombatGroup(actor);
			Actor* target = actor->GetCombatTarget();
			if (diagnoseCar && diagnosticRows++ < kMaxDiagnosticActors) {
				CombatController* controller = actor->GetCombatController();
				DetectionData* detection = actor->baseProcess->GetDetectionData(veh, 0);
				CombatProcedure* first = controller ? controller->combatProcedure1 : nullptr;
				CombatProcedure* second = controller ? controller->combatProcedure2 : nullptr;
				Log("car target: actor %08X target %08X proxy %08X group car/player %u/%u combat %u distance %.0f actorZ/targetZ %.0f/%.0f controls %02X moved %.0f",
					actorIDs[i], target ? target->refID : 0, veh->refID, CombatGroupHasTarget(group, veh),
					CombatGroupHasTarget(group, pc),
					actor->isInCombat, sqrtf(dx * dx + dy * dy + dz * dz), actor->position.z,
					veh->position.z, pc ? pc->pcControlFlags : 0, AttackerDisplacement(actor));
				LogStoredTarget(actor, controller, veh, pc);
				DetectionData* ofPlayer = pc ? actor->baseProcess->GetDetectionData(pc, 0) : nullptr;
				Log("car decision: actor %08X proxy %08X detection %u value %d fov-los %u raw-los %u player-value %d player-los %u procedures %d/%d weapon %08X errors [%.96s]/[%.96s]",
					actorIDs[i], veh->refID, detection != nullptr, detection ? detection->detectionValue : 0,
					detection ? detection->inLOS : 0, detection ? detection->forceResetCombatLOSBuffer : 0,
					ofPlayer ? ofPlayer->detectionValue : -999, ofPlayer ? ofPlayer->inLOS : 0,
					first ? (int)first->GetType() : -1, second ? (int)second->GetType() : -1,
					controller && controller->weapon ? controller->weapon->refID : 0,
					first && first->errorText ? first->errorText : "",
					second && second->errorText ? second->errorText : "");
			}
			bool onOccupant = IsRideOccupant(target, pc);
			if (target == veh) onProxy++;
			else if (target == (Actor*)pc) onPlayer++;
			else if (onOccupant) onCompanion++;
			//a fight with someone else stays theirs
			if (!onOccupant) {
				if (GroupHoldsOccupant(group, pc) && ListCarForRiders(actorIDs[i], pc)) listed++;
				continue;
			}
			QueueCombatProxy(actorIDs[i], kCombatProxy_Reconcile);
			queued++;
		}
		Log("combat proxy: scan actors %u range %u listed %u queued %u dropped %u targets player/companion/proxy %u/%u/%u",
			actorCount, inRange, listed, queued, s_combatProxyDropped, onPlayer, onCompanion, onProxy);
	}

	static void ProcessCombatProxyQueue()
	{
		UInt32 watched[64];
		UInt32 watchedCount = CombatTargetWatch::TakePlayerAttackers(watched, 64);
		for (UInt32 i = 0; i < watchedCount; i++) QueueCombatProxy(watched[i], kCombatProxy_Watch);
		CombatProxyEntry pending[64];
		UInt32 count = s_combatProxyCount;
		if (count) memcpy(pending, s_combatProxyQueue, count * sizeof(CombatProxyEntry));
		s_combatProxyCount = 0;
		UInt32 dropped = s_combatProxyDropped;
		s_combatProxyDropped = 0;
		for (UInt32 i = 0; i < count; i++)
			RedirectCombatProxy(pending[i].refID, pending[i].reasons);
		if (dropped) Log("combat proxy: queue dropped %u actors", dropped);
	}

	void UpdateCombatProxy(Actor* veh, float dt)
	{
		bool scan = false;
		if (s_combatProxyFirstScan) {
			s_combatProxyFirstScan = false;
			s_combatProxyTimer = 0;
			scan = true;
		} else if (s_engineOn || s_cfg.livingMount) {
			s_combatProxyTimer += dt;
			if (s_combatProxyTimer >= 3.0f) {
				s_combatProxyTimer = 0;
				scan = true;
			}
		}
		if (scan) ReconcileCombatProxy(veh);
		ProcessCombatProxyQueue();
	}

	void ReleaseCombatProxy(Actor* veh, PlayerCharacter* pc)
	{
		s_combatProxyReleasing = true;
		s_combatProxyCount = 0;
		s_combatProxyDropped = 0;

		UInt32 actorIDs[256];
		UInt32 actorCount = 0;
		ProcessManager* pm = ProcessManager::Get();
		if (pm) {
			auto iter = pm->highActors.Head();
			do {
				Actor* actor = iter->data;
				if (actor && actorCount < 256) actorIDs[actorCount++] = actor->refID;
			} while (iter = iter->next);
		}

		UInt32 restored = 0, cleared = 0;
		for (UInt32 i = 0; i < actorCount; i++) {
			Actor* actor = ResolveActor(actorIDs[i]);
			veh = ResolveCombatActor();
			if (!ValidCombatProxyActor(actor, veh, pc)) continue;
			CombatActors* group = ActorCombatGroup(actor);
			if (!CombatGroupHasTarget(group, veh)) continue;
			Actor* target = actor->GetCombatTarget();
			bool restorePlayer = target == veh || ShouldAttackPlayer(actor, pc);

			actor = ResolveActor(actorIDs[i]);
			veh = ResolveCombatActor();
			if (!ValidCombatProxyActor(actor, veh, pc)
				|| !CombatGroupHasTarget(ActorCombatGroup(actor), veh)) continue;
			if (!restorePlayer) {
				CombatGroupRemoveTarget(ActorCombatGroup(actor), veh);
				cleared++;
				continue;
			}
			actor->ForceAttackActor(pc, nullptr, 0, 0, 0, 0, 1, 0);
			actor = ResolveActor(actorIDs[i]);
			veh = ResolveCombatActor();
			if (!ValidCombatProxyActor(actor, veh, pc)) continue;
			group = ActorCombatGroup(actor);
			if (!CombatGroupHasTarget(group, pc)) {
				if (CombatGroupHasTarget(group, veh)) CombatGroupRemoveTarget(group, veh);
				cleared++;
				continue;
			}
			CombatControllerSetTarget(actor->GetCombatController(), pc);
			actor = ResolveActor(actorIDs[i]);
			veh = ResolveCombatActor();
			if (!ValidCombatProxyActor(actor, veh, pc)) continue;
			group = ActorCombatGroup(actor);
			if (!CombatGroupHasTarget(group, pc)) {
				if (CombatGroupHasTarget(group, veh)) CombatGroupRemoveTarget(group, veh);
				cleared++;
				continue;
			}
			if (CombatGroupHasTarget(group, veh)) CombatGroupRemoveTarget(group, veh);
			restored++;
		}
		Log("combat proxy: exit restored %u groups, cleared %u", restored, cleared);
		s_combatProxyTimer = 0;
		s_combatProxyFirstScan = false;
		s_combatProxyReleasing = false;
	}

	static UInt32 s_hullDmgHits = 0;
	static UInt32 s_hullMeleeHits = 0;

	static float MeleeAttackDamage(Actor* attacker, TESObjectWEAP** outWeapon)
	{
		if (outWeapon) *outWeapon = nullptr;
		if (!attacker || !attacker->baseProcess) return 0;
		ContChangesEntry* entry = attacker->baseProcess->GetWeaponInfo();
		if (entry && entry->type && entry->type->typeID == kFormType_TESObjectWEAP) {
			TESObjectWEAP* weapon = (TESObjectWEAP*)entry->type;
			if (weapon->eWeaponType > TESObjectWEAP::kWeapType_TwoHandMelee) return 0;
			if (outWeapon) *outWeapon = weapon;
			//0x4BDF00 is the entry damage primitive called at 0x9B532B
			float damage = ((float(__thiscall*)(ContChangesEntry*, ActorValueOwner*,
				float, UInt8))0x4BDF00)(entry, &attacker->avOwner, 1.0f, 0);
			return std::isfinite(damage) && damage > 0 ? damage : 0;
		}
		float health = 0, fatigue = 0;
		//0x646310 is the hit-data path's targetless unarmed damage primitive
		((void(__cdecl*)(ActorValueOwner*, UInt8, float*, float*))0x646310)(
			&attacker->avOwner, 0, &health, &fatigue);
		return std::isfinite(health) && health > 0 ? health : 0;
	}

	static bool OwnRideHull(TESObjectREFR* hitRef, Actor* attacker)
	{
		return attacker == (Actor*)PlayerCharacter::GetSingleton()
			&& s_playerSession.driving && s_playerSession.vehRefID == hitRef->refID;
	}

	static float DamageHullForAttack(TESObjectREFR* hitRef, Actor* attacker, float rawDamage, UInt32 weaponID, const char* kind)
	{
		if (attacker) RideAssault::Queue(hitRef->refID, attacker->refID);
		Config* profile = ProfileForForm(OneBody::ProfileFormForHull(hitRef->refID));
		bool detonate = profile && profile->detonatesOnShot;
		if (!s_cfgGlobal.combatDamage && !detonate) return 0;
		float before = OneBody::Health(hitRef->refID);
		float damage = VehicleDamageFx::ProjectileDamage(before, rawDamage,
			s_cfgGlobal.combatDamageMult, detonate);
		if (damage <= 0) return 0;
		float after = OneBody::Damage(hitRef->refID, damage);
		Traffic::NoteAttacked(hitRef->refID);
		s_hullMeleeHits++;
		if (s_hullMeleeHits <= 40 || (s_hullMeleeHits % 25) == 0)
			Log("combat %s: hull %08X hit %u src %08X weap %08X raw %.1f dmg %.1f hp %.1f -> %.1f",
				kind, hitRef->refID, s_hullMeleeHits, attacker ? attacker->refID : 0,
				weaponID, rawDamage, damage, before, after);
		return damage;
	}

	float CombatHullMeleeDamage(TESObjectREFR* hitRef, Actor* attacker, float* partDamage)
	{
		if (partDamage) *partDamage = 0;
		if (!hitRef || !attacker || !OneBody::IsHull(hitRef->refID)) return 0;
		if (OwnRideHull(hitRef, attacker)) return 0;
		TESObjectWEAP* weapon = nullptr;
		float rawDamage = MeleeAttackDamage(attacker, &weapon);
		if (partDamage) *partDamage = rawDamage;
		return DamageHullForAttack(hitRef, attacker, rawDamage, weapon ? weapon->refID : 0, "melee");
	}

	float CombatHullHitDamage(TESObjectREFR* hitRef, Actor* attacker, float rawDamage)
	{
		if (!hitRef || !OneBody::IsHull(hitRef->refID) || OwnRideHull(hitRef, attacker)) return 0;
		if (!std::isfinite(rawDamage) || rawDamage <= 0) return 0;
		return DamageHullForAttack(hitRef, attacker, rawDamage, 0, "cab hit");
	}

	//projectile hits wear down hull health, the driver's own drive-by shots stay free
	bool CombatHullShotDamage(TESObjectREFR* hitRef, Projectile* proj)
	{
		if (!hitRef || !proj) return false;
		if (!OneBody::IsHull(hitRef->refID)) return false;
		if (proj->sourceRef == (TESObjectREFR*)PlayerCharacter::GetSingleton()
			&& s_playerSession.driving && s_playerSession.vehRefID == hitRef->refID)
			return false;
		Config* profile = ProfileForForm(OneBody::ProfileFormForHull(hitRef->refID));
		bool detonate = profile && profile->detonatesOnShot;
		if (!s_cfgGlobal.combatDamage && !detonate) return false;
		float before = OneBody::Health(hitRef->refID);
		float dmg = VehicleDamageFx::ProjectileDamage(before, proj->hitDamage,
			s_cfgGlobal.combatDamageMult, detonate);
		//an ai gunner's round against the player's own hull is scaled so the fight stays survivable
		if (s_playerSession.driving && hitRef->refID == s_playerSession.vehRefID && AiGunnery::AiShot(proj->refID))
			dmg *= s_cfgGlobal.aiGunneryDamage;
		if (dmg <= 0) return false;
		float after = OneBody::Damage(hitRef->refID, dmg);
		Traffic::NoteAttacked(hitRef->refID);
		s_hullDmgHits++;
		//sourceRef may be a deleted actor by impact time, pointer compares only
		if (s_hullDmgHits <= 40 || (s_hullDmgHits % 25) == 0)
			Log("combat dmg: hull %08X hit %u src %s weap %08X dmg %.1f hp %.1f -> %.1f",
				hitRef->refID, s_hullDmgHits,
				!proj->sourceRef ? "none"
					: proj->sourceRef == (TESObjectREFR*)PlayerCharacter::GetSingleton()
					? "pc"
					: "npc",
				proj->sourceWeap ? proj->sourceWeap->refID : 0, dmg, before, after);
		return true;
	}

	static UInt32 s_hullFlameHits = 0;

	bool CombatHullFlameDamage(TESObjectREFR* hitRef, Projectile* proj)
	{
		if (!hitRef || !proj || !OneBody::IsHull(hitRef->refID)) return false;
		if (proj->sourceRef == (TESObjectREFR*)PlayerCharacter::GetSingleton()
			&& s_playerSession.driving && s_playerSession.vehRefID == hitRef->refID)
			return false;
		Config* profile = ProfileForForm(OneBody::ProfileFormForHull(hitRef->refID));
		bool detonate = profile && profile->detonatesOnShot;
		if (!s_cfgGlobal.combatDamage && !detonate) return false;
		float before = OneBody::Health(hitRef->refID);
		float weaponDamage = proj->sourceWeap
			? (float)proj->sourceWeap->attackDmg.damage
			: 0;
		float dmg = VehicleDamageFx::FlamePulseDamage(before, proj->hitDamage,
			weaponDamage, s_cfgGlobal.combatDamageMult, detonate);
		if (dmg <= 0) return false;
		float after = OneBody::Damage(hitRef->refID, dmg);
		s_hullFlameHits++;
		if (s_hullFlameHits <= 40 || (s_hullFlameHits % 25) == 0)
			Log("combat flame: hull %08X pulse %u src %s weap %08X dmg %.1f hp %.1f -> %.1f",
				hitRef->refID, s_hullFlameHits,
				!proj->sourceRef ? "none"
					: proj->sourceRef == (TESObjectREFR*)PlayerCharacter::GetSingleton()
					? "pc"
					: "npc",
				proj->sourceWeap ? proj->sourceWeap->refID : 0, dmg, before, after);
		return true;
	}

	namespace Surrogate = CombatSurrogatePolicy;
	using Surrogate::Candidate;
	using Surrogate::Identity;
	using Surrogate::Phase;
	using Surrogate::Resolution;

	struct SurrogateState {
		UInt32 candidate = 0;
		UInt32 failures = 0;
		float backoff = 0;
		float retargetTimer = 0;
		float scanTimer = 0;
		float seatWait = 0;
		bool spawnFailed = false;
	};
	static SurrogateState s_surrogate;
	static SurrogateState s_aiSurrogate[kMaxAiSessions];
	static Surrogate::Ledger s_surrogateLedger;
	//hull id and surrogate pointer of each active ledger entry, read by ai task threads
	static std::atomic<UInt64> s_activeSurrogates[Surrogate::kCapacity];
	static std::atomic<UInt32> s_traceRewrites{0};
	static UInt32 s_surrogateBase = 0;
	static bool s_surrogateBaseChecked = false;
	static bool s_surrogateUpdating = false;
	static bool s_surrogateResetting = false;
	static float s_surrogateAuditTimer = 0;
	static UInt32 s_surrogateAuditCounts[5] = {};
	struct SavedSurrogate {
		UInt32 id = 0;
		UInt32 base = 0;
	};
	//only load allocates this backlog; unresolved saved refs must survive another save
	static std::vector<SavedSurrogate> s_savedSurrogates;
	static constexpr UInt32 kEnemySnapshotCapacity = 256;
	static constexpr UInt32 kCombatTargetLocalID = 0x000B47;
	static constexpr UInt32 kLegacyCombatTargetSelector = 0x0015AD16;
	static constexpr float kCombatRangeSquared = 7840000.0f;
	struct SurrogateUpdateScope {
		bool previous = s_surrogateUpdating;
		SurrogateUpdateScope() { s_surrogateUpdating = true; }
		~SurrogateUpdateScope() { s_surrogateUpdating = previous; }
	};

	static bool CandidateCurrent(const Candidate& entry, UInt32 serial, UInt32 world)
	{
		return world == SpawnedActorWorld() && entry.serial == serial && entry.phase != Phase::Empty;
	}
	static CallDetour s_cocTravelDetour;
	static UInt32 s_originalCocTravel = 0;
	static bool s_cocTravelPreparing = false;

	static Identity ReferenceIdentity(TESObjectREFR* ref)
	{
		return {ref ? ref->refID : 0, (uintptr_t)ref,
			ref && ref->baseForm ? ref->baseForm->refID : 0, SpawnedActorWorld()};
	}

	static TESObjectREFR* ResolveIdentity(const Identity& identity, bool actorOnly = true)
	{
		if (!identity.id || !identity.pointer || identity.world != SpawnedActorWorld()) return nullptr;
		TESForm* form = LookupForm(identity.id);
		if ((uintptr_t)form != identity.pointer) return nullptr;
		if (!form->IsActor() && (actorOnly || form->typeID != kFormType_TESObjectREFR)) return nullptr;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		return ref->baseForm && ref->baseForm->refID == identity.base ? ref : nullptr;
	}

	static UInt32 CombatTargetBase()
	{
		if (s_surrogateBaseChecked) return s_surrogateBase;
		const UInt32 id = SharedVehicleForm(kCombatTargetLocalID);
		if (!id) return 0;
		s_surrogateBaseChecked = true;
		TESForm* base = LookupForm(id);
		if (base && base->typeID == kFormType_TESCreature) s_surrogateBase = base->refID;
		Log("combat target: internal base %08X world %u", s_surrogateBase, SpawnedActorWorld());
		return s_surrogateBase;
	}

	static const char* PhaseName(Phase phase)
	{
		switch (phase) {
			case Phase::Empty: return "empty";
			case Phase::Spawning: return "spawning";
			case Phase::PendingRegistration: return "pending-registration";
			case Phase::PendingController: return "pending-controller";
			case Phase::Active: return "active";
			case Phase::Quarantine: return "quarantine";
			case Phase::Retiring: return "retiring";
		}
		return "invalid";
	}

	static void ChangePhase(Candidate& entry, Phase phase, const char* reason)
	{
		if (entry.phase == phase) return;
		Log("combat target: owner %u hull %08X ref %08X ptr %p base %08X world %u serial %u %s -> %s (%s)",
			entry.owner, entry.hull.id, entry.actor.id, (void*)entry.actor.pointer, entry.actor.base,
			entry.actor.world, entry.serial, PhaseName(entry.phase), PhaseName(phase), reason);
		entry.phase = phase;
		entry.phaseAge = 0;
		UInt32 slot = (UInt32)(&entry - s_surrogateLedger.entries);
		if (slot < Surrogate::kCapacity)
			s_activeSurrogates[slot].store(phase == Phase::Active
					? ((UInt64)entry.actor.pointer << 32) | entry.hull.id
					: 0,
				std::memory_order_release);
	}

	static void ClearActiveSurrogates()
	{
		for (auto& slot : s_activeSurrogates) slot.store(0, std::memory_order_release);
	}

	static Actor* ObserveCandidate(Candidate& entry, bool fromHighList = false)
	{
		TESForm* form = entry.actor.world == SpawnedActorWorld() ? LookupForm(entry.actor.id) : nullptr;
		bool actor = form && form->IsActor();
		Identity current = {entry.actor.id, (uintptr_t)form, 0, SpawnedActorWorld()};
		if (actor) current.base = ((Actor*)form)->baseForm ? ((Actor*)form)->baseForm->refID : 0;
		Resolution reason = Surrogate::Compare(entry.actor, current, actor);
		if (reason != entry.rejection) {
			const char* names[] = {"exact", "empty", "world-changed", "lookup-null", "pointer-changed", "not-actor", "base-changed"};
			Actor* now = actor ? (Actor*)form : nullptr;
			Log("combat target: resolve %s owner %u hull %08X ref %08X stored %p current %p base %08X/%08X cell %08X phase %s",
				names[(UInt32)reason], entry.owner, entry.hull.id, entry.actor.id,
				(void*)entry.actor.pointer, form, entry.actor.base, current.base,
				now && now->parentCell ? now->parentCell->refID : 0, PhaseName(entry.phase));
			entry.rejection = reason;
		}
		if (reason == Resolution::Exact) return (Actor*)form;
		if (fromHighList && entry.actor.world == SpawnedActorWorld()) {
			ProcessManager* pm = ProcessManager::Get();
			if (pm)
				for (auto node = pm->highActors.Head(); node; node = node->next) {
					Actor* live = node->data;
					if ((uintptr_t)live != entry.actor.pointer || !live) continue;
					if (Surrogate::Compare(entry.actor, ReferenceIdentity(live), true) == Resolution::Exact)
						return live;
				}
		}
		return nullptr;
	}

	static bool CandidatePhysicsReady(const Candidate& entry, Actor* actor)
	{
		if (!actor || !actor->parentCell || actor->GetDead() || actor->GetDisabled() || actor->IsDeleted()
			|| actor->lifeState != Actor::kLifeState_Restrained) return false;
		NiNode* root = actor->GetRefNiNode();
		auto cc = (bhkCharacterController*)GetCharCtrl(actor);
		bhkWorldObject* shell = cc ? cc->chrPhantom : nullptr;
		auto hk = shell ? (hkpWorldObject*)shell->refObject : nullptr;
		return root && (uintptr_t)root == entry.root
			&& cc && (uintptr_t)cc == entry.controller && (uintptr_t)shell == entry.phantom
			&& hk && (uintptr_t)hk == entry.worldObject && hk->pWorld
			&& (uintptr_t)hk->pWorld == entry.physicsWorld && entry.collisionUpdated
			&& (hk->filterFlags & hkpWorldObject::kFilterFlag_NoCollision);
	}

	static Actor* ResolveSurrogateOf(const SurrogateState& state)
	{
		Candidate* entry = s_surrogateLedger.Find(state.candidate);
		if (!entry || entry->phase != Phase::Active || s_surrogateResetting) return nullptr;
		if (!ResolveIdentity(entry->hull, false) || !ResolveIdentity(entry->driver)) return nullptr;
		Actor* actor = (Actor*)ResolveIdentity(entry->actor);
		return CandidatePhysicsReady(*entry, actor) ? actor : nullptr;
	}

	Actor* ResolveSurrogate() { return ResolveSurrogateOf(s_surrogate); }

	static bool IsAnySurrogateActor(Actor* actor)
	{
		if (!actor) return false;
		for (const auto& entry : s_surrogateLedger.entries)
			if (entry.phase != Phase::Empty && entry.actor.pointer == (uintptr_t)actor
				&& ResolveIdentity(entry.actor) == actor) return true;
		return false;
	}

	bool IsCombatSurrogate(UInt32 refID)
	{
		if ((refID >> 24) != 0xFF) return false;
		Actor* actor = ResolveActor(refID);
		if (!actor) return false;
		return (s_surrogateBase && actor->baseForm && actor->baseForm->refID == s_surrogateBase)
			|| IsAnySurrogateActor(actor);
	}

	UInt32 CombatSurrogateHull(UInt32 refID)
	{
		Actor* actor = (refID >> 24) == 0xFF ? ResolveActor(refID) : nullptr;
		if (!actor) return 0;
		for (const auto& entry : s_surrogateLedger.entries)
			if (entry.phase != Phase::Empty && entry.actor.pointer == (uintptr_t)actor
				&& ResolveIdentity(entry.actor) == actor) return entry.hull.id;
		return 0;
	}

	UInt32 ActiveSurrogateHull(const TESObjectREFR* actor)
	{
		if (!actor) return 0;
		for (auto& slot : s_activeSurrogates) {
			UInt64 published = slot.load(std::memory_order_acquire);
			if (published && (UInt32)(published >> 32) == (UInt32)actor) return (UInt32)published;
		}
		return 0;
	}

	static void RestoreSurrogateTargets(Candidate& entry)
	{
		if (!entry.published) return;
		if (!ObserveCandidate(entry, true)) return;
		entry.published = false;
		UInt32 serial = entry.serial, world = SpawnedActorWorld();
		Identity source = entry.actor, driver = entry.driver;
		std::vector<Identity> enemies;
		ProcessManager* pm = ProcessManager::Get();
		if (pm)
			for (auto node = pm->highActors.Head(); node; node = node->next) {
				Actor* actor = node->data;
				if (actor) enemies.push_back(ReferenceIdentity(actor));
			}
		UInt32 restored = 0;
		for (UInt32 i = 0; i < enemies.size(); i++) {
			Actor* actor = (Actor*)ResolveIdentity(enemies[i]);
			Actor* target = ObserveCandidate(entry, true);
			Actor* fallback = (Actor*)ResolveIdentity(driver);
			if (!actor || !target || actor == target || actor == fallback || IsCombatSurrogate(actor->refID)) continue;
			CombatActors* group = ActorCombatGroup(actor);
			if (actor->GetCombatTarget() != target && !CombatGroupHasTarget(group, target)) continue;
			if (fallback && fallback->parentCell && !fallback->GetDead() && !fallback->GetDisabled()) {
				actor->ForceAttackActor(fallback, nullptr, 0, 0, 0, 0, 1, 0);
				if (!CandidateCurrent(entry, serial, world)) return;
				actor = (Actor*)ResolveIdentity(enemies[i]);
				target = ObserveCandidate(entry, true);
				fallback = (Actor*)ResolveIdentity(driver);
				if (!actor || !target) continue;
				group = ActorCombatGroup(actor);
				if (fallback && CombatGroupHasTarget(group, fallback)) {
					CombatControllerSetTarget(actor->GetCombatController(), fallback);
					if (!CandidateCurrent(entry, serial, world)) return;
					actor = (Actor*)ResolveIdentity(enemies[i]);
					target = ObserveCandidate(entry, true);
					group = ActorCombatGroup(actor);
				}
			}
			if (actor && target && CombatGroupHasTarget(group, target)) CombatGroupRemoveTarget(group, target);
			if (!CandidateCurrent(entry, serial, world)) return;
			restored++;
		}
		if (restored) Log("combat target: handoff %08X -> %08X enemies %u", source.id, driver.id, restored);
	}

	static void RetireCandidate(Candidate& entry, const char* reason, bool fromHighList = false)
	{
		if (entry.phase == Phase::Empty || entry.phase == Phase::Spawning || entry.retirementInProgress) return;
		SurrogateUpdateScope scope;
		UInt32 serial = entry.serial, world = SpawnedActorWorld();
		entry.retirementInProgress = true;
		struct Guard {
			Candidate& entry;
			UInt32 serial, world;
			~Guard()
			{
				if (CandidateCurrent(entry, serial, world)) entry.retirementInProgress = false;
			}
		} guard{entry, serial, world};
		if (entry.phase != Phase::Retiring) ChangePhase(entry, Phase::Quarantine, reason);
		RestoreSurrogateTargets(entry);
		if (!CandidateCurrent(entry, serial, world)) return;
		Actor* actor = ObserveCandidate(entry, fromHighList);
		if (!actor) return;
		if (NiNode* root = actor->GetRefNiNode()) root->Hide();
		if (!entry.retirementQueued) {
			bool queued = SafeDeleteSpawnedRef(actor, Surrogate::kRetireDelay);
			if (!CandidateCurrent(entry, serial, world)) return;
			entry.retirementQueued = queued;
			if (!queued) {
				//a high-list identity can be live while the form table is unavailable; keep its ledger entry
				actor = ObserveCandidate(entry, true);
				if (actor) ((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(actor);
				if (!CandidateCurrent(entry, serial, world)) return;
			}
		}
		actor = ObserveCandidate(entry);
		if (entry.retirementQueued || (actor && actor->GetDisabled()))
			ChangePhase(entry, Phase::Retiring, reason);
	}

	void CombatSurrogateDeletionSubmitted(const Identity& identity)
	{
		for (auto& entry : s_surrogateLedger.entries)
			if (entry.phase == Phase::Retiring
				&& Surrogate::Compare(entry.actor, identity, true) == Resolution::Exact)
				entry.deletionSubmitted = true;
	}

	static bool RestrainCandidate(Candidate& entry)
	{
		UInt32 serial = entry.serial, world = SpawnedActorWorld();
		Actor* actor = ObserveCandidate(entry, true);
		if (!actor) return false;
		if (actor->lifeState == Actor::kLifeState_Restrained) return true;
		if (actor->lifeState != Actor::kLifeState_Alive
			&& actor->lifeState != Actor::kLifeState_Unconscious) return false;
		//the general vehicle helper retains its actor across stopcombat; pending targets need revalidation
		((void(__thiscall*)(Actor*, UInt32))kAddr_SetLifeState)(actor, Actor::kLifeState_Restrained);
		if (!CandidateCurrent(entry, serial, world)) return false;
		actor = ObserveCandidate(entry, true);
		if (!actor) return false;
		actor->StopCombat(nullptr);
		if (!CandidateCurrent(entry, serial, world)) return false;
		actor = ObserveCandidate(entry, true);
		if (!actor) return false;
		if (actor->baseProcess) actor->baseProcess->StopMoving(actor);
		return CandidateCurrent(entry, serial, world);
	}

	static bool PrepareCandidate(Candidate& entry, Actor* actor)
	{
		UInt32 serial = entry.serial, world = SpawnedActorWorld();
		if (!RestrainCandidate(entry)) return false;
		if (!CandidateCurrent(entry, serial, world)) return false;
		actor = (Actor*)ResolveIdentity(entry.actor);
		if (!actor) return false;
		NiNode* root = actor->GetRefNiNode();
		auto cc = (bhkCharacterController*)GetCharCtrl(actor);
		bhkWorldObject* shell = cc ? cc->chrPhantom : nullptr;
		auto hk = shell ? (hkpWorldObject*)shell->refObject : nullptr;
		bool changed = entry.root != (uintptr_t)root || entry.controller != (uintptr_t)cc
			|| entry.phantom != (uintptr_t)shell || entry.worldObject != (uintptr_t)hk
			|| entry.physicsWorld != (uintptr_t)(hk ? hk->pWorld : nullptr);
		if (changed) {
			entry.root = (uintptr_t)root;
			entry.controller = (uintptr_t)cc;
			entry.phantom = (uintptr_t)shell;
			entry.worldObject = (uintptr_t)hk;
			entry.physicsWorld = (uintptr_t)(hk ? hk->pWorld : nullptr);
			entry.collisionUpdated = false;
			Log("combat target: 3d %08X root %p cc %p shell %p hk %p world %p scale %.3f",
				entry.actor.id, root, cc, shell, hk, hk ? hk->pWorld : nullptr, actor->GetScale());
		}
		if (root) root->Hide();
		if (cc) {
			//0x9a8660 leads shots using proxy+0x10, not just controller+0x4f0
			cc->gravityMult = 0;
			ClearWalkerVelocity(actor);
			ResetFallTime(actor, (UInt8*)cc);
		}
		if (root && hk && hk->pWorld
			&& (!entry.collisionUpdated || !(hk->filterFlags & hkpWorldObject::kFilterFlag_NoCollision))) {
			//jip's existing node primitive includes every retained skeleton body and updates their filters
			root->ToggleCollision(hkpWorldObject::kFilterFlag_NoCollision);
			if (!CandidateCurrent(entry, serial, world)) return false;
			actor = (Actor*)ResolveIdentity(entry.actor);
			if (!actor || actor->GetRefNiNode() != root || GetCharCtrl(actor) != (UInt8*)cc
				|| cc->chrPhantom != shell || shell->refObject != hk
				|| (uintptr_t)hk->pWorld != entry.physicsWorld) return false;
			hk->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
			shell->UpdateCollisionFilter();
			if (!CandidateCurrent(entry, serial, world)) return false;
			entry.collisionUpdated = true;
		}
		actor = (Actor*)ResolveIdentity(entry.actor);
		return CandidatePhysicsReady(entry, actor);
	}

	constexpr UInt32 kSetCachedHeight = 0x885360;

	//authored bounds are the hull's true footprint whatever the cab, the render
	//bound sweeps in headlight cones and the rider and only stands in for hulls
	//without bounds (living mounts)
	float HullCombatRadius(TESObjectREFR* hull, bool authoredBounds)
	{
		float radius = 150.0f;
		bool authored = false;
		TESForm* base = hull->baseForm;
		if (authoredBounds && base && base->IsBoundObject()) {
			const auto& bounds = ((TESBoundObject*)base)->bounds;
			if (bounds[3] > bounds[0] && bounds[4] > bounds[1]) {
				float x = (std::max)(fabsf((float)bounds[0]), fabsf((float)bounds[3]));
				float y = (std::max)(fabsf((float)bounds[1]), fabsf((float)bounds[4]));
				radius = (std::max)(x, y) * hull->GetScale();
				authored = true;
			}
		}
		if (!authored) {
			NiNode* root = hull->GetRefNiNode();
			NiBound* bound = root ? root->m_kWorldBound : nullptr;
			if (bound && bound->radius > 1.0f) radius = bound->radius;
		}
		return radius * s_cfgGlobal.combatRadiusMult;
	}

	static Actor* MaintainSurrogate(SurrogateState& state, TESObjectREFR* hull, Actor* driver, UInt32 owner, float dt)
	{
		if (!hull || !driver || s_surrogateResetting || s_surrogateUpdating) return nullptr;
		SurrogateUpdateScope scope;
		UInt32 world = SpawnedActorWorld();
		Candidate* entry = s_surrogateLedger.Find(state.candidate);
		if (!entry) state.candidate = 0;
		Identity hullIdentity = ReferenceIdentity(hull), driverIdentity = ReferenceIdentity(driver);
		if (entry && (Surrogate::Compare(entry->hull, hullIdentity, true) != Resolution::Exact || Surrogate::Compare(entry->driver, driverIdentity, true) != Resolution::Exact)) {
			RetireCandidate(*entry, "owner changed");
			return nullptr;
		}
		if (!entry) {
			if (!Surrogate::MaySpawn(false, state.spawnFailed, s_surrogateResetting, state.backoff)) return nullptr;
			if (s_surrogateLedger.OwnsHull(hullIdentity)) return nullptr;
			UInt32 baseID = CombatTargetBase();
			if (!baseID || (s_cfgGlobal.combatTargetForm != kLegacyCombatTargetSelector && s_cfgGlobal.combatTargetForm != baseID)) {
				state.spawnFailed = true;
				Log("combat target: owner %u requires internal base %08X, configured %08X", owner, baseID, s_cfgGlobal.combatTargetForm);
				return nullptr;
			}
			TESForm* base = LookupForm(baseID);
			if (!base || base->typeID != kFormType_TESCreature) return nullptr;
			entry = s_surrogateLedger.Reserve(owner);
			if (!entry) {
				state.spawnFailed = true;
				Log("combat target: ownership capacity exhausted, creation stopped for this world");
				return nullptr;
			}
			state.candidate = entry->serial;
			entry->hull = hullIdentity;
			entry->driver = driverIdentity;
			UInt32 serial = entry->serial;
			TESObjectREFR* ref = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(
				hull, base, 1, 0, 0, 0);
			if (world != SpawnedActorWorld() || s_surrogateResetting) return nullptr;
			entry = s_surrogateLedger.Find(serial);
			if (!entry) return nullptr;
			if (!ref) {
				ChangePhase(*entry, Phase::Empty, "spawn failed");
				state.candidate = 0;
				state.backoff = Surrogate::kRetryDelay;
				state.spawnFailed = ++state.failures >= Surrogate::kMaxFailures;
				return nullptr;
			}
			entry->actor = {ref->refID, (uintptr_t)ref, baseID, world};
			ChangePhase(*entry, Phase::PendingRegistration, "created");
			if (!ref->IsActor() || !ref->baseForm || ref->baseForm->refID != baseID) {
				ChangePhase(*entry, Phase::Quarantine, "unexpected spawn type/base");
				state.spawnFailed = true;
				return nullptr;
			}
			Actor* actor = (Actor*)ref;
			for (auto& saved : s_savedSurrogates)
				if (saved.id == ref->refID) saved = SavedSurrogate();
			entry->baseHP = actor->avOwner.GetActorValue(kAVCode_Health);
			if (NiNode* root = actor->GetRefNiNode()) root->Hide();
			NiVector3 staging = actor->position;
			staging.z += Surrogate::kStagingHeight;
			TeleportActor(actor, staging);
			if (!CandidateCurrent(*entry, serial, world)) return nullptr;
			RestrainCandidate(*entry);
			if (!CandidateCurrent(*entry, serial, world)) return nullptr;
		}
		UInt32 serial = entry->serial;
		if (entry->phase == Phase::Quarantine || entry->phase == Phase::Retiring) return nullptr;
		Actor* actor = ObserveCandidate(*entry);
		if (!actor) {
			if (entry->phase == Phase::Active || entry->phaseAge >= Surrogate::kPendingTimeout)
				RetireCandidate(*entry, "identity unavailable");
			return nullptr;
		}
		if (actor->GetDead() || actor->GetDisabled() || actor->IsDeleted() || !actor->parentCell) {
			RetireCandidate(*entry, "actor no longer live");
			return nullptr;
		}
		bool wasActive = entry->phase == Phase::Active;
		if (wasActive && !CandidatePhysicsReady(*entry, actor)) {
			RetireCandidate(*entry, "active controller/3d changed");
			return nullptr;
		}
		if (!wasActive) ChangePhase(*entry, Phase::PendingController, "registered");
		bool physicsReady = PrepareCandidate(*entry, actor);
		if (!CandidateCurrent(*entry, serial, world) || entry->phase == Phase::Quarantine
			|| entry->phase == Phase::Retiring) return nullptr;
		actor = (Actor*)ResolveIdentity(entry->actor);
		hull = ResolveIdentity(entry->hull, false);
		if (!actor || !hull) return nullptr;
		NiVector3 glue = hull->position;
		glue.z += physicsReady ? s_cfgGlobal.combatTargetZ : Surrogate::kStagingHeight;
		if (!std::isfinite(glue.z)) {
			RetireCandidate(*entry, "invalid target height");
			return nullptr;
		}
		TeleportActor(actor, glue);
		if (!CandidateCurrent(*entry, serial, world) || entry->phase == Phase::Quarantine
			|| entry->phase == Phase::Retiring) return nullptr;
		actor = (Actor*)ResolveIdentity(entry->actor);
		hull = ResolveIdentity(entry->hull, false);
		if (!actor || !hull) return nullptr;
		bool radiusReady = false;
		if (actor->baseProcess && actor->baseProcess->cachedValues) {
			float radius = HullCombatRadius(hull, !owner);
			if (!std::isfinite(radius) || radius <= 0) {
				RetireCandidate(*entry, "invalid combat radius");
				return nullptr;
			}
			//0x9A6770 reaches this cache through 0x8BE420; the setter marks 0x8000 valid
			ThisCall<void>(kSetCachedHeight, actor->baseProcess, radius);
			auto cache = actor->baseProcess->cachedValues;
			radiusReady = cache && cache->height == radius
				&& (cache->flags & BaseProcess::CachedValues::kCached_Height);
		}
		entry->cell = actor->parentCell ? actor->parentCell->refID : 0;
		float dx = actor->position.x - glue.x, dy = actor->position.y - glue.y, dz = actor->position.z - glue.z;
		Surrogate::Readiness ready = {true, !actor->GetDead() && !actor->GetDisabled() && !actor->IsDeleted() && actor->parentCell,
			entry->root != 0, actor->GetRefNiNode() && (actor->GetRefNiNode()->m_flags & 1) != 0,
			entry->controller != 0, entry->physicsWorld != 0,
			physicsReady && CandidatePhysicsReady(*entry, actor), actor->lifeState == Actor::kLifeState_Restrained,
			physicsReady && dx * dx + dy * dy + dz * dz < 1.0f, radiusReady};
		if (!Surrogate::Ready(ready)) {
			if (entry->phaseAge >= Surrogate::kPendingTimeout) RetireCandidate(*entry, "initialization timeout");
			return nullptr;
		}
		ChangePhase(*entry, Phase::Active, "ready");
		state.failures = 0;
		entry->healTimer += dt;
		if (entry->healTimer >= 0.5f) {
			entry->healTimer = 0;
			float hp = actor->avOwner.GetActorValue(kAVCode_Health);
			float lost = entry->baseHP - hp;
			if (lost > 0.5f) {
				UInt32 hullID = entry->hull.id;
				if (OneBody::IsHull(hullID)) OneBody::Damage(hullID, lost);
				if (!CandidateCurrent(*entry, serial, world) || entry->phase != Phase::Active) return nullptr;
				actor = (Actor*)ResolveIdentity(entry->actor);
				if (!actor) return nullptr;
				((void(__thiscall*)(Actor*, UInt32, float, Actor*))0x881130)(actor, kAVCode_Health, lost, actor);
				if (!CandidateCurrent(*entry, serial, world) || entry->phase != Phase::Active) return nullptr;
				hull = ResolveIdentity(entry->hull, false);
				if (hull && VehicleImpact::Enabled()) {
					VehicleImpact::Contact knock;
					knock.refID = hullID;
					knock.baseFormID = entry->hull.base;
					knock.inwardSpeed = (std::min)(420.0f, 120.0f + lost * 8.0f);
					knock.x = hull->position.x;
					knock.y = hull->position.y;
					knock.z = hull->position.z + 40.0f;
					VehicleImpact::SubmitContact(knock);
				}
				Log("combat target: forwarded %.1f ref %08X hull %08X", lost, entry->actor.id, hullID);
			}
		}
		return ResolveSurrogateOf(state);
	}

	static bool s_riderReachApplied = false;
	static UInt32 s_riderReachLogged = 0;
	static UInt32 s_aiReachRider[kMaxAiSessions] = {};

	//a visible rider stays its attackers' target. 0x9A64D0 subtracts both actors' cached
	//heights from the centre distance before any reach test, so the rider borrows a
	//vehicle-sized height while mounted and melee connects at the hull edge
	static bool LendReach(Actor* rider, float radius)
	{
		auto* cache = rider && rider->baseProcess ? rider->baseProcess->cachedValues : nullptr;
		if (!cache || !std::isfinite(radius) || radius <= 0) return false;
		if (!(cache->flags & BaseProcess::CachedValues::kCached_Height) || cache->height != radius)
			ThisCall<void>(kSetCachedHeight, rider->baseProcess, radius);
		return true;
	}

	//clearing the valid bit hands the height back to the engine's own computation
	static void ReturnReach(Actor* rider)
	{
		if (rider && rider->baseProcess && rider->baseProcess->cachedValues)
			rider->baseProcess->cachedValues->flags &= ~BaseProcess::CachedValues::kCached_Height;
	}

	static void ApplyPlayerReach(float radius)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		auto* riderCache = pc && pc->baseProcess ? pc->baseProcess->cachedValues : nullptr;
		if (!riderCache || !std::isfinite(radius) || radius <= 0) return;
		if ((!s_riderReachApplied || riderCache->height != radius) && s_riderReachLogged++ < 8)
			Log("combat reach: rider height %.1f (cached %u) -> %.1f", riderCache->height,
				(riderCache->flags & BaseProcess::CachedValues::kCached_Height) ? 1u : 0u, radius);
		s_riderReachApplied = LendReach(pc, radius);
	}

	static void ReleaseExposedRiderReach()
	{
		if (!s_riderReachApplied) return;
		s_riderReachApplied = false;
		ReturnReach(PlayerCharacter::GetSingleton());
		Log("combat reach: rider height released");
	}

	static void ReturnAiReach(UInt32 bank)
	{
		UInt32 id = s_aiReachRider[bank];
		s_aiReachRider[bank] = 0;
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (form && form->IsActor() && !((Actor*)form)->IsDeleted()) ReturnReach((Actor*)form);
	}

	//paired into the vehicle's seat as an exposed rider or a sealed driver, a horse pair is a saddle
	static bool SeatedIn(Actor* rider, TESObjectREFR* vehicle)
	{
		return rider && vehicle && !MountProxyPair::HorseForRider(rider->refID)
			&& MountProxyPair::VehicleForRider(rider->refID) == vehicle->refID;
	}

	static float s_detectionMirrorTimer = 0;
	static unsigned s_detectionMirrored = 0;

	//the surrogate never moves or shows a model, so attackers only ever see it up close
	//while they hear the occupant across the field. each attacker's knowledge of the
	//surrogate is raised to whatever it knows about the occupant, placed on the hull
	static void MirrorOccupantDetection(Actor* surrogate, PlayerCharacter* pc, float dt)
	{
		s_detectionMirrorTimer -= dt;
		if (s_detectionMirrorTimer > 0) return;
		s_detectionMirrorTimer = 0.5f;
		ProcessManager* pm = ProcessManager::Get();
		if (!pm || !surrogate || !pc) return;
		unsigned raised = 0;
		for (auto node = pm->highActors.Head(); node; node = node->next) {
			Actor* actor = node->data;
			if (!ValidCombatProxyActor(actor, surrogate, pc)) continue;
			float dx = actor->position.x - surrogate->position.x;
			float dy = actor->position.y - surrogate->position.y;
			if (dx * dx + dy * dy > kCombatRangeSquared) continue;
			DetectionData* ofOccupant = actor->baseProcess->GetDetectionData(pc, 0);
			DetectionData* ofSurrogate = actor->baseProcess->GetDetectionData(surrogate, 0);
			if (!ofOccupant || !ofSurrogate || ofOccupant->detectionValue <= ofSurrogate->detectionValue) continue;
			ofSurrogate->detectionValue = ofOccupant->detectionValue;
			ofSurrogate->detectionLevel = ofOccupant->detectionLevel;
			ofSurrogate->detectedLocation = surrogate->position;
			ofSurrogate->fTimeStamp = ofOccupant->fTimeStamp;
			ofSurrogate->inLOS = ofOccupant->inLOS;
			ofSurrogate->byte1F = ofOccupant->byte1F;
			raised++;
		}
		s_detectionMirrored += raised;
		if (raised && (s_detectionMirrored <= 40 || (s_detectionMirrored % 200) < raised))
			Log("combat detection: %u attackers raised to the occupant's level (total %u)", raised, s_detectionMirrored);
	}

	static float s_riderEventTimer = 0;
	static unsigned s_riderEventsPosted = 0;

	//a walking actor posts movement detection events that give every attacker a fresh
	//location to move on. a mounted rider is placed each frame and posts none, so
	//attackers holding the rider as target keep an old location and stand. the ride is
	//a sound source in its own right: loud under power, ordinary when coasting
	void PostRiderDetectionEvent(TESObjectREFR* hull, bool loud, float dt)
	{
		s_riderEventTimer -= dt;
		if (s_riderEventTimer > 0) return;
		s_riderEventTimer = 0.5f;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->baseProcess || !hull) return;
		pc->baseProcess->CreateDetectionEvent(pc, pc->position.x, pc->position.y, pc->position.z,
			loud ? 0 : 1, 0, hull);
		if (++s_riderEventsPosted <= 3 || (s_riderEventsPosted % 120) == 0)
			Log("combat noise: rider detection event %u at %.0f/%.0f/%.0f level %u", s_riderEventsPosted,
				pc->position.x, pc->position.y, pc->position.z, loud ? 0u : 1u);
	}

	static void ReleaseSurrogateRef(SurrogateState& state, const char* reason = "ride ended")
	{
		SurrogateUpdateScope scope;
		UInt32 serial = state.candidate;
		state = SurrogateState();
		if (Candidate* entry = s_surrogateLedger.Find(serial)) {
			entry->owner = Surrogate::kNoOwner;
			RetireCandidate(*entry, reason, true);
		}
	}

	void UpdateCombatSurrogate(TESObjectREFR* hull, float dt, bool seatsRider)
	{
		if (!s_cfgGlobal.combatTarget || s_surrogateUpdating || s_surrogateResetting) return;
		MountLineOfSight::WatchCarTarget(0, 0);
		MountLineOfSight::WatchCarOccupant(0, 0);
		MountLineOfSight::WatchCarRiders(nullptr, 0);
		//a rider in its seat is the target itself
		if (SeatedIn(PlayerCharacter::GetSingleton(), hull)) {
			if (s_surrogate.candidate) ReleaseSurrogateRef(s_surrogate, "rider seated");
			s_surrogate.seatWait = Surrogate::kSeatGrace;
			s_combatProxyCount = 0;
			CombatTargetWatch::ClearPlayerRiders();
			ApplyPlayerReach(HullCombatRadius(hull, true));
			return;
		}
		if (seatsRider && s_surrogate.seatWait < Surrogate::kSeatGrace) {
			s_surrogate.seatWait += dt;
			CombatTargetWatch::ClearPlayerRiders();
			return;
		}
		s_surrogate.backoff -= dt;
		Actor* actor = MaintainSurrogate(s_surrogate, hull, PlayerCharacter::GetSingleton(), 0, dt);
		if (!actor) {
			CombatTargetWatch::ClearPlayerRiders();
			return;
		}
		SurrogateUpdateScope scope;
		Actor* watched[1 + kPassengerCapacity] = {};
		UInt32 watchedCount = 0;
		if (Candidate* entry = s_surrogateLedger.Find(s_surrogate.candidate)) entry->published = true;
		//an open boat takes the same treatment as a closed cab: the surrogate carries
		//the occupant's light and the sight watcher clears hull hits, otherwise
		//attackers pointed at it stand and search. the rider keeps the vehicle-sized
		//reach for the frames the engine flips them back to the visible occupant
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (actor->baseProcess && pc && pc->baseProcess) {
			//the renderless target has no shader for native light sampling; use its occupant's light
			float light = pc->baseProcess->GetLightAmount();
			if (std::isfinite(light) && light >= 0.0f && light <= 100.0f)
				actor->baseProcess->SetLightAmount(light);
		}
		if (Candidate* entry = s_surrogateLedger.Find(s_surrogate.candidate)) {
			MountLineOfSight::WatchCarTarget(actor->refID, entry->hull.id);
			MountLineOfSight::WatchCarOccupant(HasExposedOccupants(s_cfg) && pc ? pc->refID : 0, entry->hull.id);
			UInt32 riders[1 + kPassengerCapacity];
			UInt32 count = RideOccupants(pc, riders);
			MountLineOfSight::WatchCarRiders((const unsigned*)riders, count);
			for (UInt32 i = 0; i < count; i++)
				watched[i] = riders[i] ? ResolveActor(riders[i]) : nullptr;
			watchedCount = count;
		}
		CombatTargetWatch::WatchPlayerRiders(watched, watchedCount);
		if (HasExposedOccupants(s_cfg)) ApplyPlayerReach(HullCombatRadius(hull, true));
		MirrorOccupantDetection(actor, pc, dt);
		UpdateCombatProxy(actor, dt);
	}

	void ReleaseCombatSurrogate(PlayerCharacter*)
	{
		MountLineOfSight::WatchCarTarget(0, 0);
		MountLineOfSight::WatchCarOccupant(0, 0);
		MountLineOfSight::WatchCarRiders(nullptr, 0);
		CombatTargetWatch::ClearPlayerRiders();
		bool releasing = s_combatProxyReleasing;
		s_combatProxyReleasing = true;
		ReleaseExposedRiderReach();
		ReleaseSurrogateRef(s_surrogate);
		s_combatProxyCount = 0;
		s_combatProxyTimer = 0;
		s_combatProxyFirstScan = false;
		s_combatProxyReleasing = releasing;
	}

	static bool ValidAiRetargetActor(Actor* actor, Actor* target, Actor* driver)
	{
		return actor && actor != target && actor != driver && actor != (Actor*)PlayerCharacter::GetSingleton()
			&& actor->parentCell && actor->baseProcess && actor->lifeState == Actor::kLifeState_Alive
			&& !IsRegisteredVehicleActor(actor) && !IsCombatSurrogate(actor->refID);
	}

	static void AiRetarget(SurrogateState& state, Actor* target, Actor* driver)
	{
		Identity enemies[kEnemySnapshotCapacity];
		UInt32 count = 0;
		ProcessManager* pm = ProcessManager::Get();
		if (!pm) return;
		for (auto node = pm->highActors.Head(); node; node = node->next)
			if (node->data && count < kEnemySnapshotCapacity) enemies[count++] = ReferenceIdentity(node->data);
		Identity targetIdentity = ReferenceIdentity(target), driverIdentity = ReferenceIdentity(driver);
		if (Candidate* entry = s_surrogateLedger.Find(state.candidate)) entry->published = true;
		for (UInt32 i = 0; i < count; i++) {
			Actor* actor = (Actor*)ResolveIdentity(enemies[i]);
			target = state.candidate ? ResolveSurrogateOf(state) : (Actor*)ResolveIdentity(targetIdentity);
			driver = (Actor*)ResolveIdentity(driverIdentity);
			if (!target || !driver || !ValidAiRetargetActor(actor, target, driver)) continue;
			float dx = actor->position.x - target->position.x, dy = actor->position.y - target->position.y;
			float dz = actor->position.z - target->position.z;
			if (dx * dx + dy * dy + dz * dz > kCombatRangeSquared) continue;
			CombatActors* group = ActorCombatGroup(actor);
			if (actor->GetCombatTarget() != driver && !CombatGroupHasTarget(group, driver)) continue;
			if (!CombatGroupAddTarget(group, target)) continue;
			actor = (Actor*)ResolveIdentity(enemies[i]);
			target = state.candidate ? ResolveSurrogateOf(state) : (Actor*)ResolveIdentity(targetIdentity);
			driver = (Actor*)ResolveIdentity(driverIdentity);
			if (!target || !driver || !ValidAiRetargetActor(actor, target, driver)) continue;
			group = ActorCombatGroup(actor);
			if (!CombatGroupHasTarget(group, target)) continue;
			if (CombatGroupHasTarget(group, driver)) CombatGroupRemoveTarget(group, driver);
			actor = (Actor*)ResolveIdentity(enemies[i]);
			target = state.candidate ? ResolveSurrogateOf(state) : (Actor*)ResolveIdentity(targetIdentity);
			driver = (Actor*)ResolveIdentity(driverIdentity);
			if (target && driver && ValidAiRetargetActor(actor, target, driver))
				CombatControllerSetTarget(actor->GetCombatController(), target);
		}
	}

	static bool AnyoneFights(Actor* driver)
	{
		ProcessManager* pm = ProcessManager::Get();
		if (!pm) return false;
		for (auto node = pm->highActors.Head(); node; node = node->next) {
			Actor* actor = node->data;
			if (!ValidAiRetargetActor(actor, nullptr, driver)) continue;
			float dx = actor->position.x - driver->position.x, dy = actor->position.y - driver->position.y;
			if (dx * dx + dy * dy > kCombatRangeSquared) continue;
			if (actor->GetCombatTarget() == driver || CombatGroupHasTarget(ActorCombatGroup(actor), driver)) return true;
		}
		return false;
	}

	constexpr float kWakeRetargetDelay = 0.25f;

	void UpdateAiCombatSurrogate(UInt32 bank, TESObjectREFR* hull, Actor* driver, float dt, bool seatsDriver)
	{
		if (bank >= kMaxAiSessions || !hull || !driver || s_surrogateUpdating || s_surrogateResetting) return;
		SurrogateState& state = s_aiSurrogate[bank];
		bool sealed = SealedCab::IsSealed(driver->refID);
		bool seated = !sealed && SeatedIn(driver, hull);
		if (s_aiReachRider[bank] && (!seated || s_aiReachRider[bank] != driver->refID)) ReturnAiReach(bank);
		//a driver in its seat is the target itself, a sealed one passes its hits to the hull
		if (sealed || seated) {
			if (state.candidate) ReleaseSurrogateRef(state, sealed ? "driver sealed" : "driver seated");
			state.seatWait = Surrogate::kSeatGrace;
			CombatTargetWatch::WatchAiDriver(bank, nullptr);
			if (seated && LendReach(driver, HullCombatRadius(hull, true))) s_aiReachRider[bank] = driver->refID;
			return;
		}
		if (seatsDriver && state.seatWait < Surrogate::kSeatGrace) {
			state.seatWait += dt;
			CombatTargetWatch::WatchAiDriver(bank, nullptr);
			return;
		}
		CombatTargetWatch::WatchAiDriver(bank, driver);
		if (CombatTargetWatch::TakeAiWake(bank)) {
			state.scanTimer = 0;
			state.retargetTimer = (std::min)(state.retargetTimer, kWakeRetargetDelay);
		}
		state.backoff -= dt;
		if (!hull->IsActor() && !state.candidate) {
			state.scanTimer -= dt;
			if (state.scanTimer > 0) return;
			state.scanTimer = 3.0f;
			if (!AnyoneFights(driver)) return;
			state.retargetTimer = 0;
		}
		Actor* target = hull->IsActor() ? (Actor*)hull : MaintainSurrogate(state, hull, driver, bank + 1, dt);
		if (!target) return;
		state.retargetTimer -= dt;
		if (state.retargetTimer > 0) return;
		state.retargetTimer = 3.0f;
		SurrogateUpdateScope scope;
		AiRetarget(state, target, driver);
	}

	void ReleaseAiCombatSurrogate(UInt32 bank, Actor*)
	{
		if (bank >= kMaxAiSessions) return;
		ReleaseSurrogateRef(s_aiSurrogate[bank]);
		ReturnAiReach(bank);
		CombatTargetWatch::WatchAiDriver(bank, nullptr);
	}

	void PrepareCombatSurrogateReset(bool liveWorld)
	{
		MountLineOfSight::WatchCarTarget(0, 0);
		MountLineOfSight::WatchCarOccupant(0, 0);
		MountLineOfSight::WatchCarRiders(nullptr, 0);
		s_surrogateResetting = true;
		ClearActiveSurrogates();
		CombatTargetWatch::ClearAll();
		if (!liveWorld) return;
		UInt32 world = SpawnedActorWorld();
		for (auto& entry : s_surrogateLedger.entries) {
			if (entry.phase != Phase::Empty) RetireCandidate(entry, "world reset", true);
			if (world != SpawnedActorWorld()) return;
		}
	}

	void ResetCombatSurrogate()
	{
		MountLineOfSight::WatchCarTarget(0, 0);
		MountLineOfSight::WatchCarOccupant(0, 0);
		MountLineOfSight::WatchCarRiders(nullptr, 0);
		s_surrogate = SurrogateState();
		for (auto& state : s_aiSurrogate) state = SurrogateState();
		for (auto& rider : s_aiReachRider) rider = 0;
		s_surrogateLedger = Surrogate::Ledger();
		ClearActiveSurrogates();
		CombatTargetWatch::ClearAll();
		s_savedSurrogates.clear();
		s_surrogateBase = 0;
		s_surrogateBaseChecked = false;
		s_surrogateAuditTimer = 1.0f;
		s_surrogateResetting = false;
	}

	static void __cdecl PrepareCocTravel()
	{
		if (s_cocTravelPreparing) return;
		s_cocTravelPreparing = true;
		ReleaseCombatSurrogate(PlayerCharacter::GetSingleton());
		for (auto& state : s_aiSurrogate) ReleaseSurrogateRef(state);
		s_combatProxyFirstScan = true;
		s_cocTravelPreparing = false;
	}

	static void __declspec(naked) CocTravelHook()
	{
		__asm {
			pushfd
			pushad
			call PrepareCocTravel
			popad
			popfd
			jmp s_originalCocTravel
		}
	}

	void CombatSurrogateSweep(float dt)
	{
		if (s_surrogateResetting || s_surrogateUpdating) return;
		SurrogateUpdateScope scope;
		UInt32 world = SpawnedActorWorld();
		for (auto& entry : s_surrogateLedger.entries) {
			if (entry.phase == Phase::Empty) continue;
			entry.age += dt;
			entry.phaseAge += dt;
		}
		s_surrogateAuditTimer += dt;
		if (s_surrogateAuditTimer < 1.0f) return;
		s_surrogateAuditTimer = 0;
		UInt32 base = CombatTargetBase();
		if (!base) return;
		Identity observed[Surrogate::kCapacity];
		UInt32 count = 0;
		ProcessManager* pm = ProcessManager::Get();
		if (pm)
			for (auto node = pm->highActors.Head(); node; node = node->next) {
				Actor* actor = node->data;
				if (!actor || (actor->refID >> 24) != 0xFF || !actor->baseForm || actor->baseForm->refID != base) continue;
				if (count < Surrogate::kCapacity) observed[count++] = ReferenceIdentity(actor);
			}
		for (auto& entry : s_surrogateLedger.entries) {
			if (entry.phase == Phase::Empty || entry.phase == Phase::Spawning) continue;
			Actor* actor = ObserveCandidate(entry, true);
			if (!actor && Surrogate::MayRetireMissing(entry.phase, entry.deletionSubmitted, entry.phaseAge)) {
				SurrogateState* state = entry.owner == 0 ? &s_surrogate
					: entry.owner <= kMaxAiSessions      ? &s_aiSurrogate[entry.owner - 1]
														 : nullptr;
				if (state && state->candidate == entry.serial) {
					state->candidate = 0;
					state->backoff = Surrogate::kRetryDelay;
					state->spawnFailed = ++state->failures >= Surrogate::kMaxFailures;
				}
				ChangePhase(entry, Phase::Empty, entry.deletionSubmitted ? "retirement no longer resolves" : "retirement stranded, hull released");
				continue;
			}
			if (entry.phase == Phase::Quarantine || entry.phase == Phase::Retiring) {
				RetireCandidate(entry, "retirement audit", true);
				if (world != SpawnedActorWorld()) return;
				continue;
			}
			if (actor && actor->GetRefNiNode()) actor->GetRefNiNode()->Hide();
			if (!ResolveIdentity(entry.hull, false)) RetireCandidate(entry, "owner unavailable", true);
			else if ((!actor && entry.phase == Phase::Active)
				|| (entry.phase != Phase::Active && entry.phaseAge >= Surrogate::kPendingTimeout))
				RetireCandidate(entry, "pending audit", true);
			if (world != SpawnedActorWorld()) return;
		}
		for (auto& saved : s_savedSurrogates) {
			if (!saved.id) continue;
			TESForm* form = LookupForm(saved.id);
			if (!form) continue;
			if (!form->IsActor() || !((Actor*)form)->baseForm
				|| ((Actor*)form)->baseForm->refID != saved.base || saved.base != base) {
				Log("combat target: saved retirement rejected %08X base %08X", saved.id, saved.base);
				saved = SavedSurrogate();
				continue;
			}
			Identity identity = ReferenceIdentity((Actor*)form);
			if (s_surrogateLedger.Claims(identity)) {
				saved = SavedSurrogate();
				continue;
			}
			Candidate* entry = s_surrogateLedger.Reserve(Surrogate::kNoOwner, false);
			if (!entry) continue;
			entry->actor = identity;
			saved = SavedSurrogate();
			ChangePhase(*entry, Phase::Quarantine, "saved target retirement");
			RetireCandidate(*entry, "save migration");
			if (world != SpawnedActorWorld()) return;
		}
		for (UInt32 i = 0; i < count; i++) {
			if (s_surrogateLedger.Claims(observed[i])) continue;
			Actor* actor = (Actor*)ResolveIdentity(observed[i]);
			if (!actor) continue;
			Candidate* entry = s_surrogateLedger.Reserve(Surrogate::kNoOwner, false);
			if (!entry) {
				if (NiNode* root = actor->GetRefNiNode()) root->Hide();
				SafeDeleteSpawnedRef(actor, Surrogate::kRetireDelay);
				if (world != SpawnedActorWorld()) return;
				continue;
			}
			entry->actor = observed[i];
			ChangePhase(*entry, Phase::Quarantine, "unclaimed internal target");
			RetireCandidate(*entry, "orphan audit");
			if (world != SpawnedActorWorld()) return;
		}
		UInt32 counts[5] = {};
		for (const auto& entry : s_surrogateLedger.entries) {
			switch (entry.phase) {
				case Phase::Spawning:
				case Phase::PendingRegistration:
				case Phase::PendingController: counts[0]++; break;
				case Phase::Active: counts[1]++; break;
				case Phase::Quarantine: counts[2]++; break;
				case Phase::Retiring: counts[3]++; break;
				default: break;
			}
		}
		for (const auto& saved : s_savedSurrogates)
			if (saved.id) counts[4]++;
		if (memcmp(counts, s_surrogateAuditCounts, sizeof(counts))) {
			memcpy(s_surrogateAuditCounts, counts, sizeof(counts));
			Log("combat target: audit world %u pending %u active %u quarantine %u retiring %u saved %u creation-stopped %u",
				world, counts[0], counts[1], counts[2], counts[3], counts[4], s_surrogateLedger.exhausted ? 1u : 0u);
		}
		static UInt32 traceReports = 0;
		if (UInt32 rewrites = s_traceRewrites.exchange(0, std::memory_order_relaxed))
			if (++traceReports <= 12 || traceReports % 60 == 0)
				Log("combat target: %u shot traces rewritten from hull to surrogate", rewrites);
		static UInt32 watchReports = 0;
		if (UInt32 hits = CombatTargetWatch::TakeHits())
			if (++watchReports <= 20 || watchReports % 60 == 0)
				Log("combat target: watch caught %u target picks onto parked riders", hits);
	}

	void SaveCombatSurrogates(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DRCT', 1)) return;
		UInt32 count = 0;
		for (const auto& entry : s_surrogateLedger.entries)
			if (entry.phase != Phase::Empty && entry.actor.id) count++;
		for (const auto& saved : s_savedSurrogates)
			if (saved.id) count++;
		ser->WriteRecord32(count);
		for (const auto& entry : s_surrogateLedger.entries) {
			if (entry.phase == Phase::Empty || !entry.actor.id) continue;
			ser->WriteRecord32(entry.actor.id);
			ser->WriteRecord32(entry.actor.base);
		}
		for (const auto& saved : s_savedSurrogates) {
			if (!saved.id) continue;
			ser->WriteRecord32(saved.id);
			ser->WriteRecord32(saved.base);
		}
		SaveDoomedSurrogates(ser, CombatTargetBase());
	}

	void LoadCombatSurrogates(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != 1 || length < sizeof(UInt32)) return;
		UInt32 count = ser->ReadRecord32();
		if (count > (length - sizeof(UInt32)) / (2 * sizeof(UInt32))) {
			Log("combat target: truncated saved ownership record");
			return;
		}
		UInt32 kept = 0;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 oldID = ser->ReadRecord32(), oldBase = ser->ReadRecord32(), id = 0, base = 0;
			if (!ser->ResolveRefID(oldID, &id) || !ser->ResolveRefID(oldBase, &base)
				|| (id >> 24) != 0xFF) continue;
			s_savedSurrogates.push_back({id, base});
			kept++;
		}
		std::sort(s_savedSurrogates.begin(), s_savedSurrogates.end(),
			[](const SavedSurrogate& a, const SavedSurrogate& b) { return a.id < b.id; });
		s_savedSurrogates.erase(std::unique(s_savedSurrogates.begin(), s_savedSurrogates.end(),
									[](const SavedSurrogate& a, const SavedSurrogate& b) { return a.id == b.id; }),
			s_savedSurrogates.end());
		Log("combat target: loaded %u retirement identities; pointers and active ownership reset", kept);
	}

	//pre-shot obstruction trace inside AttackRanged::Update, 0x9A6E90 cdecl(actor,
	//projectile, 0.0, NiPoint3 origin byval, NiPoint3 aim byval, out hitPos, out
	//hitRef, out hitFrac), add esp 0x30 at the 0x9D1553 site. a ray at the surrogate
	//ends on the hull around it, which is not the target actor, so state 1 would set
	//the shot-blocked flag and hold fire. the hull IS the fight, report the surrogate.
	//runs on ai task threads, so it reads only the published active table
	typedef bool(__cdecl* CombatPathTraceFn)(Actor*, TESForm*, float, NiVector3,
		NiVector3, NiVector3*, TESObjectREFR**, float*);
	static CallDetour s_combatTraceDetour;
	static CombatPathTraceFn s_origCombatTrace = nullptr;

	static bool __cdecl CombatPathTraceHook(Actor* attacker, TESForm* proj, float f,
		NiVector3 origin, NiVector3 aim, NiVector3* hitPos, TESObjectREFR** hitRef,
		float* hitFrac)
	{
		bool r = s_origCombatTrace(attacker, proj, f, origin, aim, hitPos, hitRef, hitFrac);
		if (!r || !hitRef || !*hitRef) return r;
		UInt32 hullID = (*hitRef)->refID;
		for (auto& slot : s_activeSurrogates) {
			UInt64 published = slot.load(std::memory_order_acquire);
			if (!published || (UInt32)published != hullID) continue;
			*hitRef = (TESObjectREFR*)(UInt32)(published >> 32);
			s_traceRewrites.fetch_add(1, std::memory_order_relaxed);
			break;
		}
		return r;
	}

	//script and console Kill (and KillAll, which calls Actor::Kill 0x89D900 per
	//actor) bypass the essential flag, deny them for any surrogate at the prologue.
	//jg hooks mid-body, the prologue is unowned, bytes validated before patching
	UInt32 s_surrogateKillsDenied = 0;

	static bool __cdecl KillDenyCheck(Actor* actor)
	{
		return IsAnySurrogateActor(actor);
	}

	static void __declspec(naked) ActorKillDenyHook()
	{
		__asm {
			pushad
			push ecx
			call KillDenyCheck
			add esp, 4
			test al, al
			popad //leaves the flags
			jnz deny
			push ebx
			mov ebx, esp
			sub esp, 8
			mov eax, 0x89D906
			jmp eax
		deny:
			inc s_surrogateKillsDenied
			ret 8
		}
	}

	void InstallCombatSurrogateHooks()
	{
		bool cocTravel = s_cocTravelDetour.ReplaceCall(0x5BD63D,
			(UInt32)CocTravelHook);
		if (cocTravel)
			s_originalCocTravel = s_cocTravelDetour.GetOverwrittenAddr();
		else Log("combat target: coc travel call unexpected, pre-travel retire skipped");
		bool trace = s_combatTraceDetour.ReplaceCall(0x9D1553, (UInt32)CombatPathTraceHook);
		if (trace) s_origCombatTrace = (CombatPathTraceFn)s_combatTraceDetour.GetOverwrittenAddr();
		CombatTargetWatch::InitHooks();
		static const UInt8 kKillPrologue[6] = {0x53, 0x8B, 0xDC, 0x83, 0xEC, 0x08};
		bool killDeny = memcmp((void*)0x89D900, kKillPrologue, 6) == 0;
		if (killDeny) {
			WriteRelJump(0x89D900, (UInt32)ActorKillDenyHook);
			SafeWrite8(0x89D905, 0x90);
		} else Log("combat target: Actor::Kill prologue unexpected, kill deny skipped");
		//per-TU stamp, the main.cpp build line goes stale when only this file changes
		Log("combat target: path trace %u, kill deny %u, coc travel %u", trace ? 1u : 0, killDeny ? 1u : 0,
			cocTravel ? 1u : 0);
	}

	static float s_dbFireTimer = 0;
	static bool s_dbPrevFire = false;
	static bool s_dbLookFireBlocked = false;
	static bool s_dbSwapPending = false;
	static bool s_dbAimActive = false;
	static bool s_dbPrevToggleKey = false;
	static float s_dbReadyItemTime = 0;
	static bool s_dbReadyItemHandled = false;
	static UInt32 s_dbReloadWeaponID = 0;
	static UInt32 s_dbReloadGeneration = 0;
	static bool s_dbReloadActive = false;
	static float s_dbReloadPendingTime = 0;
	static int s_dbAmmoClip = -2, s_dbAmmoReserve = -2;
	static UInt32 s_dbAmmoWeapID = 0;
	static UInt32 s_dbShots = 0;

	static bool IsReloadAction(SInt16 action)
	{
		return action == kAnimAction_Reload || action == kAnimAction_ReloadLoopStart
			|| action == kAnimAction_ReloadLoopEnd || action == kAnimAction_ReloadLoop;
	}

	static void ClearDriveByReload()
	{
		++s_dbReloadGeneration;
		s_dbReloadWeaponID = 0;
		s_dbReloadActive = false;
		s_dbReloadPendingTime = 0;
	}

	static void ClearMountedReadyItem()
	{
		s_dbReadyItemTime = 0;
		s_dbReadyItemHandled = false;
	}

	static HorseGunPose::RiderMode RiderGunMode()
	{
		if (!SupportsRiderGunPose(s_cfg)) return HorseGunPose::kRiderNone;
		if (s_cfg.livingMount) return HorseGunPose::kRiderHorse;
		if (s_cfg.bicycle && s_cfg.riderViewModel) {
			if (s_cfg.deckPropulsion && s_cfg.deckAnimPack)
				return HorseGunPose::kRiderDeck;
			if (s_cfg.motorcycle) return HorseGunPose::kRiderMotorcycle;
			if (s_cfg.bicycleAnimPack) return HorseGunPose::kRiderBicycle;
			return HorseGunPose::kRiderUnicycle;
		}
		if (!s_seatedRiderActive || !SeatedRiderPoseReady())
			return HorseGunPose::kRiderNone;
		if (s_cfg.hopper)
			return s_cfg.bodyIdleLow ? HorseGunPose::kRiderPogo
									 : HorseGunPose::kRiderHopper;
		//a standing profile with its own idle is posed like the pogo rider
		if (s_cfg.standingRider)
			return s_cfg.bodyIdleLow ? HorseGunPose::kRiderPogo : HorseGunPose::kRiderNone;
		if (s_cfg.hoverBike) return HorseGunPose::kRiderHoverBike;
		if (s_cfg.humanPowered) return HorseGunPose::kRiderWheelchair;
		return HorseGunPose::kRiderNone;
	}

	static bool RiderGunFacing(HorseGunPose::RiderMode mode, float& yaw)
	{
		if (mode == HorseGunPose::kRiderHorse) return HorseMount::FacingYaw(yaw);
		if (mode != HorseGunPose::kRiderNone) {
			yaw = s_heading;
			return std::isfinite(yaw);
		}
		yaw = 0;
		return false;
	}

	static bool UpdateMountedAim(PlayerCharacter* pc, bool aiming)
	{
		if (!pc || !pc->baseProcess) {
			s_dbAimActive = false;
			return false;
		}
		if (RiderGunMode() == HorseGunPose::kRiderNone && !s_dbAimActive) return false;
		bool engineAiming = pc->baseProcess->GetIsAiming();
		if (engineAiming != aiming) {
			//Actor::AimWeapon owns the vanilla iron-sight and scope transitions
			ThisCall(0x8BB650, pc, (UInt8)aiming, (UInt8)0, (UInt8)0);
			engineAiming = pc->baseProcess->GetIsAiming();
		}
		if (s_dbAimActive != aiming)
			Log("driveby: rider aim %s, engine %u scope %u", aiming ? "on" : "off",
				engineAiming ? 1u : 0u, pc->isUsingScope ? 1u : 0u);
		s_dbAimActive = aiming;
		return engineAiming;
	}

	static bool MountedAimWithinFireArc(float* outYaw)
	{
		if (outYaw) *outYaw = 0;
		HorseGunPose::RiderMode mode = RiderGunMode();
		if (mode == HorseGunPose::kRiderNone) return true;
		NiVector3 origin, direction;
		float facingYaw = 0;
		if (!CameraAimRay(origin, direction) || !RiderGunFacing(mode, facingYaw))
			return false;
		float horizontal = sqrtf(direction.x * direction.x + direction.y * direction.y);
		if (!std::isfinite(horizontal) || horizontal < 0.0001f) return false;
		float cameraYaw = atan2f(direction.x, direction.y);
		float yaw = LivingMount::WrapAngle(facingYaw - cameraYaw);
		if (outYaw) *outYaw = yaw;
		return HorseGunPosePolicy::MountedAimWithinFireArc(yaw);
	}

	static bool ReadyItemInput(OSInputGlobals* input, unsigned state)
	{
		using namespace RideControls;
		if (PadCode(Action::Reload) == ResolvePad(PadControl(kReadyItem), input->controllerBinds))
			return MountInput::ControlState(eCtrlID_ReadyItem, state);
		if (state == kKeyState_Held) return Held(Action::Reload);
		if (state == kKeyState_Depressed) return Released(Action::Reload);
		return Pressed(Action::Reload);
	}

	static bool UpdateMountedReadyItem(PlayerCharacter* pc, OSInputGlobals* input, float dt)
	{
		if (s_mountPhase) {
			ClearMountedReadyItem();
			return false;
		}
		bool down = ReadyItemInput(input, kKeyState_Held);
		if (!down) {
			//vanilla keeps the latch through the depressed frame
			if (!ReadyItemInput(input, kKeyState_Depressed))
				ClearMountedReadyItem();
			return false;
		}
		if (s_dbReadyItemHandled) return true;
		if (!s_dbDrawn) return false;
		if (std::isfinite(dt) && dt > 0) s_dbReadyItemTime += dt;
		float holsterTime = ((Setting*)kGMST_fPlayerWeaponReloadTimer)->data.f;
		if (s_dbReadyItemTime <= holsterTime) return false;
		s_dbReadyItemHandled = true;
		s_dbDrawn = false;
		pc->SetWantsWeaponOut(false);
		ClearDriveByReload();
		Log("driveby: rider weapon holstered by ready-item hold");
		return true;
	}

	static bool RequestDriveByReload(PlayerCharacter* pc, TESObjectWEAP* weapon,
		UInt8 extendedClip, const char* reason, int clip, int reserve, UInt32 capacity)
	{
		const UInt32 weaponID = weapon->refID;
		const UInt32 generation = ++s_dbReloadGeneration;
		if (!pc->Reload2(weapon, 1, extendedClip, false)) {
			Log("driveby: %s reload refused, weap %08X clip %d/%u reserve %d",
				reason, weaponID, clip, capacity, reserve);
			return false;
		}
		//a native reload can reset the ride or start another request
		if (generation != s_dbReloadGeneration) return true;
		s_dbReloadWeaponID = weaponID;
		s_dbReloadPendingTime = 0.5f;
		Log("driveby: %s reload requested, weap %08X clip %d/%u reserve %d",
			reason, weaponID, clip, capacity, reserve);
		return true;
	}

	void ResetDriveByFire()
	{
		if (IsAiBank(s_cur)) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (s_dbAimActive) UpdateMountedAim(pc, false);
		HorseGunPose::End(pc);
		s_dbFireTimer = 0;
		s_dbPrevFire = false;
		s_dbLookFireBlocked = false;
		s_dbPrevToggleKey = false;
		ClearMountedReadyItem();
		ClearDriveByReload();
		s_dbCrosshair = false;
		s_dbDrawn = false;
		s_dbSwapPending = false;
		MountedMelee::Reset(HorseMount::SwingAdapter());
		s_dbAmmoClip = s_dbAmmoReserve = -2;
		s_dbAmmoWeapID = 0;
		s_dbShots = 0;
	}

	static bool DriveByWeaponAllowed(TESForm* item)
	{
		if (!item || item->typeID != kFormType_TESObjectWEAP) return false;
		TESObjectWEAP* weapon = (TESObjectWEAP*)item;
		UInt8 type = weapon->eWeaponType;
		//a rider swings one-handed melee and braces pistols and rifles from the saddle,
		//handle weapons and launchers need both feet planted
		if (s_cfg.livingMount) {
			bool ok = type == TESObjectWEAP::kWeapType_OneHandMelee
				|| (weapon->projectile && type >= TESObjectWEAP::kWeapType_OneHandPistol
					&& type <= TESObjectWEAP::kWeapType_TwoHandRifleEnergy);
			static UInt32 s_lastRejected = 0;
			if (!ok && s_lastRejected != weapon->refID) {
				s_lastRejected = weapon->refID;
				Log("driveby: mount rejects weapon %08X type %u projectile %p", weapon->refID, type, weapon->projectile);
			}
			return ok;
		}
		if (!weapon->projectile) return false;
		if (s_cfg.bicycleAnimPack)
			return type == TESObjectWEAP::kWeapType_OneHandPistol
				|| type == TESObjectWEAP::kWeapType_OneHandPistolEnergy;
		if (s_cfg.driveByAllWeapons)
			return type >= TESObjectWEAP::kWeapType_OneHandPistol
				&& type <= TESObjectWEAP::kWeapType_TwoHandLauncher;
		return type == TESObjectWEAP::kWeapType_OneHandPistol
			|| type == TESObjectWEAP::kWeapType_OneHandPistolEnergy; //the gta gate
	}

	bool DriveByArmed(PlayerCharacter* pc)
	{
		if (!s_dbDrawn || !s_cfg.driveByWeapons || !pc || !pc->baseProcess) return false;
		ContChangesEntry* weapInfo = pc->baseProcess->GetWeaponInfo();
		return weapInfo && DriveByWeaponAllowed(weapInfo->type);
	}

	static UInt32 MountedGunPoseWeapon(PlayerCharacter* pc, bool armed)
	{
		if (!armed || RiderGunMode() == HorseGunPose::kRiderNone
			|| !pc || !pc->baseProcess) return 0;
		ContChangesEntry* entry = pc->baseProcess->GetWeaponInfo();
		if (!entry || !entry->type || entry->type->typeID != kFormType_TESObjectWEAP)
			return 0;
		TESObjectWEAP* weapon = (TESObjectWEAP*)entry->type;
		return HorseGunPose::SupportsWeapon(weapon) ? weapon->refID : 0;
	}

	static void UpdateRiderGunPose(PlayerCharacter* pc, bool armed, bool switchPending,
		float dt, bool suppressAim)
	{
		HorseGunPose::RiderMode mode = RiderGunMode();
		float facingYaw = 0;
		bool facingValid = RiderGunFacing(mode, facingYaw);
		HorseGunPose::Update(pc, MountedGunPoseWeapon(pc, armed), switchPending, dt,
			suppressAim, mode, facingYaw, facingValid);
	}

	static void CycleDriveByWeapon(PlayerCharacter* pc, int dir)
	{
		//0x4BF220 = TESObjectREFR::GetInventoryChanges, CDECL, entry list at data+0
		void* invData = ((void*(__cdecl*)(TESObjectREFR*))0x4BF220)(pc);
		ContChangesEntryList* list = invData ? *(ContChangesEntryList**)invData : nullptr;
		if (!list) {
			Log("driveby: cycle, no inventory list");
			return;
		}
		ContChangesEntry* items[64];
		UInt32 count = 0;
		auto iter = list->Head();
		do {
			ContChangesEntry* entry = iter->data;
			if (entry && entry->countDelta > 0 && DriveByWeaponAllowed(entry->type)
				&& count < 64)
				items[count++] = entry;
		} while (iter = iter->next);
		if (!count) {
			Log("driveby: cycle, no ranged weapons in inventory");
			return;
		}
		std::sort(items, items + count, [](ContChangesEntry* a, ContChangesEntry* b) { return a->type->refID < b->type->refID; });
		ContChangesEntry* current = pc->baseProcess ? pc->baseProcess->GetWeaponInfo() : nullptr;
		int idx = -1;
		if (current && current->type)
			for (UInt32 i = 0; i < count; i++)
				if (items[i]->type == current->type) {
					idx = (int)i;
					break;
				}
		int next = idx < 0 ? 0 : (idx + dir + (int)count) % (int)count;
		if (next == idx) {
			Log("driveby: cycle, only one ranged weapon");
			return;
		}
		ExtraDataList* xData = items[next]->extendData && items[next]->extendData->Head()
			? items[next]->extendData->Head()->data
			: nullptr;
		UInt32 nextRefID = items[next]->type->refID;
		pc->EquipItem(items[next]->type, 1, xData);
		s_dbFireTimer = 0.4f;
		ClearDriveByReload();
		Log("driveby: switched to weapon %08X (%u of %u)", nextRefID, next + 1, count);
	}

	//the engine scan measures from the player ref, which the mount parks well above the
	//saddle, so the mounted swing finds its own target from the seat and hands it to the
	//same hit application the vanilla hit key uses. 0x9A69C0 = GetMeleeAttackReach
	//cdecl(actor, weapon), 0x899CB0 = Actor::ApplyAttackHit thiscall(target, 1, proj, class)
	//scene graph 0x11DEB7C, camera +0xAC, transform +0x68, forward is column 0
	static void AimForward(PlayerCharacter* pc, float& fx, float& fy)
	{
		UInt8* sceneGraph = *(UInt8**)0x11DEB7C;
		UInt8* cam = sceneGraph ? *(UInt8**)(sceneGraph + 0xAC) : nullptr;
		if (cam) {
			const float* cm = (const float*)(cam + 0x68);
			fx = cm[0];
			fy = cm[3];
		} else {
			fx = sinf(pc->rotation.z);
			fy = cosf(pc->rotation.z);
		}
		float flen = sqrtf(fx * fx + fy * fy);
		if (flen > 0.001f) {
			fx /= flen;
			fy /= flen;
		}
	}

	static void UpdateMountedSwing(PlayerCharacter* pc, TESObjectWEAP* weap, bool pressed, float dt)
	{
		TESObjectREFR* ref = ResolveVehicleRef();
		Actor* mount = ref && ref->IsActor() ? static_cast<Actor*>(ref) : nullptr;
		NiVector3 origin;
		if (!HorseMount::SeatWorld(origin)) origin = pc->position;
		float fx, fy;
		AimForward(pc, fx, fy);
		MountedMelee::Frame frame;
		frame.player = pc;
		frame.mount = mount;
		frame.weapon = weap;
		frame.saddle = {origin.x, origin.y, origin.z};
		frame.aimX = fx;
		frame.aimY = fy;
		frame.dt = dt;
		frame.reachMult = s_cfg.mountMeleeReachMult;
		frame.coneDegrees = s_cfg.mountMeleeCone;
		frame.eligible = s_cfg.livingMount && !s_mountPhase && !s_livingMountSwimming
			&& !s_livingMountJumping && !s_cur->livingMountFallAirborne
			&& mount && !HorseFalls::Holds(mount->refID) && !HorseMount::DeathActive()
			&& !HorseMount::ActionActive() && !HorseMount::PatActive();
		frame.pressed = pressed;
		frame.bufferEnabled = s_cfg.mountMeleeBuffer;
		MountedMelee::Update(frame, HorseMount::SwingAdapter());
	}

	static const char* DriveByRefusal()
	{
		if (s_cfg.livingMount) return "No weapon you can use from the saddle";
		if (s_cfg.bicycleAnimPack || !s_cfg.driveByAllWeapons) return "Pistols only on this ride";
		return "No gun you can use on this ride";
	}

	static void RefuseDriveByWeapon(const char* source)
	{
		static DWORD s_lastRefusal = 0;
		DWORD now = GetTickCount();
		Log("driveby: %s refused, no allowed weapon", source);
		if (s_lastRefusal && now - s_lastRefusal < 1500) return;
		s_lastRefusal = now;
		CornerMessage(DriveByRefusal());
	}

	//a weapon that has rounds in the pack beats one that has none, then base damage decides
	static bool EquipBestDriveByWeapon(PlayerCharacter* pc)
	{
		void* invData = ((void*(__cdecl*)(TESObjectREFR*))0x4BF220)(pc);
		ContChangesEntryList* list = invData ? *(ContChangesEntryList**)invData : nullptr;
		if (!list) return false;
		ContChangesEntry* best = nullptr;
		int bestScore = -1;
		auto iter = list->Head();
		do {
			ContChangesEntry* entry = iter->data;
			if (!entry || entry->countDelta <= 0 || !DriveByWeaponAllowed(entry->type)) continue;
			TESObjectWEAP* weapon = (TESObjectWEAP*)entry->type;
			TESForm* ammo = weapon->ammo.ammo;
			//0x4C8F30 = InventoryChanges::GetItemCount thiscall(inv, form)
			bool fed = !ammo || ammo->typeID != kFormType_TESAmmo
				|| ((int(__thiscall*)(void*, TESForm*))0x4C8F30)(invData, ammo) > 0;
			int score = (fed ? 0x10000 : 0) + weapon->attackDmg.damage;
			if (score > bestScore || (score == bestScore && weapon->refID < best->type->refID)) {
				best = entry;
				bestScore = score;
			}
		} while (iter = iter->next);
		if (!best) return false;
		ExtraDataList* xData = best->extendData && best->extendData->Head()
			? best->extendData->Head()->data
			: nullptr;
		UInt32 bestRefID = best->type->refID;
		pc->EquipItem(best->type, 1, xData);
		s_dbFireTimer = 0.4f;
		ClearDriveByReload();
		Log("driveby: switched to allowed weapon %08X score %d", bestRefID, bestScore);
		return true;
	}

	void UpdateDriveByFire(PlayerCharacter* pc, float dt, bool suppressAim)
	{
		struct SwingFrame {
			bool updated = false;
			~SwingFrame()
			{
				if (!updated && MountedMelee::Active()) MountedMelee::Reset(HorseMount::SwingAdapter());
			}
		} swingFrame;
		s_dbFireTimer -= dt;
		if (!pc || !pc->baseProcess) {
			HorseGunPose::Reset();
			s_dbAimActive = false;
			ClearMountedReadyItem();
			return;
		}
		if (!s_cfg.driveByWeapons || RaceWeapons::Blocked(pc)) {
			UpdateMountedAim(pc, false);
			UpdateRiderGunPose(pc, false, false, dt, false);
			if (s_dbDrawn || pc->baseProcess->GetWantsWeaponOut())
				pc->SetWantsWeaponOut(false);
			if (s_dbCrosshair) {
				s_dbCrosshair = false;
				SetCrosshairVisible(false);
				TileFloat(HudTileChild(HudRootTile(), "vehAmmo"), "visible", 0);
			}
			s_dbDrawn = false;
			s_dbPrevFire = false;
			s_dbLookFireBlocked = false;
			s_dbPrevToggleKey = false;
			ClearMountedReadyItem();
			s_dbSwapPending = false;
			ClearDriveByReload();
			return;
		}
		bool toggleKey = s_cfg.driveByWeapons && !s_mountPhase && RideControls::Held(RideControls::Action::WeaponToggle);
		bool togglePressed = toggleKey && !s_dbPrevToggleKey;
		if (!s_dbDrawn) togglePressed = HungParts::Toggle(s_vehRefID, togglePressed);
		if (togglePressed) {
			ClearMountedReadyItem();
			ContChangesEntry* equipped = pc->baseProcess->GetWeaponInfo();
			if (s_dbDrawn) {
				s_dbDrawn = false;
				pc->SetWantsWeaponOut(false);
				Log("driveby: holstered");
			} else if (equipped && DriveByWeaponAllowed(equipped->type)) {
				s_dbDrawn = true;
				pc->SetWantsWeaponOut(true);
				Log("driveby: drawn");
			}
			//the armed pass draws once the swap lands, so the refused weapon never leaves the back
			else if (EquipBestDriveByWeapon(pc)) {
				s_dbDrawn = true;
				Log("driveby: drawn after weapon swap");
			} else RefuseDriveByWeapon("toggle");
		}
		s_dbPrevToggleKey = toggleKey;
		BaseProcess* process = pc->baseProcess;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		if (!input || ConsoleIsOpen()) {
			s_dbPrevFire = input && RideControls::Held(RideControls::Action::Fire);
			UpdateMountedAim(pc, false);
			ClearMountedReadyItem();
			bool armed = !s_mountPhase && DriveByArmed(pc);
			bool switchPending = HorseGunPose::WeaponChangeQueued(process);
			UpdateRiderGunPose(pc, armed, switchPending, dt, suppressAim);
			return;
		}
		bool readyItemHandled = UpdateMountedReadyItem(pc, input, dt);
		bool fire = RideControls::Held(RideControls::Action::Fire);
		bool pressed = fire && !s_dbPrevFire;
		s_dbPrevFire = fire;
		if (suppressAim) s_dbLookFireBlocked = fire;
		else if (!fire) s_dbLookFireBlocked = false;
		//a configured vehicle gun reserves left click even while stowed or tier-locked
		if (!s_cfg.weaponLow && !HungParts::Armed(s_vehRefID) && !suppressAim && !s_mountPhase && !s_dbDrawn
			&& pressed && !togglePressed && !readyItemHandled
			&& !HorseGunPose::WeaponChangeQueued(process)) {
			ContChangesEntry* equipped = process->GetWeaponInfo();
			if (equipped && DriveByWeaponAllowed(equipped->type)) {
				s_dbDrawn = true;
				pc->SetWantsWeaponOut(true);
				Log("driveby: weapon drawn by left click, vehicle %08X", s_vehRefID);
			} else RefuseDriveByWeapon("left click");
		}
		int wheel = CamTrim::InputHookLive()
			? (RideCameraInputOwner() ? RideControls::TakeWeaponWheelSteps() : 0)
			: input->currMouseWheelScroll;
		if (wheel && !suppressAim && s_dbDrawn && !s_mountPhase) {
			Log("driveby: wheel %d", wheel);
			CycleDriveByWeapon(pc, wheel > 0 ? 1 : -1);
			if (!CamTrim::InputHookLive()) input->currMouseWheelScroll = 0; //keep the notch away from the pov zoom
		}
		bool armed = !s_mountPhase && DriveByArmed(pc);
		bool switchPending = HorseGunPose::WeaponChangeQueued(process);
		ContChangesEntry* aimEntry = process->GetWeaponInfo();
		TESObjectWEAP* aimWeapon = aimEntry && aimEntry->type
				&& aimEntry->type->typeID == kFormType_TESObjectWEAP
			? (TESObjectWEAP*)aimEntry->type
			: nullptr;
		bool ranged = aimWeapon && aimWeapon->projectile
			&& aimWeapon->eWeaponType > TESObjectWEAP::kWeapType_TwoHandMelee;
		float mountedAimYaw = 0;
		bool mountedAimInArc = !ranged || MountedAimWithinFireArc(&mountedAimYaw);
		bool aimHeld = RideControls::Held(RideControls::Action::Aim);
		bool engineAiming = UpdateMountedAim(pc,
			RiderGunMode() != HorseGunPose::kRiderNone && armed && ranged
				&& !switchPending && !suppressAim && !s_dbReloadWeaponID
				&& !IsReloadAction(process->GetCurrentAction()) && aimHeld);
		UpdateRiderGunPose(pc, armed, switchPending, dt, suppressAim);
		bool showCrosshair = armed && !suppressAim && !pc->isUsingScope
			&& mountedAimInArc
			&& (!engineAiming || pc->IsThirdPerson());
		if (showCrosshair != s_dbCrosshair) {
			s_dbCrosshair = showCrosshair;
			SetCrosshairVisible(showCrosshair);
			TileFloat(HudTileChild(HudRootTile(), "vehAmmo"), "visible",
				showCrosshair ? 1.0f : 0);
			s_dbAmmoClip = s_dbAmmoReserve = -2;
			if (showCrosshair) Log("driveby: armed, crosshair on");
		}
		if (!armed) {
			ClearDriveByReload();
			return;
		}
		//a queued weapon swap holsters first and immersive weapon switch holds the queue
		//until the weapon reads holstered, so ownership yields while one is pending
		if (switchPending) {
			if (!s_dbSwapPending) Log("driveby: swap pending, yielding the holster");
			s_dbSwapPending = true;
			ClearDriveByReload();
			return;
		}
		if (s_dbSwapPending) {
			s_dbSwapPending = false;
			Log("driveby: swap resolved");
		}
		//something else may holster us, the drawn mode owns the state while driving
		if (!process->GetWantsWeaponOut()) pc->SetWantsWeaponOut(true);
		ContChangesEntry* weapInfo = process->GetWeaponInfo();
		TESObjectWEAP* weap = (TESObjectWEAP*)weapInfo->type;
		//dashboard ammo readout, the vanilla cluster corner sits under our speedo
		ContChangesEntry* ammoEntry = process->GetAmmoInfo();
		int clip = ammoEntry ? ammoEntry->countDelta : -1;
		int reserve = 0;
		if (ammoEntry && ammoEntry->type) {
			void* inv = ((void*(__cdecl*)(TESObjectREFR*))0x4BF220)(pc);
			if (inv) reserve = ((int(__thiscall*)(void*, TESForm*))0x4C8F30)(inv, ammoEntry->type) - clip;
		}
		if (clip != s_dbAmmoClip || reserve != s_dbAmmoReserve || weap->refID != s_dbAmmoWeapID) {
			s_dbAmmoClip = clip;
			s_dbAmmoReserve = reserve;
			s_dbAmmoWeapID = weap->refID;
			const char* weapName = weap->fullName.name.m_data;
			if (!weapName) weapName = "";
			char ammoBuf[64];
			if (clip >= 0)
				sprintf_s(ammoBuf, "%.32s  %d/%d", weapName, clip, reserve > 0 ? reserve : 0);
			else
				sprintf_s(ammoBuf, "%.32s", weapName);
			TileString(HudTileChild(HudRootTile(), "vehAmmo"), "string", ammoBuf);
		}
		if (weap->eWeaponType <= TESObjectWEAP::kWeapType_TwoHandMelee) {
			ClearDriveByReload();
			if (CowboyLasso::IsLassoWeapon(weap->refID)) {
				CowboyLasso::UpdateMounted(pc, aimHeld, fire, suppressAim ? false : pressed, dt, suppressAim);
				return;
			}
			swingFrame.updated = true;
			UpdateMountedSwing(pc, weap, suppressAim ? false : pressed, dt);
			return;
		}
		UInt8 extendedClip = weapInfo->HasWeaponMod(
			TESObjectWEAP::kWeaponModEffect_IncreaseClipCapacity);
		UInt32 capacity = weap->GetClipCapacity(extendedClip);
		const UInt32 weaponID = weap->refID;
		if (s_dbReloadWeaponID && s_dbReloadWeaponID != weaponID) ClearDriveByReload();
		SInt16 action = process->GetCurrentAction();
		bool nativeReload = IsReloadAction(action);
		if (nativeReload) {
			if (!s_dbReloadActive) {
				BSAnimGroupSequence* sequence = process->GetCurrentSequence();
				Log("driveby: reload accepted, action %d sequence %s", action,
					sequence && sequence->sequenceName ? sequence->sequenceName : "none");
			}
			s_dbReloadActive = true;
			s_dbReloadPendingTime = 0;
		} else if (s_dbReloadActive) {
			Log("driveby: reload action ended, clip %d reserve %d", clip, reserve);
			ClearDriveByReload();
		} else if (s_dbReloadWeaponID) {
			s_dbReloadPendingTime -= dt;
			if (s_dbReloadPendingTime <= 0) {
				ClearDriveByReload();
				//a queued reload clip that never starts loads no round into a loop reload weapon
				if (clip >= 0 && (UInt32)clip < capacity && reserve > 0) {
					bool weaponOut = process->IsWeaponOut();
					bool filled = pc->Reload2(weap, 0, extendedClip, true);
					Log("driveby: reload completed without a reload action, weap %08X clip %d/%u reserve %d out %d filled %d",
						weaponID, clip, capacity, reserve, weaponOut ? 1 : 0, filled ? 1 : 0);
					return;
				}
				Log("driveby: reload request ended without a reload action, clip %d reserve %d", clip, reserve);
			}
		}
		bool reloadPressed = ReadyItemInput(input, kKeyState_Pressed);
		if (reloadPressed && clip >= 0 && reserve > 0 && capacity > 0
			&& (UInt32)clip < capacity && !nativeReload && !s_dbReloadWeaponID) {
			RequestDriveByReload(pc, weap, extendedClip, "manual", clip, reserve, capacity);
			return;
		}
		if (nativeReload || s_dbReloadWeaponID) return;
		if (suppressAim || s_dbLookFireBlocked) return;
		if (!mountedAimInArc) {
			if (pressed) {
				PlayOneShotVol("Data\\Sound\\fx\\ui\\menu\\ui_menu_cancel.wav", 0.65f);
				Log("driveby: rider shot refused outside %.0f deg arc, aim %.1f",
					HorseGunPosePolicy::kMountedFireYawLimit * 57.2957795f,
					mountedAimYaw * 57.2957795f);
			}
			return;
		}
		bool wantFire = weap->IsAutomatic() ? fire : pressed;
		if (!wantFire || s_dbFireTimer > 0) return;
		//god mode never binds an ammo entry when the pouch is empty, the engine fires anyway
		if (weap->ammo.ammo && !((bool(__cdecl*)())0x9526B0)()) { //IsGodMode
			if (clip <= 0) {
				if (reserve > 0 && !s_dbReloadWeaponID)
					RequestDriveByReload(pc, weap, extendedClip, "empty",
						clip, reserve, capacity);
				return;
			}
		}
		//entry pointers die if a fire event handler unequips, read the mods before firing
		bool silenced = weapInfo->HasWeaponMod(TESObjectWEAP::kWeaponModEffect_Silence);
		bool suppressed = weapInfo->HasWeaponMod(TESObjectWEAP::kWeaponModEffect_Suppressor);
		float savedMin = weap->minSpread, savedSpread = weap->spread;
		bool steady = RideControls::Held(RideControls::Action::Aim)
			&& s_cfg.steadySpreadMult >= 0 && s_cfg.steadySpreadMult < 1.0f;
		if (steady) {
			weap->minSpread *= s_cfg.steadySpreadMult;
			weap->spread *= s_cfg.steadySpreadMult;
		}
		//deterministic crosshair aim, the ThirdPersonAimFix recipe: raycast the camera ray
		//for the reticle point, spawn the round on that ray facing along it. 0x523150 reads
		//origin from the fire node world translate and direction from its rotation column 1
		//(the 0xA59400 extraction), dictate both for the call and restore after.
		//scene graph 0x11DEB7C, camera +0xAC, transform +0x68, camera forward is column 0
		UInt8* sceneGraph = *(UInt8**)0x11DEB7C;
		UInt8* cam = sceneGraph ? *(UInt8**)(sceneGraph + 0xAC) : nullptr;
		NiNode* fireNode = pc->GetProjectileNode();
		TESObjectREFR* veh = ResolveVehicleRef();
		float rayDist = 0, rayAdvance = 0;
		bool aimed = false;
		NiVector3 muzzle, rayDir;
		if (cam && veh) {
			float selfRadius = s_cfg.livingMount ? 120.0f : 400.0f;
			const float* cm = (const float*)(cam + 0x68);
			NiVector3 camPos = {cm[9], cm[10], cm[11]};
			rayDir = {cm[0], cm[3], cm[6]};
			UInt32 gfi = VehicleFilterInfo(veh, 6); //layer 6 projectile
			NiVector3 to = {camPos.x + rayDir.x * 100000.0f,
				camPos.y + rayDir.y * 100000.0f, camPos.z + rayDir.z * 100000.0f};
			//march past our own car and rider, ProbeRay already continues through the hull
			float t0 = 0;
			for (int i = 0; i < 6; i++) {
				NiVector3 s = {camPos.x + (to.x - camPos.x) * t0,
					camPos.y + (to.y - camPos.y) * t0, camPos.z + (to.z - camPos.z) * t0};
				float f = 1.0f;
				TESObjectREFR* own = nullptr;
				if (!ProbeRay(s.x, s.y, s.z, to.x, to.y, to.z, gfi, &f, nullptr, &own)) {
					t0 = 1.0f;
					break;
				}
				float hitT = t0 + (1.0f - t0) * f;
				bool ours = own && (own == (TESObjectREFR*)veh || own == (TESObjectREFR*)pc || (s_hkProxyID && own->refID == s_hkProxyID));
				//truck skeleton pieces resolve to no owner, anything anonymous or static
				//inside the vehicle bubble can only be our own bodywork
				if (!ours) {
					float hx = camPos.x + (to.x - camPos.x) * hitT - veh->position.x;
					float hy = camPos.y + (to.y - camPos.y) * hitT - veh->position.y;
					float hz = camPos.z + (to.z - camPos.z) * hitT - veh->position.z;
					if (hx * hx + hy * hy + hz * hz < selfRadius * selfRadius
						&& (!own || !own->IsActor()))
						ours = true;
				}
				if (ours) {
					t0 = hitT + 0.0005f;
					continue;
				}
				t0 = hitT;
				break;
			}
			rayDist = 100000.0f * t0;
			rayAdvance = rayDist > 340.0f ? 300.0f : rayDist - 40.0f;
			//never spawn inside the vehicle bubble, push the muzzle to the ray's exit point
			float pdx = veh->position.x - camPos.x, pdy = veh->position.y - camPos.y,
				  pdz = veh->position.z - camPos.z;
			float along = pdx * rayDir.x + pdy * rayDir.y + pdz * rayDir.z;
			float perp2 = pdx * pdx + pdy * pdy + pdz * pdz - along * along;
			if (perp2 < selfRadius * selfRadius) {
				float exitT = along + sqrtf(selfRadius * selfRadius - perp2);
				if (exitT + 10.0f > rayAdvance) rayAdvance = exitT + 10.0f;
			}
			if (rayAdvance > rayDist - 40.0f) rayAdvance = rayDist - 40.0f;
			if (rayAdvance < 50.0f) rayAdvance = 50.0f;
			muzzle = {camPos.x + rayDir.x * rayAdvance,
				camPos.y + rayDir.y * rayAdvance, camPos.z + rayDir.z * rayAdvance};
			aimed = true;
		}
		UInt32 firedPoseWeaponID = RiderGunMode() != HorseGunPose::kRiderNone
				&& HorseGunPose::SupportsWeapon(weap)
			? weap->refID
			: 0;
		WeaponFire::Options options;
		options.silenced = silenced;
		options.suppressed = suppressed;
		options.fired = [](unsigned weaponID) {
			HorseGunPose::Shot(weaponID);
		};
		options.firedWeaponID = firedPoseWeaponID;
		WeaponFire::Fire(pc, weap, aimed ? &muzzle : nullptr, aimed ? &rayDir : nullptr, options);
		if (steady) {
			weap->minSpread = savedMin;
			weap->spread = savedSpread;
		}
		s_dbFireTimer = weap->IsAutomatic() && weap->fireRate > 0.1f ? 1.0f / weap->fireRate : 0.1f;
		++s_dbShots;
		if (s_dbShots <= 3 || (s_dbShots % 25) == 0)
			Log("driveby: shot %u weap %08X auto %u steady %u aimed %d node %d dist %.0f adv %.0f org %.0f/%.0f/%.0f",
				s_dbShots, weap->refID, weap->IsAutomatic() ? 1 : 0, steady ? 1 : 0,
				aimed ? 1 : 0, fireNode ? 1 : 0, rayDist, rayAdvance,
				aimed ? muzzle.x : 0.0f, aimed ? muzzle.y : 0.0f, aimed ? muzzle.z : 0.0f);
	}

	void UpdateRunOver(TESObjectREFR* veh, float dt, RunOverMode mode)
	{
		if (!veh) return;
		//only the player's horse turns controller contact into trampling damage and knockdown
		if (mode == kRunOver_Mount && s_aiDriving) return;
		auto session = s_cur;
		UInt32 vehicleID = s_vehRefID, world = SpawnedActorWorld();
		bool ragdollOnly = mode == kRunOver_RagdollOnly;
		//a living mount trips actors through its own controller contacts like a car
		//does, it just never carries the armed ram bonus
		bool mount = mode == kRunOver_Mount;
		//a hull meets standing actors through the sweep, their proxies never add contacts to its body
		if (!mount) HkForwardSweep(veh, ragdollOnly);
		if (s_cur != session || s_vehRefID != vehicleID || SpawnedActorWorld() != world
			|| ResolveVehicleRef() != veh) return;
		//the cooldown table is shared between sessions, exactly one pass per frame decays it
		static UInt32 s_decayFrame = 0;
		UInt32 frame = DrivablesFrame();
		if (s_decayFrame != frame) {
			s_decayFrame = frame;
			RunOverPush::Update(dt);
			for (UInt32 i = 0; i < s_recentHitCount;) {
				s_recentHits[i].cooldown -= dt;
				if (s_recentHits[i].cooldown <= 0)
					s_recentHits[i] = s_recentHits[--s_recentHitCount];
				else i++;
			}
		}
		bool spiked = !ragdollOnly && !mount && HungParts::Spiked(s_vehRefID, s_cur->planarMotion.speed >= 0);
		bool armed = !ragdollOnly && !mount
			&& (spiked || Persist(s_vehRefID, s_cfg).tier >= s_cfg.weaponTier);
		float minSpd = ragdollOnly ? s_cfg.runOverMinSpeed * 0.5f
								   : (armed ? s_cfg.runOverMinSpeed * 0.5f : s_cfg.runOverMinSpeed);
		if (fabsf(s_cur->planarMotion.speed) < minSpd) return;
		Actor* vehicleActor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		UInt8* cc = vehicleActor ? GetCharCtrl(vehicleActor) : nullptr;
		UInt8** bodies = nullptr;
		int numBodies = 0;
		UInt32 hullHits[8];
		if (cc) {
			bodies = *(UInt8***)(cc + 0x3B4); //proxy pointCollector contactBodies data
			numBodies = *(int*)(cc + 0x3B8);
			if (!bodies || numBodies <= 0 || numBodies > 64) return;
		}
		//a hull has no controller, its contact listener names the actors it passed through this frame
		else if (ragdollOnly)
			numBodies = (int)HkBipedContactsThisFrame(hullHits, 8);
		else return;
		if (numBodies <= 0) return;

		//collect first, damage after: PushActorAway/damage may mutate the contact array mid-walk
		UInt32 victims[8];
		UInt32 numVictims = 0;
		UInt32 hulls[MountCharge::kMaxHulls];
		unsigned numHulls = 0;
		for (int i = 0; i < numBodies && numVictims < 8; i++) {
			TESObjectREFR* hit = nullptr;
			if (cc) {
				if (!bodies[i]) continue;
				hit = HkWorldObjGetParentRef(bodies[i]);
			} else {
				TESForm* form = LookupForm(hullHits[i]);
				if (form && form->IsActor()) hit = (TESObjectREFR*)form;
			}
			if (!hit || hit == veh) continue;
			if (mount && OneBody::IsHull(hit->refID)) {
				bool met = false;
				for (unsigned h = 0; h < numHulls; h++) met = met || hulls[h] == hit->refID;
				if (!met && numHulls < MountCharge::kMaxHulls) hulls[numHulls++] = hit->refID;
				continue;
			}
			if (!hit->IsActor()) continue;
			if (hit == PlayerCharacter::GetSingleton() && s_playerSession.driving) continue;
			if (IsCombatSurrogate(hit->refID)) continue;
			Actor* victim = (Actor*)hit;
			if (victim->GetDead() || !victim->baseProcess || RaceActorCollision::Ignores(vehicleID, victim)
				|| SeatOccupancy::IsSeatedOccupant(victim->refID)
				|| RideVehicleForDriver(victim->refID)) continue;
			bool recent = false;
			for (UInt32 r = 0; r < s_recentHitCount; r++)
				if (s_recentHits[r].refID == victim->refID) {
					recent = true;
					break;
				}
			if (recent || s_recentHitCount >= 16) continue; //table full = no hit, never per-frame damage
			s_recentHits[s_recentHitCount].refID = victim->refID;
			s_recentHits[s_recentHitCount].cooldown = s_cfg.runOverCooldown;
			s_recentHitCount++;
			victims[numVictims++] = victim->refID;
		}
		float hitSpeed = fabsf(s_cur->planarMotion.speed);
		float damageMinSpd = armed ? s_cfg.runOverDamageMinSpeed * 0.5f : s_cfg.runOverDamageMinSpeed;
		if (damageMinSpd < minSpd + 1.0f) damageMinSpd = minSpd + 1.0f;
		float dmg = !ragdollOnly && hitSpeed >= damageMinSpd
			? hitSpeed * s_cfg.runOverDamageMult + (armed ? s_cfg.ramDPS : 0)
			: 0;
		float travel = s_cur->planarMotion.speed >= 0 ? 1.0f : -1.0f;
		float forwardX = sinf(s_fAlpha) * travel, forwardY = cosf(s_fAlpha) * travel;
		bool fleshSoundPlayed = false;
		for (UInt32 v = 0; v < numVictims; v++) {
			//re-resolve both parties each round, a prior victim's OnHit/OnDeath may have torn either down
			TESObjectREFR* src = ResolveVehicleRef();
			if (!src) break;
			TESForm* form = LookupForm(victims[v]);
			if (!form || !form->IsActor()) continue;
			Actor* victim = (Actor*)form;
			if (!victim->baseProcess || victim->GetDead() || RaceActorCollision::Ignores(vehicleID, victim)
				|| SeatOccupancy::IsSeatedOccupant(victims[v]) || RideVehicleForDriver(victims[v])
				|| IsCombatSurrogate(victims[v])) continue;
			float victimMass = OrganicHits::ActorMass(victim);
			float launch = RunOverPush::LaunchSpeed(hitSpeed / 70.0f, s_cfg.mass, victimMass);
			bool ragdoll = ragdollOnly || hitSpeed >= damageMinSpd;
			Log("%s %08X (%s) dmg %.1f speed %.0f launch %.1f m/s %s",
				ragdollOnly ? "hopper hit" : mount ? "trampled"
												   : "ran over",
				victim->refID,
				victim->GetName(), dmg, s_cur->planarMotion.speed, launch, ragdoll ? "ragdoll" : "shove");
			bool vehicleVictim = IsRegisteredVehicleActor(victim);
			if (!s_aiDriving && !vehicleVictim) Records::RunOver(victim->refID);
			if (!vehicleVictim)
				OrganicHits::Hit(vehicleID, victimMass, hitSpeed / 70.0f, victim->position);
			if (!vehicleVictim) {
				if (VehicleImpact::Enabled()) {
					VehicleImpact::Contact organic;
					organic.refID = victim->refID;
					organic.baseFormID = victim->baseForm ? victim->baseForm->refID : 0;
					organic.isActor = true;
					organic.inwardSpeed = hitSpeed;
					organic.x = victim->position.x;
					organic.y = victim->position.y;
					organic.z = victim->position.z;
					VehicleImpact::SubmitContact(organic);
				} else if (!fleshSoundPlayed) {
					PlayRandomFromFolder("Data\\Sound\\fx\\drivables\\hitflesh\\", 1.0f);
					fleshSoundPlayed = true;
				}
			}
			//a rammed parked vehicle takes damage but is never knocked down: the push
			//queues a knock sequence the frozen rig cannot play (ai-thread crash in the
			//engine's stop-idle path) and fights the parked hold
			if (!vehicleVictim) {
				TESForm* base = victim->baseForm;
				float throwX = forwardX, throwY = forwardY;
				if (mount)
					MountChargePolicy::ThrowDirection(forwardX, forwardY, victim->position.x - src->position.x,
						victim->position.y - src->position.y, s_cfg.dynamicsHalfTrack, throwX, throwY);
				RunOverPush::Hit(victim, src, launch, throwX, throwY, ragdoll, !ragdollOnly && !mount, s_cfg);
				if (s_cur != session || s_vehRefID != vehicleID || SpawnedActorWorld() != world
					|| ResolveVehicleRef() != src) break;
				form = LookupForm(victims[v]);
				if (form != victim || !form->IsActor() || victim->baseForm != base
					|| victim->GetDead() || !victim->baseProcess || RaceActorCollision::Ignores(vehicleID, victim)) continue;
			}
			if (dmg > 0) victim->DamageHealthAndFatigue(dmg, 0,
				s_aiDriving && vehicleActor ? vehicleActor
											: (Actor*)PlayerCharacter::GetSingleton());
			if (s_cur != session || s_vehRefID != vehicleID || SpawnedActorWorld() != world
				|| ResolveVehicleRef() != src) break;
			form = LookupForm(victims[v]);
			if (!ragdollOnly && !vehicleVictim && form && form->IsActor()) {
				Actor* survivor = (Actor*)form;
				if (!survivor->GetDead() && survivor->baseProcess)
					ProvokeRider(survivor->refID, kCombatProxy_Ram);
			}
		}
		if (!numHulls || s_cur != session || s_vehRefID != vehicleID || SpawnedActorWorld() != world) return;
		MountCharge::Strike(ResolveVehicleRef(), hulls, numHulls, hitSpeed, forwardX, forwardY, s_cfg);
	}
}

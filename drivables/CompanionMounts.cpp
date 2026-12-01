#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameScript.h"
#include "nvse/PluginAPI.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/RideApi.h"
#include "drivables/RiderBrain.h"
#include "drivables/Racing.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/HorseOwnership.h"
#include "drivables/CompanionMountPolicy.h"
#include "drivables/CompanionMounts.h"
#include "drivables/RiderFitness.h"
#include "drivables/HorseWhistle.h"
#include "drivables/Log.h"

#include <cmath>

namespace Drivables::CompanionMounts
{
	constexpr UInt32 kRecordVersion = 1;
	constexpr UInt32 kCapacity = kMaxAiSessions;
	constexpr UInt32 kCleanupCapacity = kCapacity * 2;
	constexpr float kEndTimeout = 8.0f;

	struct Entry
	{
		UInt32 companion = 0;
		UInt32 horse = 0;
		UInt32 horseBase = 0;
		float retry = 0;
		float endTime = 0;
		SInt32 waitingVar = -1;
		UInt8 slot = 0;
		bool ending = false;
		bool tethered = false;
	};
	struct CleanupEntry
	{
		UInt32 refID = 0;
		UInt32 baseID = 0;
	};

	static Entry s_entries[kCapacity];
	static CleanupEntry s_cleanup[kCleanupCapacity];
	static UInt32 s_cleanupCount = 0;
	static UInt32 s_leader = 0;
	static UInt32 s_tetherLeader = 0;
	static UInt32 s_tetherPost = 0;
	static bool s_active = false;
	static bool s_restartAfterSave = false;
	static bool s_gatherNext = false;
	static bool s_gathering = false;
	static float s_gatherTime = 0;
	static UInt32 s_gatherLeader = 0;
	static CompanionMountPolicy::Trail s_trail;

	static void ClearTrail()
	{
		CompanionMountPolicy::ResetTrail(s_trail);
	}

	static void RecordTrail(TESObjectREFR* leader)
	{
		if (!leader || !std::isfinite(leader->position.x)
			|| !std::isfinite(leader->position.y)) {
			ClearTrail();
			return;
		}
		CompanionMountPolicy::RecordTrail(s_trail,
			leader->position.x, leader->position.y);
	}

	static Actor* ResolveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	static TESObjectREFR* ResolveHorse(const Entry& entry)
	{
		TESForm* form = entry.horse ? LookupForm(entry.horse) : nullptr;
		if (!form || !form->IsActor() || ((TESObjectREFR*)form)->IsDeleted()) return nullptr;
		TESObjectREFR* horse = (TESObjectREFR*)form;
		return horse->baseForm && horse->baseForm->refID == entry.horseBase ? horse : nullptr;
	}

	bool GetFollowTarget(float side, float back, FollowTarget& target)
	{
		target = FollowTarget();
		TESForm* form = s_active && s_leader ? LookupForm(s_leader) : nullptr;
		TESObjectREFR* leader = form && form->IsActor() ? (TESObjectREFR*)form : nullptr;
		if (!leader || !leader->parentCell || leader->IsDeleted()
			|| !std::isfinite(side) || !std::isfinite(back))
			return false;
		CompanionMountPolicy::Point point = CompanionMountPolicy::TrailFormation(
			s_trail, leader->position.x, leader->position.y,
			s_playerSession.heading, side, back, target.trail);
		target.x = point.x;
		target.y = point.y;
		target.velX = std::isfinite(s_playerSession.planarMotion.fvWX)
			? s_playerSession.planarMotion.fvWX * 70.0f : 0;
		target.velY = std::isfinite(s_playerSession.planarMotion.fvWY)
			? s_playerSession.planarMotion.fvWY * 70.0f : 0;
		target.valid = std::isfinite(target.x) && std::isfinite(target.y);
		return target.valid;
	}

	static TESActorBase* ModelOwner(TESActorBase* base)
	{
		for (UInt32 depth = 0; base && depth < 16; depth++) {
			TESForm* next = base->baseData.templateActor;
			if (!next || !(base->baseData.templateFlags & TESActorBaseData::kTemplFlag_UseModel)
				|| next->typeID == kFormType_TESLevCreature
				|| next->typeID == kFormType_TESLevCharacter || !next->IsActorBase())
				break;
			base = (TESActorBase*)next;
		}
		return base;
	}

	static SInt32 WaitingVariable(Actor* actor)
	{
		if (!actor) return -1;
		ExtraScript* extra = GetExtraType(&actor->extraDataList, ExtraScript);
		if (!extra || !extra->script) return -1;
		for (auto node = extra->script->varList.Head(); node; node = node->next) {
			VariableInfo* variable = node->data;
			if (variable && variable->name.m_data
				&& !_stricmp(variable->name.m_data, "Waiting"))
				return (SInt32)variable->idx;
		}
		return -1;
	}

	static bool WaitingAllowsRide(Actor* actor, SInt32 waitingVar)
	{
		if (waitingVar < 0) return true;
		if (!actor) return false;
		ExtraScript* extra = GetExtraType(&actor->extraDataList, ExtraScript);
		if (!extra || !extra->eventList || !extra->eventList->m_vars) return false;
		for (auto node = extra->eventList->m_vars->Head(); node; node = node->next)
			if (node->data && node->data->id == (UInt32)waitingVar)
				return node->data->data.num == 0.0;
		return false;
	}

	static bool Eligible(Actor* actor, SInt32 waitingVar)
	{
		if (!actor || actor == PlayerCharacter::GetSingleton() || !actor->isTeammate
			|| actor->GetDead() || actor->IsDeleted() || actor->GetDisabled()
			|| actor->GetRestrained() || actor->lifeState != Actor::kLifeState_Alive
			|| actor->GetHasKnockedState() || !WaitingAllowsRide(actor, waitingVar)
			|| !actor->baseForm
			|| actor->baseForm->typeID != kFormType_TESNPC)
			return false;
		TESActorBase* owner = ModelOwner((TESActorBase*)actor->baseForm);
		return owner && CompanionMountPolicy::HumanSkeleton(owner->model.GetModelPath());
	}

	static void RememberCleanup(UInt32 refID, UInt32 baseID)
	{
		if (!refID || !baseID) return;
		for (UInt32 i = 0; i < s_cleanupCount; i++)
			if (s_cleanup[i].refID == refID && s_cleanup[i].baseID == baseID) return;
		if (s_cleanupCount < kCleanupCapacity) s_cleanup[s_cleanupCount++] = { refID, baseID };
	}

	static void DeleteHorse(Entry& entry)
	{
		if (entry.tethered) ReleaseRideHorseTether(entry.horse);
		TESObjectREFR* horse = ResolveHorse(entry);
		if (horse) {
			RememberCleanup(entry.horse, entry.horseBase);
			SafeDeleteSpawnedRef(horse);
			Log("companion mount: horse %08X retired", entry.horse);
		}
		entry = Entry();
	}

	static bool StartEntryRide(Entry& entry, TESObjectREFR* horse, Actor* companion)
	{
		if (!horse || !companion) return false;
		UInt32 horseID = horse->refID;
		UInt32 companionID = companion->refID;
		RideRequest request;
		request.vehicle = horse;
		request.driver = companion;
		request.navMode = kNav_Wander;
		request.source = kRide_Companion;
		request.groupLeaderVehID = s_leader;
		request.groupSlot = entry.slot;
		CompanionMountPolicy::Point offset = CompanionMountPolicy::Formation(0, 0, 0, entry.slot);
		request.groupSide = offset.x;
		request.groupBack = -offset.y;
		const char* error = nullptr;
		if (!StartRide(request, &error)) {
			Log("companion mount: rider %08X could not mount %08X (%s)", companionID,
				horseID, error ? error : "unknown");
			return false;
		}
		Log("companion mount: rider %08X assigned horse %08X slot %u", companionID,
			horseID, entry.slot + 1);
		return true;
	}

	static void StopImmediate(Entry& entry)
	{
		if (!entry.horse) return;
		if (!entry.tethered) StopRideByVehicle(entry.horse, false);
		DeleteHorse(entry);
	}

	static void FinishDismount(Entry& entry)
	{
		if (s_tetherPost && TetherRideHorse(entry.horse, s_tetherPost)) {
			entry.ending = false;
			entry.endTime = 0;
			entry.retry = 0;
			entry.tethered = true;
			Log("companion mount: horse %08X tethered at post %08X",
				entry.horse, s_tetherPost);
			return;
		}
		DeleteHorse(entry);
	}

	static bool WantsMountedRide(Actor* companion, TESObjectREFR* horse, SInt32 waitingVar)
	{
		if (!Eligible(companion, waitingVar) || !horse
			|| companion->isInCombat || companion->combatTarget)
			return false;
		const Config* profile = ProfileForVehicle(horse);
		if (profile && RiderFitness::EntryRefusal(companion, horse, *profile)) return false;
		RiderBrain::Intent intent;
		if (!RiderBrain::Decide(companion, horse, true, intent)) return false;
		return intent.mode == RiderBrain::kFollow || intent.mode == RiderBrain::kTravel
			|| intent.mode == RiderBrain::kPatrol || intent.mode == RiderBrain::kWander;
	}

	void Begin(TESObjectREFR* playerHorse)
	{
		s_tetherLeader = 0;
		s_tetherPost = 0;
		for (auto& entry : s_entries) StopImmediate(entry);
		s_active = false;
		s_leader = 0;
		ClearTrail();
		s_gathering = false;
		if (!playerHorse || !playerHorse->baseForm || !playerHorse->parentCell
			|| playerHorse->parentCell->IsInterior() || Racing::Active()) {
			s_gatherNext = false;
			return;
		}
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		if (s_gatherNext) {
			s_gatherNext = false;
			s_gathering = true;
			s_gatherTime = 0;
			s_gatherLeader = playerHorse->refID;
			Log("companion mount: waiting for teammates to arrive");
			return;
		}
		UInt32 teammates[kCapacity] = {};
		SInt32 waitingVars[kCapacity] = {};
		UInt32 count = 0;
		for (auto it = player->teammates.Begin(); (bool)it && count < kCapacity; ++it) {
			TESObjectREFR* ref = it.Get();
			Actor* actor = ref && ref->IsActor() ? (Actor*)ref : nullptr;
			SInt32 waitingVar = WaitingVariable(actor);
			if (!Eligible(actor, waitingVar) || IsAiSessionDriver(actor->refID)
				|| ActorIsRiding(actor->refID)) continue;
			bool duplicate = false;
			for (UInt32 i = 0; i < count; i++)
				if (teammates[i] == actor->refID) { duplicate = true; break; }
			if (!duplicate) {
				teammates[count] = actor->refID;
				waitingVars[count++] = waitingVar;
			}
		}
		if (!count) return;
		s_leader = playerHorse->refID;
		RecordTrail(playerHorse);
		TESForm* horseBase = playerHorse->baseForm;
		UInt32 admitted = 0;
		for (UInt32 i = 0; i < count; i++) {
			Actor* companion = ResolveActor(teammates[i]);
			if (!Eligible(companion, waitingVars[i])) continue;
			TESForm* leaderForm = LookupForm(s_leader);
			playerHorse = leaderForm && leaderForm->GetIsReference()
				? (TESObjectREFR*)leaderForm : nullptr;
			if (!playerHorse || playerHorse->IsDeleted()) break;
			TESObjectREFR* horse = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*,
				UInt32, UInt32, UInt32, float))kAddr_PlaceAtMe)(playerHorse,
				horseBase, 1, 0, 0, 0);
			if (!horse || !horse->IsActor()) {
				if (horse) SafeDeleteSpawnedRef(horse);
				Log("companion mount: horse spawn failed for %08X", teammates[i]);
				continue;
			}
			Entry& entry = s_entries[i];
			entry.companion = teammates[i];
			entry.horse = horse->refID;
			entry.horseBase = horse->baseForm ? horse->baseForm->refID : 0;
			entry.waitingVar = waitingVars[i];
			entry.slot = (UInt8)i;
			companion = ResolveActor(entry.companion);
			horse = ResolveHorse(entry);
			leaderForm = LookupForm(s_leader);
			playerHorse = leaderForm && leaderForm->GetIsReference()
				? (TESObjectREFR*)leaderForm : nullptr;
			if (!Eligible(companion, entry.waitingVar)
				|| !horse || !playerHorse || playerHorse->IsDeleted()) {
				DeleteHorse(entry);
				continue;
			}
			CompanionMountPolicy::Point at = CompanionMountPolicy::Formation(
				playerHorse->position.x, playerHorse->position.y, s_playerSession.heading, i);
			MoveToRef(horse, playerHorse, at.x - playerHorse->position.x,
				at.y - playerHorse->position.y, 10.0f);
			horse = ResolveHorse(entry);
			if (!horse) {
				DeleteHorse(entry);
				continue;
			}
			SetAngleZ(horse, 0, 0, s_playerSession.heading);
			companion = ResolveActor(entry.companion);
			horse = ResolveHorse(entry);
			if (!Eligible(companion, entry.waitingVar) || !horse) {
				DeleteHorse(entry);
				continue;
			}
			if (!StartEntryRide(entry, horse, companion)) DeleteHorse(entry);
			else admitted++;
		}
		s_active = admitted != 0;
		if (!s_active) s_leader = 0;
		Log("companion mount: %u human teammate%s admitted", admitted,
			admitted == 1 ? "" : "s");
	}

	void End(bool graceful)
	{
		s_active = false;
		ClearTrail();
		s_restartAfterSave = false;
		s_gathering = false;
		s_gatherNext = false;
		if (!graceful) {
			s_tetherLeader = 0;
			s_tetherPost = 0;
		}
		for (auto& entry : s_entries) {
			if (!entry.horse) continue;
			if (entry.tethered) {
				if (!s_tetherPost) DeleteHorse(entry);
				continue;
			}
			if (graceful && entry.ending) continue;
			UInt32 state = RideStateForVehicle(entry.horse);
			if (!graceful) {
				StopImmediate(entry);
				continue;
			}
			if (state == kState_Pending) {
				if (s_tetherPost) {
					StopRideByVehicle(entry.horse, false);
					FinishDismount(entry);
				}
				else StopImmediate(entry);
				continue;
			}
			if (state == kState_None) {
				if (s_tetherPost) FinishDismount(entry);
				else StopImmediate(entry);
				continue;
			}
			if (RequestRideDismount(entry.horse)) {
				entry.ending = true;
				entry.endTime = 0;
			}
			else StopImmediate(entry);
		}
		s_leader = 0;
	}

	void Dismount(unsigned tetherPostRefID)
	{
		s_tetherLeader = s_leader;
		s_tetherPost = tetherPostRefID;
		End(true);
	}

	bool OwnsHorse(unsigned horseRefID)
	{
		if (!horseRefID) return false;
		for (const auto& entry : s_entries)
			if (entry.horse == horseRefID) return true;
		return false;
	}

	void LeaderUntethered(unsigned horseRefID, unsigned postRefID)
	{
		if (!horseRefID || horseRefID != s_tetherLeader
			|| !postRefID || postRefID != s_tetherPost)
			return;
		s_tetherLeader = 0;
		s_tetherPost = 0;
		for (auto& entry : s_entries)
			if (entry.tethered) DeleteHorse(entry);
	}

	static bool TeammatesGathered(TESObjectREFR* leader)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !leader) return false;
		for (auto it = player->teammates.Begin(); (bool)it; ++it) {
			TESObjectREFR* ref = it.Get();
			Actor* actor = ref && ref->IsActor() ? (Actor*)ref : nullptr;
			if (!Eligible(actor, WaitingVariable(actor))) continue;
			if (!HorseWhistleSameSpace(actor, leader) || !actor->parentCell->IsAttached()
				|| !actor->GetRefNiNode())
				return false;
		}
		return true;
	}

	void Update(float dt)
	{
		if (s_gathering) {
			s_gatherTime += dt;
			TESForm* form = LookupForm(s_gatherLeader);
			TESObjectREFR* leader = form && form->IsActor() ? (TESObjectREFR*)form : nullptr;
			if (!leader || !s_playerSession.driving || !s_playerSession.cfg.livingMount
				|| s_playerSession.vehRefID != s_gatherLeader || Racing::Active())
				s_gathering = false;
			else if (s_gatherTime >= CompanionMountPolicy::kTravelGatherSeconds
				|| TeammatesGathered(leader)) {
				Log("companion mount: teammates gathered after %.1fs", s_gatherTime);
				Begin(leader);
			}
		}
		if (s_restartAfterSave) {
			s_restartAfterSave = false;
			if (s_playerSession.driving && s_playerSession.cfg.livingMount && !Racing::Active()) {
				TESForm* form = LookupForm(s_playerSession.vehRefID);
				if (form && form->IsActor()) Begin((TESObjectREFR*)form);
			}
		}
		if (s_active && (Racing::Active() || !s_playerSession.driving
			|| !s_playerSession.cfg.livingMount || s_playerSession.vehRefID != s_leader))
			End(!Racing::Active());
		if (s_active) {
			TESForm* leaderForm = LookupForm(s_leader);
			TESObjectREFR* leader = leaderForm && leaderForm->IsActor()
				? (TESObjectREFR*)leaderForm : nullptr;
			RecordTrail(leader);
		}
		for (auto& entry : s_entries) {
			if (!entry.horse) continue;
			TESObjectREFR* horse = ResolveHorse(entry);
			Actor* companion = ResolveActor(entry.companion);
			if (entry.tethered) {
				if (!horse || !Eligible(companion, entry.waitingVar)
					|| !RideHorseTethered(entry.horse))
					DeleteHorse(entry);
				continue;
			}
			UInt32 state = RideStateForVehicle(entry.horse);
			if (entry.ending) {
				entry.endTime += dt;
				if (state == kState_None) FinishDismount(entry);
				else if (entry.endTime >= kEndTimeout) {
					StopRideByVehicle(entry.horse, false);
					FinishDismount(entry);
				}
				continue;
			}
			if (!horse || !Eligible(companion, entry.waitingVar)) {
				StopImmediate(entry);
				continue;
			}
			if (state == kState_None) {
				entry.retry -= dt;
				if (s_active && entry.retry <= 0
					&& WantsMountedRide(companion, horse, entry.waitingVar)) {
					entry.retry = 1.5f;
					StartEntryRide(entry, horse, companion);
				}
				continue;
			}
			VehicleSessionState* bank = SessionForVehicle(entry.horse);
			if (!bank || !IsAiBank(bank) || bank->rideSource != kRide_Companion) continue;
			TESForm* leaderForm = LookupForm(s_playerSession.vehRefID);
			TESObjectREFR* leader = leaderForm && leaderForm->IsActor()
				? (TESObjectREFR*)leaderForm : nullptr;
			if (!leader) continue;
			FollowTarget target;
			if (!GetFollowTarget(bank->navigation.groupSide, bank->navigation.groupBack, target)) continue;
			float dx = target.x - horse->position.x;
			float dy = target.y - horse->position.y;
			float gap = std::sqrt(dx * dx + dy * dy);
			float speedScale = HorseExperiencePolicy::Speed(
				HorseOwnership::Experience(s_playerSession.vehRefID)) * 1.12f;
			float catchupTop = CompanionMountPolicy::CatchupTopGU(s_playerSession.planarMotion.speed,
				bank->cfg.topSpeed * speedScale);
			bank->navigation.cruise = CompanionMountPolicy::CruiseMS(s_playerSession.planarMotion.speed,
				gap, catchupTop);
		}
		bool any = false;
		for (const auto& entry : s_entries) if (entry.horse) { any = true; break; }
		if (!any) {
			s_active = false;
			s_leader = 0;
		}
		UInt32 write = 0;
		for (UInt32 i = 0; i < s_cleanupCount; i++) {
			TESForm* form = LookupForm(s_cleanup[i].refID);
			if (form && form->GetIsReference()
				&& !((TESObjectREFR*)form)->IsDeleted()
				&& ((TESObjectREFR*)form)->baseForm
				&& ((TESObjectREFR*)form)->baseForm->refID == s_cleanup[i].baseID)
				s_cleanup[write++] = s_cleanup[i];
		}
		s_cleanupCount = write;
	}

	void ReleaseForTravel()
	{
		bool riding = s_active;
		for (auto& entry : s_entries) StopImmediate(entry);
		s_active = false;
		s_leader = 0;
		ClearTrail();
		s_tetherLeader = 0;
		s_tetherPost = 0;
		s_restartAfterSave = false;
		s_gathering = false;
		if (riding) Log("companion mount: transient riders released for gate travel");
	}

	void GatherBeforeBegin() { s_gatherNext = true; }

	void BeforeSave()
	{
		bool restart = s_active && s_playerSession.driving
			&& s_playerSession.cfg.livingMount && !Racing::Active();
		for (auto& entry : s_entries) StopImmediate(entry);
		s_active = false;
		s_leader = 0;
		ClearTrail();
		s_tetherLeader = 0;
		s_tetherPost = 0;
		s_restartAfterSave = restart;
		if (restart) Log("companion mount: transient riders released for save");
	}

	void Save(NVSESerializationInterface* ser)
	{
		CleanupEntry refs[kCleanupCapacity] = {};
		UInt32 count = 0;
		auto add = [&](UInt32 refID, UInt32 baseID) {
			if (!refID || !baseID || count == kCleanupCapacity) return;
			for (UInt32 i = 0; i < count; i++)
				if (refs[i].refID == refID && refs[i].baseID == baseID) return;
			refs[count++] = { refID, baseID };
		};
		for (const auto& entry : s_entries) add(entry.horse, entry.horseBase);
		for (UInt32 i = 0; i < s_cleanupCount; i++)
			add(s_cleanup[i].refID, s_cleanup[i].baseID);
		if (!count || !ser->OpenRecord('DCMH', kRecordVersion)) return;
		ser->WriteRecord32(count);
		for (UInt32 i = 0; i < count; i++) {
			ser->WriteRecord32(refs[i].refID);
			ser->WriteRecord32(refs[i].baseID);
		}
	}

	void PrepareLoad()
	{
		s_cleanupCount = 0;
	}

	bool Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (version != kRecordVersion || length < sizeof(UInt32)) return false;
		UInt32 count = ser->ReadRecord32();
		UInt32 available = (length - sizeof(UInt32)) / (sizeof(UInt32) * 2);
		if (count > available) count = available;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 savedRef = ser->ReadRecord32();
			UInt32 savedBase = ser->ReadRecord32();
			UInt32 resolvedRef = 0, resolvedBase = 0;
			if (ser->ResolveRefID(savedRef, &resolvedRef)) {
				if (!ser->ResolveRefID(savedBase, &resolvedBase)) resolvedBase = savedBase;
				RememberCleanup(resolvedRef, resolvedBase);
			}
		}
		return true;
	}

	void OnPostLoad(bool)
	{
		for (UInt32 i = 0; i < s_cleanupCount; i++) {
			TESForm* form = LookupForm(s_cleanup[i].refID);
			TESObjectREFR* horse = form && form->IsActor() ? (TESObjectREFR*)form : nullptr;
			if (horse && horse->baseForm && horse->baseForm->refID == s_cleanup[i].baseID)
				SafeDeleteSpawnedRef(horse);
		}
		if (s_cleanupCount) Log("companion mount: retired %u saved temporary horse%s",
			s_cleanupCount, s_cleanupCount == 1 ? "" : "s");
		s_cleanupCount = 0;
	}

	void OnWorldReset()
	{
		for (auto& entry : s_entries) StopImmediate(entry);
		s_cleanupCount = 0;
		s_leader = 0;
		s_tetherLeader = 0;
		s_tetherPost = 0;
		s_active = false;
		s_restartAfterSave = false;
		s_gathering = false;
		s_gatherNext = false;
		ClearTrail();
	}
}

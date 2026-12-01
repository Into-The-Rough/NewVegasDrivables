#include "audio/ContextActionAudio.h"
#include "nvse/GameAPI.h"
#include "RideControls.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "HorseCareAccess.h"
#include "HorseCommandRuntime.h"
#include "../src/HorseIntroduction.h"
#include "HorsePetting.h"
#include "HorseCoat.h"
#include "HorseCoatPolicy.h"
#include "HorseWhistle.h"
#include "HorseOwnership.h"
#include "HorseMount.h"
#include "HorseTethers.h"
#include "Trailer.h"
#include "HorsePetApproach.h"
#include "HorseStaminaRuntime.h"
#include "HorseStimpak.h"
#include "RiderFitness.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceRuntime.h"
#include "SceneApi.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "MountInput.h"
#include "RideContinuation.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace Drivables
{
	constexpr UInt32 kHorseCommandHoldMS = 350;
	constexpr float kHorseFollowStartDistance = 320.0f;
	constexpr float kHorseFollowStopDistance = 210.0f;
	constexpr float kHorseCommandUpdateSeconds = 0.25f;
	constexpr float kHorseWaitSafeSeconds = 6.0f;
	constexpr float kHorseFeedHealth = 70.0f;
	constexpr float kHorseFeedStamina = 35.0f;
	constexpr int kHorseContainerModeTeammate = 3;
	constexpr char kHorseFeedEditorID[] = "DrvHorseFeed";

	struct PendingHorseActivation
	{
		UInt32 horseRefID = 0;
		UInt32 started = 0;
	};

	struct HorseFollowState
	{
		UInt32 horseRefID = 0;
		TESPackage* package = nullptr;
		UInt32 packageFormID = 0;
		bool busyLogged = false;
		bool unavailableLogged = false;
	};

	struct HorseWaitState
	{
		UInt8 savedLifeState = Actor::kLifeState_Alive;
		bool ownsRestraint = false;
		float safeDelay = 0;
	};

	struct HorseFeedingState
	{
		UInt32 horseRefID = 0;
		float remaining = 0;
	};

	static PendingHorseActivation s_pendingHorseActivation;
	static HorseFollowState s_horseFollow;
	static std::map<UInt32, HorseWaitState> s_waitingHorses;
	static HorseFeedingState s_horseFeeding;
	static float s_horseCommandTimer = 0;
	static bool s_horseFeedMissingLogged = false;

	static TESForm* HorseFeedForm()
	{
		TESForm* form = ((TESForm*(__cdecl*)(const char*))0x483A00)(kHorseFeedEditorID);
		if (!form || form->typeID != kFormType_TESObjectMISC) {
			if (!s_horseFeedMissingLogged) {
				s_horseFeedMissingLogged = true;
				Log("horse feed: %s item unavailable", kHorseFeedEditorID);
			}
			return nullptr;
		}
		s_horseFeedMissingLogged = false;
		return form;
	}

	bool HorseCommandCanUseInventory(Actor* horse)
	{
		return horse && horse->parentCell && horse->GetRefNiNode()
			&& !horse->IsDeleted() && !horse->GetDead()
			&& !AnySessionDriving(horse->refID)
			&& !LivingMountHostile(horse) && !horse->IsInCombat(false);
	}

	static bool HorseNeedsFeed(Actor* horse, float stamina)
	{
		if (!horse) return false;
		float maximum = VehicleBaseHealth(horse);
		float health = VehicleCurrentHealth(horse);
		return (maximum > 0 && health < maximum - 0.5f)
			|| (HorseCareStaminaEnabled() && stamina < kHorseStaminaCapacity - 0.5f);
	}

	static bool OwnsHorseFollowPackage(Actor* horse)
	{
		if (!horse || !horse->baseProcess || horse->baseProcess->processLevel > 1
			|| !s_horseFollow.package) return false;
		TESPackage* package = horse->baseProcess->GetInterruptPackage();
		return package == s_horseFollow.package
			&& package->refID == s_horseFollow.packageFormID;
	}

	void ClearHorseFollowPackage(bool stopPackage, const char* reason)
	{
		if (!s_horseFollow.horseRefID) return;
		UInt32 refID = s_horseFollow.horseRefID;
		Actor* horse = ResolveWhistleHorse(refID);
		bool stopped = stopPackage && OwnsHorseFollowPackage(horse);
		s_horseFollow = HorseFollowState();
		if (stopped) horse->baseProcess->StopInterruptPackage();
		Log("horse follow: cleared %08X reason %s package %s", refID,
			reason ? reason : "unknown", stopped ? "stopped" : "untouched");
	}

	void SuspendHorseFollowForWhistle(UInt32 refID)
	{
		if (s_horseFollow.horseRefID == refID)
			ClearHorseFollowPackage(true, "whistle");
	}

	static bool StartHorseFollowPackage(Actor* horse, PlayerCharacter* player)
	{
		if (!horse || !player || !horse->baseProcess
			|| horse->baseProcess->processLevel != 0 || !horse->GetRefNiNode())
			return false;
		TESPackage* current = horse->baseProcess->GetInterruptPackage();
		if (current) {
			if (!s_horseFollow.busyLogged) {
				s_horseFollow.busyLogged = true;
				Log("horse follow: ref %08X waiting for interrupt package %08X type %u",
					horse->refID, current->refID, current->type);
			}
			return false;
		}
		UInt32 flags = kPackageFlag_AllowSwimming | kPackageFlag_AllowFalls
			| kPackageFlag_AlwaysRun;
		UInt32 refID = horse->refID;
		BackUpPackage* created = horse->AddBackUpPackage(player, nullptr, flags);
		horse = ResolveWhistleHorse(refID);
		TESPackage* package = horse && horse->baseProcess
			&& horse->baseProcess->processLevel == 0
			? horse->baseProcess->GetInterruptPackage() : nullptr;
		if (!created || package != created) {
			Log("horse follow: ref %08X rejected travel package created %p current %p",
				horse ? horse->refID : 0, created, package);
			return false;
		}
		s_horseFollow.horseRefID = horse->refID;
		s_horseFollow.package = package;
		s_horseFollow.packageFormID = package->refID;
		s_horseFollow.busyLogged = false;
		Log("horse follow: ref %08X package %08X targeting player",
			horse->refID, package->refID);
		return true;
	}

	static void ReleaseHorseWait(UInt32 refID, bool threat, bool restore)
	{
		auto found = s_waitingHorses.find(refID);
		if (found == s_waitingHorses.end()) return;
		Actor* horse = ResolveWhistleHorse(refID);
		HorseWaitState& state = found->second;
		if (restore && state.ownsRestraint && horse && !horse->IsDeleted()
			&& !horse->GetDead() && !HorseIsTethered(horse)
			&& !AnySessionDriving(refID)
			&& horse->lifeState == Actor::kLifeState_Restrained)
			SetVehicleLifeState(horse, state.savedLifeState);
		state.ownsRestraint = false;
		if (threat) state.safeDelay = kHorseWaitSafeSeconds;
	}

	void ReleaseHorseWaitForInteraction(UInt32 refID)
	{
		ReleaseHorseWait(refID, false, true);
	}

	bool HorseWaitOwnsRestraint(UInt32 refID)
	{
		auto found = s_waitingHorses.find(refID);
		return found != s_waitingHorses.end() && found->second.ownsRestraint
			&& HorseOwnership::GetCommand(refID) == HorseOwnership::kCommandWait;
	}

	bool HorseActivationPending(UInt32 refID)
	{
		return refID && s_pendingHorseActivation.horseRefID == refID;
	}

	bool HorseInteractionActive(UInt32 refID)
	{
		return refID && (s_pendingHorseActivation.horseRefID == refID
			|| HorseCareMounting(refID) || HorseWhistleRefID() == refID || AnySessionDriving(refID)
			|| s_horseFeeding.horseRefID == refID || HorsePettingActive(refID));
	}

	void ReleaseHorseWaitForThreat(UInt32 refID)
	{
		ReleaseHorseWait(refID, true, true);
	}

	void EraseHorseWait(UInt32 refID, bool restore)
	{
		ReleaseHorseWait(refID, false, restore);
		s_waitingHorses.erase(refID);
	}

	void StopHorseFeeding(bool stopAnimation, const char* reason)
	{
		if (!s_horseFeeding.horseRefID) return;
		UInt32 refID = s_horseFeeding.horseRefID;
		Actor* horse = ResolveWhistleHorse(refID);
		if (stopAnimation && horse) HorseMount::StopFeedIdle(horse);
		s_horseFeeding = HorseFeedingState();
		Log("horse feed: finished %08X reason %s", refID,
			reason ? reason : "unknown");
	}

	static void UpdateHorseFeeding(float elapsed)
	{
		if (!s_horseFeeding.horseRefID) return;
		Actor* horse = ResolveWhistleHorse(s_horseFeeding.horseRefID);
		if (!horse || horse->IsDeleted() || horse->GetDead()) {
			StopHorseFeeding(false, "horse-unavailable");
			return;
		}
		if (LivingMountHostile(horse) || horse->IsInCombat(false)
			|| AnySessionDriving(horse->refID)
			|| HorseWhistleRefID() == horse->refID) {
			StopHorseFeeding(true, "interrupted");
			return;
		}
		s_horseFeeding.remaining -= elapsed;
		if (s_horseFeeding.remaining <= 0)
			StopHorseFeeding(true, "completed");
	}

	static void UpdateWaitingHorses(float elapsed)
	{
		for (auto it = s_waitingHorses.begin(); it != s_waitingHorses.end();) {
			UInt32 refID = it->first;
			HorseWaitState& state = it->second;
			if (HorseOwnership::GetCommand(refID) != HorseOwnership::kCommandWait) {
				ReleaseHorseWait(refID, false, true);
				it = s_waitingHorses.erase(it);
				continue;
			}
			Actor* horse = ResolveWhistleHorse(refID);
			if (!horse) {
				++it;
				continue;
			}
			if (horse->IsDeleted() || horse->GetDead()) {
				if (horse->IsDeleted()) HorseOwnership::Forget(refID);
				else HorseOwnership::OnHorseDeath(refID);
				it = s_waitingHorses.erase(it);
				continue;
			}
			bool interaction = HorseInteractionActive(refID);
			if (interaction || HorseIsTethered(horse)) {
				ReleaseHorseWait(refID, false, !AnySessionDriving(refID));
				++it;
				continue;
			}
			if (LivingMountHostile(horse) || horse->IsInCombat(false)) {
				ReleaseHorseWait(refID, true, true);
				++it;
				continue;
			}
			if (state.safeDelay > 0) {
				state.safeDelay -= elapsed;
				++it;
				continue;
			}
			if (state.ownsRestraint
				&& horse->lifeState != Actor::kLifeState_Restrained)
				state.ownsRestraint = false;
			if (!state.ownsRestraint && horse->lifeState == Actor::kLifeState_Alive) {
				state.savedLifeState = horse->lifeState;
				SetVehicleLifeState(horse, Actor::kLifeState_Restrained);
				state.ownsRestraint = true;
				Log("horse wait: holding ref %08X", refID);
			}
			++it;
		}
	}

	static void UpdateFollowingHorse()
	{
		UInt32 desired = HorseOwnership::FollowingHorseRefID();
		if (s_horseFollow.horseRefID && s_horseFollow.horseRefID != desired)
			ClearHorseFollowPackage(true, "command-changed");
		if (!desired) return;
		if (s_horseFeeding.horseRefID == desired || HorsePettingActive(desired)) {
			if (s_horseFollow.horseRefID == desired) {
				Actor* feeding = ResolveWhistleHorse(desired);
				if (OwnsHorseFollowPackage(feeding))
					ClearHorseFollowPackage(true, "feeding");
			}
			return;
		}
		if (!s_horseFollow.horseRefID) s_horseFollow.horseRefID = desired;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		Actor* horse = ResolveWhistleHorse(desired);
		if (!horse) {
			if (!s_horseFollow.unavailableLogged) {
				s_horseFollow.unavailableLogged = true;
				Log("horse follow: ref %08X is not loaded", desired);
			}
			return;
		}
		s_horseFollow.unavailableLogged = false;
		if (horse->IsDeleted() || horse->GetDead()) {
			if (horse->IsDeleted()) HorseOwnership::Forget(desired);
			else HorseOwnership::OnHorseDeath(desired);
			ClearHorseFollowPackage(false, "horse-unavailable");
			return;
		}
		if (!HorseWhistlePlayerOutdoors(player) || HorseIsTethered(horse)
			|| AnySessionDriving(desired) || LivingMountHostile(horse)
			|| horse->IsInCombat(false)) {
			if (OwnsHorseFollowPackage(horse))
				ClearHorseFollowPackage(true, "suspended");
			return;
		}
		if (HorseWhistleRefID() == desired) return;
		if (!HorseWhistleSameSpace(player, horse)) {
			if (OwnsHorseFollowPackage(horse))
				ClearHorseFollowPackage(true, "different-space");
			return;
		}
		float distance = HorseWhistleDistance(player, horse);
		if (!std::isfinite(distance)) return;
		if (distance <= kHorseFollowStopDistance) {
			if (OwnsHorseFollowPackage(horse))
				ClearHorseFollowPackage(true, "near-player");
			return;
		}
		if (OwnsHorseFollowPackage(horse)) return;
		if (horse->baseProcess && horse->baseProcess->processLevel <= 1
			&& horse->baseProcess->GetInterruptPackage()) {
			if (!s_horseFollow.busyLogged) {
				s_horseFollow.busyLogged = true;
				TESPackage* package = horse->baseProcess->GetInterruptPackage();
				Log("horse follow: ref %08X busy with package %08X type %u",
					desired, package->refID, package->type);
			}
			return;
		}
		if (distance >= kHorseFollowStartDistance)
			StartHorseFollowPackage(horse, player);
	}

	static void UpdateHorseTemperament(UInt32 refID)
	{
		if (!HorseOwnership::IsStabled(refID)) return;
		Actor* horse = ResolveWhistleHorse(refID);
		if (!horse || horse->GetDead() || horse->IsDeleted() || horse->IsInCombat(false)) return;
		auto experience = HorseOwnership::Experience(refID);
		UInt32 confidence = (experience.nerve + 1) / 2;
		float current = horse->avOwner.GetActorValue(kAVCode_Confidence);
		if (current >= 0 && current < static_cast<float>(confidence))
			horse->SetActorValueInt(kAVCode_Confidence, confidence);
	}

	void UpdateHorseCommands(float dt, InterfaceManager* ui)
	{
		HorseAffinity::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !HorseCommandMenu::IsOpen() && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		if (!ui || ui->currentMode != 1 || HorseCommandMenu::IsOpen()) return;
		s_horseCommandTimer += dt;
		if (s_horseCommandTimer < kHorseCommandUpdateSeconds) return;
		float elapsed = s_horseCommandTimer;
		s_horseCommandTimer = 0;
		UInt32 movingHorse = HorseCareMovingHorse();
		UpdateHorseTemperament(HorseOwnership::ActiveHorseRefID());
		if (movingHorse && movingHorse != HorseOwnership::ActiveHorseRefID())
			UpdateHorseTemperament(movingHorse);
		UpdateHorseFeeding(elapsed);
		UpdateWaitingHorses(elapsed);
		UpdateFollowingHorse();
	}

	void RebuildHorseCommandRuntime()
	{
		StopHorseFeeding(true, "rebuild");
		ClearHorseFollowPackage(true, "rebuild");
		for (auto& row : s_waitingHorses)
			ReleaseHorseWait(row.first, false, true);
		s_waitingHorses.clear();
		UInt32 count = HorseOwnership::StableHorseCount();
		std::vector<HorseOwnership::StableHorseInfo> horses(count);
		UInt32 loaded = count
			? HorseOwnership::GetStableHorses(horses.data(), count) : 0;
		for (UInt32 i = 0; i < loaded; i++) {
			if (horses[i].command != HorseOwnership::kCommandWait) continue;
			HorseWaitState state;
			Actor* horse = ResolveWhistleHorse(horses[i].name.refID);
			if (horse && horse->lifeState == Actor::kLifeState_Restrained
				&& !HorseIsTethered(horse) && !AnySessionDriving(horse->refID)) {
				state.savedLifeState = Actor::kLifeState_Alive;
				state.ownsRestraint = true;
			}
			s_waitingHorses[horses[i].name.refID] = state;
		}
		s_horseCommandTimer = kHorseCommandUpdateSeconds;
		Log("horse command: rebuilt %u waiting, following %08X",
			(UInt32)s_waitingHorses.size(), HorseOwnership::FollowingHorseRefID());
	}

	void ResetHorseCommandRuntime()
	{
		StopHorseFeeding(true, "world-reset");
		ClearHorseFollowPackage(true, "world-reset");
		for (auto& row : s_waitingHorses)
			ReleaseHorseWait(row.first, false, true);
		s_waitingHorses.clear();
		s_pendingHorseActivation = PendingHorseActivation();
		s_horseCommandTimer = 0;
		HorseCommandMenu::Reset();
	}

	static bool HorseCommandInputHeld()
	{
		return RideControls::ControlHeld(eCtrlID_Activate);
	}

	static bool UseHorseFeed(Actor* horse)
	{
		static bool busy = false;
		if (busy) return false;
		busy = true;
		struct Guard { bool& busy; ~Guard() { busy = false; } } guard { busy };
		if (!HorseCommandCanUseInventory(horse)) {
			CornerMessage("This horse cannot be fed right now.");
			return false;
		}
		TESForm* feed = HorseFeedForm();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!feed || !player || RefItemCount(player, feed) <= 0) {
			CornerMessage("You have no Horse Feed.");
			return false;
		}
		float staminaBefore = HorseCareRestingStamina(horse);
		if (!HorseNeedsFeed(horse, staminaBefore)) {
			CornerMessage("Health and stamina are already full.");
			return false;
		}
		SInt32 countBefore = RefItemCount(player, feed);
		UInt32 horseID = horse->refID, feedID = feed->refID;
		auto horseLease = RideContinuation::Capture(horse);
		auto playerLease = RideContinuation::Capture(player);
		auto current = [&]() {
			return RideContinuation::Current(horseLease) && RideContinuation::Current(playerLease)
				&& LookupForm(feedID) == feed && !horse->IsDeleted() && !horse->GetDead();
		};
		auto affinityToken = HorseAffinity::BeginCare(horseID, HorseAffinity::Care::Feed);
		RefRemoveItem(player, feed, 1);
		if (!current()) { HorseAffinity::CompleteCare(horseID, affinityToken, false); return false; }
		if (RefItemCount(player, feed) != countBefore - 1) {
			HorseAffinity::CompleteCare(horse->refID, affinityToken, false);
			Log("horse feed: item removal failed for %08X count %d",
				horse->refID, countBefore);
			CornerMessage("Horse Feed could not be used.");
			return false;
		}
		float maximumHealth = VehicleBaseHealth(horse);
		float healthBefore = VehicleCurrentHealth(horse);
		if (std::isfinite(maximumHealth) && std::isfinite(healthBefore)
			&& maximumHealth > healthBefore) {
			float amount = maximumHealth - healthBefore;
			if (amount > kHorseFeedHealth) amount = kHorseFeedHealth;
			horse->DamageActorValue(kAVCode_Health, amount, nullptr);
			if (!current()) { HorseAffinity::CompleteCare(horseID, affinityToken, false); return false; }
		}
		float staminaAfter = HorseCareFeedStamina(horse, kHorseFeedStamina);
		if (!current()) { HorseAffinity::CompleteCare(horseID, affinityToken, false); return false; }
		float healthAfter = VehicleCurrentHealth(horse);
		HorseAffinity::CompleteCare(horse->refID, affinityToken, true,
			(std::isfinite(healthBefore) && std::isfinite(healthAfter) && healthAfter > healthBefore)
			|| (std::isfinite(staminaBefore) && std::isfinite(staminaAfter) && staminaAfter > staminaBefore));
		ReleaseHorseWaitForInteraction(horse->refID);
		if (!current()) return true;
		if (s_horseFollow.horseRefID == horse->refID)
			ClearHorseFollowPackage(true, "feeding");
		if (!current()) return true;
		if (s_horseFeeding.horseRefID)
			StopHorseFeeding(true, "new-feed");
		if (!current()) return true;
		bool playing = HorseMount::PlayFeedIdle(horse);
		if (!current()) return true;
		if (playing) {
			s_horseFeeding.horseRefID = horse->refID;
			s_horseFeeding.remaining = HorseMount::FeedIdleSeconds();
		}
		const char* name = HorseOwnership::DisplayName(horse);
		if (!name || !*name) name = "Horse";
		char message[160];
		if (HorseCareStaminaEnabled())
			sprintf_s(message, "%s fed. Health %.0f / %.0f | Stamina %.0f%%",
				name, healthAfter, maximumHealth,
				staminaAfter / kHorseStaminaCapacity * 100.0f);
		else sprintf_s(message, "%s fed. Health %.0f / %.0f",
			name, healthAfter, maximumHealth);
		Log("horse feed: %08X health %.1f->%.1f/%.1f stamina %.1f->%.1f item %d->%d",
			horse->refID, healthBefore, healthAfter, maximumHealth,
			staminaBefore, staminaAfter, countBefore, RefItemCount(player, feed));
		CornerMessage(message);
		if (current()) ContextActionAudio::Play(horseID, ContextActionAudio::Cue::Feed);
		return true;
	}

	static bool OpenHorseSaddlebags(Actor* horse)
	{
		if (!HorseCommandCanUseInventory(horse)) {
			CornerMessage("The saddlebags are unavailable right now.");
			return false;
		}
		UInt32 horseID = horse->refID;
		auto continuation = RideContinuation::Capture(horse);
		ReleaseHorseWaitForInteraction(horseID);
		if (!RideContinuation::Current(continuation)) return false;
		if (s_horseFollow.horseRefID == horseID)
			ClearHorseFollowPackage(true, "saddlebags");
		if (!RideContinuation::Current(continuation)) return false;
		Log("horse wheel: opening saddlebags for %08X", horse->refID);
		int opened = ((int(__cdecl*)(TESObjectREFR*, int))0x704ED0)(
			horse, kHorseContainerModeTeammate);
		if (!opened) CornerMessage("The saddlebags could not be opened.");
		Log("horse wheel: saddlebags for %08X %s", horseID,
			opened ? "opened" : "failed");
		if (opened && RideContinuation::Current(continuation))
			ContextActionAudio::Play(horseID, ContextActionAudio::Cue::Saddlebags);
		return opened != 0;
	}

	void ProcessHorseCommandAction(InterfaceManager* ui)
	{
		if (!ui || ui->currentMode != 1 || HorseCommandMenu::IsOpen()) return;
		HorseCommandMenu::Action action;
		UInt32 refID = 0;
		if (!HorseCommandMenu::TakeAction(action, refID)) return;
		//a horse wheel drops its cart, a car wheel its trailer
		if (action == HorseCommandMenu::kActionUnhitch && Trailer::Unhitch(refID)) return;
		if (action >= HorseCommandMenu::kActionVehicleClose) {
			HandleVehicleCommandAction(action, refID);
			return;
		}
		HorseOwnership::StableHorseInfo info;
		if (!HorseOwnership::GetHorseInfo(refID, info) || !info.stabled
			|| info.dead || info.hostile) {
			Log("horse wheel: discarded action %u for %08X", (UInt32)action, refID);
			return;
		}
		Actor* horse = ResolveWhistleHorse(refID);
		if (action == HorseCommandMenu::kActionPet) {
			BeginHorsePetting(horse);
			return;
		}
		auto continuation = RideContinuation::Capture(horse);
		if (HorsePettingRefID()) StopHorsePetting(false, "new-command");
		if (!RideContinuation::Current(continuation)) return;
		if (action == HorseCommandMenu::kActionFeed) {
			UseHorseFeed(horse);
			return;
		}
		if (action == HorseCommandMenu::kActionStimpak) {
			if (HorseCommandCanUseInventory(horse)) HorseStimpak::Use(horse);
			else CornerMessage("This horse cannot be treated right now.");
			return;
		}
		if (action == HorseCommandMenu::kActionInventory) {
			OpenHorseSaddlebags(horse);
			return;
		}
		if (action == HorseCommandMenu::kActionRide) {
			BeginHorseCommandMount(refID);
			return;
		}
		if (action == HorseCommandMenu::kActionMakeActive) {
			if (HorseOwnership::SetActiveHorse(refID))
				WhistleHorseMessage(horse, "is now your active horse.");
			return;
		}
		if (action == HorseCommandMenu::kActionUntether) {
			if (horse) HorseTethers::Release(horse);
			return;
		}
		if (action == HorseCommandMenu::kActionFollow) {
			UInt32 previous = HorseOwnership::FollowingHorseRefID();
			ReleaseHorseWaitForInteraction(refID);
			if (horse && HorseIsTethered(horse)) HorseTethers::Release(horse);
			if (HorseWhistleRefID() == refID)
				ClearHorseWhistle(true, "follow-command");
			if (!HorseOwnership::SetCommand(refID, HorseOwnership::kCommandFollow)) return;
			if (previous && previous != refID)
				s_waitingHorses[previous] = HorseWaitState();
			if (s_horseFollow.horseRefID && s_horseFollow.horseRefID != refID)
				ClearHorseFollowPackage(true, "new-follower");
			s_horseFollow.horseRefID = refID;
			s_horseCommandTimer = kHorseCommandUpdateSeconds;
			if (!RideContinuation::Current(continuation)) return;
			WhistleHorseMessage(horse, "will follow you.");
			if (RideContinuation::Current(continuation)) ContextActionAudio::Acknowledge(refID);
			return;
		}
		if (action == HorseCommandMenu::kActionWait) {
			if (!HorseOwnership::SetCommand(refID, HorseOwnership::kCommandWait)) return;
			if (s_horseFollow.horseRefID == refID)
				ClearHorseFollowPackage(true, "wait-command");
			s_waitingHorses[refID] = HorseWaitState();
			s_horseCommandTimer = kHorseCommandUpdateSeconds;
			if (!RideContinuation::Current(continuation)) return;
			WhistleHorseMessage(horse, "will wait here.");
			if (RideContinuation::Current(continuation)) ContextActionAudio::Acknowledge(refID);
		}
	}

	bool QueueHorseCommandActivation(Actor* horse)
	{
		if (!horse || !HorseCommandMenu::Available()
			|| !HorseOwnership::IsStabled(horse->refID)) return false;
		if (s_pendingHorseActivation.horseRefID == horse->refID) return true;
		ReleaseHorseWaitForInteraction(horse->refID);
		s_pendingHorseActivation.horseRefID = horse->refID;
		s_pendingHorseActivation.started = GetTickCount();
		Log("horse wheel: activation pending %08X", horse->refID);
		return true;
	}

	void UpdatePendingHorseActivation(InterfaceManager* ui)
	{
		if (!s_pendingHorseActivation.horseRefID) return;
		if (!ui || ui->currentMode != 1 || ConfigMenu::IsOpen()
			|| ConsoleIsOpen() || HorseCareDriving() || HorseCareMounting()) {
			Log("horse wheel: activation %08X cancelled by state",
				s_pendingHorseActivation.horseRefID);
			s_pendingHorseActivation = PendingHorseActivation();
			return;
		}
		UInt32 refID = s_pendingHorseActivation.horseRefID;
		if (!HorseCommandInputHeld()) {
			s_pendingHorseActivation = PendingHorseActivation();
			BeginHorseCommandMount(refID);
			return;
		}
		if (GetTickCount() - s_pendingHorseActivation.started < kHorseCommandHoldMS)
			return;
		HorseOwnership::StableHorseInfo info;
		Actor* horse = ResolveWhistleHorse(refID);
		if (!horse || !HorseOwnership::GetHorseInfo(refID, info) || !info.stabled
			|| info.dead || info.hostile) {
			s_pendingHorseActivation = PendingHorseActivation();
			Log("horse wheel: activation %08X expired", refID);
			return;
		}
		HorseCommandMenu::View view;
		view.refID = refID;
		strncpy_s(view.name, info.name.displayName, _TRUNCATE);
		view.active = info.active;
		view.following = info.command == HorseOwnership::kCommandFollow;
		view.waiting = info.command == HorseOwnership::kCommandWait;
		view.tethered = HorseIsTethered(horse);
		view.trailerHitched = Trailer::IsHitched(refID);
		view.canFeed = HorseCommandCanUseInventory(horse);
		view.canInventory = view.canFeed;
		const char* petReason = HorsePettingReason(horse);
		view.canPet = petReason == nullptr;
		view.brushing = HorseCoat::Dirt(refID) >= HorseCoatPolicy::kBrushMinimum;
		strncpy_s(view.petContext, petReason ? petReason : view.brushing
			? "Brush dust from your horse's coat and build trust."
			: "Stroke your horse's neck and build trust.", _TRUNCATE);
		const auto& experience = info.experience;
		sprintf_s(view.traits, "Speed %u/5 | Endurance %u/5 | Nerve %u/5",
			experience.speed, experience.endurance, experience.nerve);
		view.affinity = info.affinity;
		view.companion = info.companion;
		if (view.canPet && HorseAffinity::Get(refID).careRemaining)
			strcpy_s(view.petContext, view.brushing
				? "Brush off dust. More bond from care in a few minutes."
				: "Enjoy a quiet moment. More bond from care in a few minutes.");
		view.health = VehicleCurrentHealth(horse);
		view.maximumHealth = VehicleBaseHealth(horse);
		view.staminaEnabled = HorseCareStaminaEnabled();
		view.staminaFraction = HorseCareRestingStamina(horse) / kHorseStaminaCapacity;
		TESForm* feed = HorseFeedForm();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		view.feedCount = feed && player ? RefItemCount(player, feed) : 0;
		HorseStimpak::Status stimpak = HorseStimpak::Read(horse);
		view.canStimpak = view.canFeed;
		view.needsStimpak = stimpak.needed;
		view.stimpakCount = stimpak.count;
		RiderFitness::LameLegs(horse, view.lame, sizeof(view.lame));
		s_pendingHorseActivation = PendingHorseActivation();
		if (!HorseCommandMenu::Show(view)) {
			Log("horse wheel: open failed, mounting %08X", refID);
			BeginHorseCommandMount(refID);
		} else HorseIntroduction::CommandsUsed();
	}

	UInt32 HorseFollowRefID() { return s_horseFollow.horseRefID; }
	UInt32 HorseFeedingRefID() { return s_horseFeeding.horseRefID; }
	void ForgetPendingHorseActivation(UInt32 refID)
	{
		if (s_pendingHorseActivation.horseRefID == refID)
			s_pendingHorseActivation = PendingHorseActivation();
	}
}

#include "nvse/GameAPI.h"
#include "RideControls.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "audio/SoundPlayback.h"
#include "HorseWhistle.h"
#include "RiderWhistle.h"
#include "HorseVoice.h"
#include "HorseWhistleAccess.h"
#include "RideContinuation.h"
#include "HorseSocial.h"
#include "HorseOwnership.h"
#include "HorseMount.h"
#include "HorseTethers.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "Log.h"
#include <cmath>
#include <cstdio>

namespace Drivables {
	bool IsLivingMountActor(TESObjectREFR* ref);
	bool KeyHeld(UInt32 scancode);
	void CornerMessage(const char* message);
	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z);

	constexpr float kHorseWhistleArriveDistance = 192.0f;
	constexpr float kHorseWhistleTimeout = 30.0f;
	constexpr float kHorseWhistleLoadTimeout = 3.0f;
	constexpr float kHorseWhistleRetryDelay = 2.0f;
	constexpr float kHorseWhistleTravelSpeed = 100.0f;
	constexpr float kHorseWhistleMaxTime = 180.0f;

	struct HorseWhistleState {
		UInt32 horseRefID = 0;
		TESPackage* package = nullptr;
		UInt32 packageFormID = 0;
		float remaining = 0;
		float retryDelay = 0;
		UInt32 attempts = 0;
		bool waitingForLoad = false;
	};

	static HorseWhistleState s_horseWhistle;
	static UInt32 s_whistleRequest = 0;
	struct HorseWhistleGesture {
		UInt32 horseRefID = 0;
		float elapsed = 0;
		bool thirdPerson = false;
		bool holsterRequested = false;
		bool requested = false;
		bool seen = false;
		bool called = false;
	};
	static HorseWhistleGesture s_horseWhistleGesture;
	static bool s_whistleIdleStopping = false;
	static bool s_whistleIdleStoppingThirdPerson = false;
	static bool s_horseWhistleKeyDown = false;

	Actor* ResolveWhistleHorse(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		return horse && IsLivingMountActor(horse) ? horse : nullptr;
	}

	//xnvse's wrappers live in GameObjects.cpp, which this small build does not link
	bool HorseWhistleSameSpace(TESObjectREFR* first, TESObjectREFR* second)
	{
		if (!first || !second || !first->parentCell || !second->parentCell) return false;
		if (first->parentCell->IsInterior()) return first->parentCell == second->parentCell;
		return !second->parentCell->IsInterior() && first->parentCell->worldSpace
			&& first->parentCell->worldSpace == second->parentCell->worldSpace;
	}

	bool HorseWhistlePlayerOutdoors(PlayerCharacter* player)
	{
		return player && player->parentCell && !player->parentCell->IsInterior()
			&& player->parentCell->worldSpace;
	}

	static bool FindHorseWhistleSummonPoint(PlayerCharacter* player, NiVector3& point)
	{
		if (!HorseWhistlePlayerOutdoors(player)) return false;
		float forwardX = 0, forwardY = 1;
		HorseWhistleViewForward(player, forwardX, forwardY);
		float backX = -forwardX, backY = -forwardY;
		const float radii[] = {1800.0f, 1400.0f, 2200.0f, 1050.0f};
		const float angles[] = {0, 0.45f, -0.45f, 0.85f, -0.85f, 1.15f, -1.15f};
		typedef UInt8(__cdecl * GetNavMeshZFn)(NiVector3*, TESObjectCELL*,
			TESWorldSpace*, float*);
		for (float radius : radii) {
			for (float angle : angles) {
				float sine = sinf(angle), cosine = cosf(angle);
				float directionX = backX * cosine - backY * sine;
				float directionY = backX * sine + backY * cosine;
				NiVector3 candidate = {
					player->position.x + directionX * radius,
					player->position.y + directionY * radius,
					player->position.z};
				float floor = 0;
				if (!((GetNavMeshZFn)0x6D97B0)(&candidate, player->parentCell,
						player->parentCell->worldSpace, &floor)
					|| !std::isfinite(floor) || fabsf(floor - player->position.z) > 900.0f)
					continue;
				candidate.z = floor + 4.0f;
				point = candidate;
				return true;
			}
		}
		return false;
	}

	float HorseWhistleDistance(TESObjectREFR* first, TESObjectREFR* second)
	{
		float dx = first->position.x - second->position.x;
		float dy = first->position.y - second->position.y;
		float dz = first->position.z - second->position.z;
		return sqrtf(dx * dx + dy * dy + dz * dz);
	}

	static const char* WhistleHorseName(Actor* horse)
	{
		const char* name = horse ? HorseOwnership::DisplayName(horse) : nullptr;
		return name && name[0] ? name : nullptr;
	}

	void WhistleHorseMessage(Actor* horse, const char* suffix)
	{
		char message[96], fallback[48];
		const char* name = WhistleHorseName(horse);
		snprintf(message, sizeof(message), "%s %s",
			name ? name : MountNoun::Expand("Your {mount}", MountNounOf(horse), fallback), suffix);
		CornerMessage(message);
	}

	static bool OwnsWhistlePackage(Actor* horse)
	{
		if (!horse || !horse->baseProcess || horse->baseProcess->processLevel > 1
			|| !s_horseWhistle.package) return false;
		TESPackage* package = horse->baseProcess->GetInterruptPackage();
		return package == s_horseWhistle.package
			&& package->refID == s_horseWhistle.packageFormID;
	}

	void ClearHorseWhistle(bool stopPackage, const char* reason)
	{
		++s_whistleRequest;
		if (!s_horseWhistle.horseRefID) return;
		UInt32 refID = s_horseWhistle.horseRefID;
		Actor* horse = ResolveWhistleHorse(refID);
		bool stopped = stopPackage && OwnsWhistlePackage(horse);
		s_horseWhistle = HorseWhistleState();
		if (stopped) horse->baseProcess->StopInterruptPackage();
		Log("horse whistle: cleared %08X reason %s package %s",
			refID, reason ? reason : "unknown", stopped ? "stopped" : "untouched");
	}

	enum HorseWhistlePackageResult {
		kHorseWhistlePackageWaiting,
		kHorseWhistlePackageStarted,
		kHorseWhistlePackageRejected,
		kHorseWhistlePackageCancelled
	};

	static bool RefreshWhistleRequest(UInt32 refID, UInt32 request, const RideContinuation::Token& continuation,
		Actor*& horse, PlayerCharacter*& player)
	{
		if (request != s_whistleRequest || !RideContinuation::Current(continuation)
			|| HorseOwnership::ActiveHorseRefID() != refID || HorseWhistleDriving()
			|| HorseWhistleMounting() || HorseWhistleRidden(refID) || HorseTethers::Contains(refID)) return false;
		horse = ResolveWhistleHorse(refID);
		player = PlayerCharacter::GetSingleton();
		return horse && !horse->IsDeleted() && !horse->GetDead()
			&& !LivingMountHostile(horse) && !horse->IsInCombat(false)
			&& HorseWhistlePlayerOutdoors(player);
	}

	static float HorseWhistleTravelTime(float distance)
	{
		if (!std::isfinite(distance)) return kHorseWhistleTimeout;
		float travel = fmaxf(0, distance - kHorseWhistleArriveDistance) / kHorseWhistleTravelSpeed;
		return fminf(kHorseWhistleTimeout + travel, kHorseWhistleMaxTime);
	}

	static HorseWhistlePackageResult StartHorseWhistlePackage(UInt32 refID)
	{
		Actor* horse = ResolveWhistleHorse(refID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!horse || !HorseWhistlePlayerOutdoors(player)
			|| !HorseWhistleSameSpace(player, horse) || !horse->GetRefNiNode()
			|| !horse->baseProcess || horse->baseProcess->processLevel != 0)
			return kHorseWhistlePackageWaiting;
		if (horse->baseProcess->GetInterruptPackage()) {
			Log("horse whistle: ref %08X has another interrupt package", refID);
			return kHorseWhistlePackageRejected;
		}
		UInt32 packageFlags = kPackageFlag_AllowSwimming | kPackageFlag_AllowFalls
			| kPackageFlag_ContinueDuringCombat | kPackageFlag_AlwaysRun;
		auto continuation = RideContinuation::Capture();
		UInt32 request = s_whistleRequest;
		BackUpPackage* created = horse->AddBackUpPackage(player, nullptr, packageFlags);
		if (!RefreshWhistleRequest(refID, request, continuation, horse, player)
			|| s_horseWhistle.horseRefID != refID) return kHorseWhistlePackageCancelled;
		TESPackage* package = horse && horse->baseProcess
				&& horse->baseProcess->processLevel == 0
			? horse->baseProcess->GetInterruptPackage()
			: nullptr;
		UInt32 packageType = package ? package->type : 0xFF;
		if (!created || package != created) {
			Log("horse whistle: ref %08X rejected travel package created %p current %p type %u",
				refID, created, package, packageType);
			return kHorseWhistlePackageRejected;
		}
		s_horseWhistle.package = package;
		s_horseWhistle.packageFormID = package->refID;
		float distance = HorseWhistleDistance(player, horse);
		if (!s_horseWhistle.attempts) s_horseWhistle.remaining = HorseWhistleTravelTime(distance);
		++s_horseWhistle.attempts;
		s_horseWhistle.retryDelay = kHorseWhistleRetryDelay;
		s_horseWhistle.waitingForLoad = false;
		Log("horse whistle: called %08X package %08X type %u distance %.1f remaining %.1f attempt %u",
			refID, package->refID, package->type, distance, s_horseWhistle.remaining, s_horseWhistle.attempts);
		if (s_horseWhistle.attempts == 1) HorseSocial::Whistle(refID);
		return kHorseWhistlePackageStarted;
	}

	static void AnnounceHorseWhistle(Actor* horse)
	{
		char message[96];
		const char* name = WhistleHorseName(horse);
		if (name) snprintf(message, sizeof(message), "You whistle for %s.", name);
		else MountNoun::Expand("You whistle for your {mount}.", MountNounOf(horse), message);
		CornerMessage(message);
	}

	static void StartHorseWhistle(bool animate = true)
	{
		UInt32 refID = HorseOwnership::ActiveHorseRefID();
		if (!refID) {
			CornerMessage("You have no mount to call.");
			Log("horse whistle: no active stable horse");
			return;
		}
		Actor* horse = ResolveWhistleHorse(refID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		char message[64];
		if (!horse || !player || horse->IsDeleted() || horse->GetDead()) {
			CornerMessage(MountNoun::Expand("Your {mount} cannot come.", MountNounOf(horse), message));
			Log("horse whistle: ref %08X unavailable or dead", refID);
			return;
		}
		if (!HorseWhistlePlayerOutdoors(player)) {
			CornerMessage(MountNoun::Expand("You cannot call your {mount} indoors.", MountNounOf(horse), message));
			Log("horse whistle: ref %08X rejected indoors", refID);
			return;
		}
		if (HorseWhistleRidden(refID)) {
			WhistleHorseMessage(horse, "is being ridden.");
			Log("horse whistle: ref %08X already ridden", refID);
			return;
		}
		if ((horse && HorseTethers::Contains(horse->refID))) {
			WhistleHorseMessage(horse, "is tethered.");
			Log("horse whistle: ref %08X tethered", refID);
			return;
		}
		if (LivingMountHostile(horse) || horse->IsInCombat(false)) {
			WhistleHorseMessage(horse, "is too frightened to come.");
			Log("horse whistle: ref %08X in combat", refID);
			return;
		}
		bool sameSpace = HorseWhistleSameSpace(player, horse);
		if (ActorInWater(player) || (sameSpace && ActorInWater(horse))) {
			WhistleHorseMessage(horse, "cannot reach you.");
			Log("horse whistle: ref %08X blocked by water", refID);
			return;
		}
		float distance = sameSpace ? HorseWhistleDistance(player, horse) : -1.0f;
		if (sameSpace && !std::isfinite(distance)) {
			WhistleHorseMessage(horse, "cannot reach you.");
			Log("horse whistle: ref %08X returned invalid distance", refID);
			return;
		}
		if (sameSpace && distance <= kHorseWhistleArriveDistance) {
			WhistleHorseMessage(horse, "is already here.");
			HorseSocial::Whistle(refID);
			Log("horse whistle: ref %08X already near at %.1f", refID, distance);
			return;
		}
		if (animate) {
			bool thirdPerson = player->IsThirdPerson();
			AnimData* data = HorseMount::WhistleAnimData(player, thirdPerson);
			if (!player->baseProcess || player->GetDead() || player->GetSitSleepState()
				|| player->GetHasKnockedState() || !data || !data->nSceneRoot
				|| data->idleAnim || data->queuedIdleAnim) return;
			s_horseWhistleGesture = HorseWhistleGesture();
			s_horseWhistleGesture.horseRefID = refID;
			s_horseWhistleGesture.thirdPerson = thirdPerson;
			Log("horse whistle gesture: %08X requested %s", refID, thirdPerson ? "third-person" : "first-person");
			return;
		}
		auto continuation = RideContinuation::Capture();
		UInt32 request = ++s_whistleRequest;
		SuspendHorseFollowForWhistle(refID);
		if (!RefreshWhistleRequest(refID, request, continuation, horse, player)) return;
		ReleaseHorseWaitForInteraction(refID);
		if (!RefreshWhistleRequest(refID, request, continuation, horse, player)) return;
		if (horse->baseProcess && horse->baseProcess->processLevel <= 1
			&& horse->baseProcess->GetInterruptPackage()) {
			WhistleHorseMessage(horse, "is busy.");
			Log("horse whistle: ref %08X has another interrupt package", refID);
			return;
		}
		//a loaded horse in this world travels across exterior cell boundaries
		bool catchup = !HorseWhistleSameSpace(player, horse) || !horse->GetRefNiNode();
		NiVector3 summonPoint = {};
		if (catchup && !FindHorseWhistleSummonPoint(player, summonPoint)) {
			WhistleHorseMessage(horse, "cannot find a way to you.");
			Log("horse whistle: ref %08X found no outdoor navmesh summon point", refID);
			return;
		}
		PlayHorseWhistleSound();
		if (!RefreshWhistleRequest(refID, request, continuation, horse, player)) return;
		s_horseWhistle.horseRefID = refID;
		s_horseWhistle.remaining = catchup ? kHorseWhistleLoadTimeout
										   : kHorseWhistleTimeout;
		s_horseWhistle.waitingForLoad = catchup;
		AnnounceHorseWhistle(horse);
		if (!RefreshWhistleRequest(refID, request, continuation, horse, player)) return;
		if (catchup) {
			UInt32 sourceCell = horse->parentCell ? horse->parentCell->refID : 0;
			UInt32 sourceWorld = horse->parentCell && horse->parentCell->worldSpace
				? horse->parentCell->worldSpace->refID
				: 0;
			float offsetX = summonPoint.x - player->position.x;
			float offsetY = summonPoint.y - player->position.y;
			float offsetZ = summonPoint.z - player->position.z;
			MoveToRef(horse, player, offsetX, offsetY, offsetZ);
			if (!RefreshWhistleRequest(refID, request, continuation, horse, player)) return;
			if (HorseWhistleSameSpace(player, horse)) {
				float heading = atan2f(player->position.x - horse->position.x,
					player->position.y - horse->position.y);
				SetAngleZ(horse, 0, 0, heading);
				if (!RefreshWhistleRequest(refID, request, continuation, horse, player)) return;
			}
			Log("horse whistle: catchup %08X from cell %08X world %08X to cell %08X at %.1f %.1f %.1f",
				refID, sourceCell, sourceWorld, player->parentCell->refID,
				summonPoint.x, summonPoint.y, summonPoint.z);
		}
		HorseWhistlePackageResult result = StartHorseWhistlePackage(refID);
		if (result == kHorseWhistlePackageRejected) {
			horse = ResolveWhistleHorse(refID);
			ClearHorseWhistle(false, "package-rejected");
			WhistleHorseMessage(horse, "is busy.");
		} else if (result == kHorseWhistlePackageWaiting) {
			s_horseWhistle.waitingForLoad = true;
			s_horseWhistle.remaining = kHorseWhistleLoadTimeout;
			Log("horse whistle: awaiting ref %08X high process", refID);
		}
	}

	static void StopHorseWhistleGesture(const char* reason)
	{
		UInt32 refID = s_horseWhistleGesture.horseRefID;
		if (!refID) return;
		bool thirdPerson = s_horseWhistleGesture.thirdPerson;
		HorseMount::LogWhistleIdle(PlayerCharacter::GetSingleton(), thirdPerson, reason,
			s_horseWhistleGesture.elapsed);
		s_horseWhistleGesture = HorseWhistleGesture();
		s_whistleIdleStopping = true;
		s_whistleIdleStoppingThirdPerson = thirdPerson;
		HorseMount::StopWhistleIdle(PlayerCharacter::GetSingleton(), thirdPerson);
		s_whistleIdleStopping = HorseMount::WhistleIdleOwned(PlayerCharacter::GetSingleton(), thirdPerson);
		Log("horse whistle gesture: %08X %s", refID, reason);
	}

	static void UpdateHorseWhistleGesture(float dt, bool gameplay)
	{
		if (s_whistleIdleStopping) {
			HorseMount::StopWhistleIdle(PlayerCharacter::GetSingleton(), s_whistleIdleStoppingThirdPerson);
			s_whistleIdleStopping = HorseMount::WhistleIdleOwned(PlayerCharacter::GetSingleton(), s_whistleIdleStoppingThirdPerson);
		}
		auto& gesture = s_horseWhistleGesture;
		if (!gesture.horseRefID) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		AnimData* data = HorseMount::WhistleAnimData(player, gesture.thirdPerson);
		if (!gameplay || HorseWhistleDriving() || HorseWhistleMounting() || !player || !player->parentCell
			|| player->IsThirdPerson() != gesture.thirdPerson || player->GetDead() || player->GetSitSleepState()
			|| player->GetHasKnockedState() || !player->baseProcess
			|| !HorseWhistlePlayerOutdoors(player) || ActorInWater(player)
			|| !data || !data->nSceneRoot || data->actor != player
			|| gesture.horseRefID != HorseOwnership::ActiveHorseRefID()) {
			StopHorseWhistleGesture("interrupted");
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		gesture.elapsed += dt;
		BaseProcess* process = player->baseProcess;
		if (!gesture.requested) {
			if (data->idleAnim || data->queuedIdleAnim) {
				StopHorseWhistleGesture("idle-busy");
				return;
			}
			if (gesture.elapsed > 5.0f) {
				StopHorseWhistleGesture("holster-timeout");
				return;
			}
			if (!gesture.holsterRequested) {
				gesture.holsterRequested = true;
				if (process->IsWeaponOut() || process->GetWantsWeaponOut()) {
					Log("horse whistle gesture: %08X native holster requested", gesture.horseRefID);
					player->SetWantsWeaponOut(false);
					return;
				}
			}
			if (process->IsWeaponOut() || process->GetWantsWeaponOut()) return;
			switch (process->GetCurrentAction()) {
				case kAnimAction_Equip_Weapon:
				case kAnimAction_Unequip_Weapon:
				case kAnimAction_Reload:
				case kAnimAction_ReloadLoopStart:
				case kAnimAction_ReloadLoopEnd:
				case kAnimAction_ReloadLoop:
					return;
				default: break;
			}
			gesture.requested = true;
			gesture.elapsed = 0;
			if (!HorseMount::BeginWhistleIdle(player, gesture.thirdPerson)) StopHorseWhistleGesture("request-failed");
			return;
		}
		if (process->IsWeaponOut() || process->GetWantsWeaponOut()) {
			StopHorseWhistleGesture("weapon-drawn");
			return;
		}
		bool owned = HorseMount::WhistleIdleOwned(player, gesture.thirdPerson);
		if (!owned && (data->idleAnim || data->queuedIdleAnim)) {
			StopHorseWhistleGesture("idle-replaced");
			return;
		}
		float progress = HorseMount::WhistleIdleProgress(player, gesture.thirdPerson);
		if (progress >= 0 && !gesture.seen) {
			gesture.seen = true;
			HorseMount::LogWhistleIdle(player, gesture.thirdPerson, "started", gesture.elapsed);
		}
		if (!gesture.called && progress >= 0.65f) {
			gesture.called = true;
			HorseMount::LogWhistleIdle(player, gesture.thirdPerson, "cue", gesture.elapsed);
			Log("horse whistle gesture: %08X call at %.3fs", gesture.horseRefID, progress);
			StartHorseWhistle(false);
			return;
		}
		if (gesture.seen && (!owned || progress < 0 || progress >= 2.0f))
			StopHorseWhistleGesture(gesture.called ? "finished" : "ended-before-cue");
		else if (!gesture.seen && gesture.elapsed > 1.5f) {
			//a missing or rejected clip must not disable the horse call
			StopHorseWhistleGesture("load-timeout");
			StartHorseWhistle(false);
		} else if (gesture.elapsed > 4.0f) StopHorseWhistleGesture("animation-timeout");
	}

	void UpdateHorseWhistle(float dt, InterfaceManager* ui)
	{
		bool held = RideControls::Held(RideControls::Action::HorseCare);
		bool pressed = held && !s_horseWhistleKeyDown;
		s_horseWhistleKeyDown = held;
		bool gameplay = ui && ui->currentMode == 1
			&& !ConfigMenu::IsOpen() && !ConsoleIsOpen();
		UpdateHorseWhistleGesture(dt, gameplay);
		if (!gameplay) return;

		if (s_horseWhistle.horseRefID
			&& s_horseWhistle.horseRefID != HorseOwnership::ActiveHorseRefID())
			ClearHorseWhistle(true, "active-changed");
		if (s_horseWhistle.horseRefID) {
			Actor* horse = ResolveWhistleHorse(s_horseWhistle.horseRefID);
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			if (!player || !player->parentCell)
				ClearHorseWhistle(false, "horse-unavailable");
			else if (player->parentCell->IsInterior())
				ClearHorseWhistle(true, "player-indoors");
			else if (HorseWhistleDriving() || HorseWhistleMounting()
				|| HorseWhistleRidden(s_horseWhistle.horseRefID))
				ClearHorseWhistle(true, "mounting");
			else if (horse && (horse && HorseTethers::Contains(horse->refID)))
				ClearHorseWhistle(true, "tethered");
			else if (s_horseWhistle.waitingForLoad) {
				if (horse && (horse->IsDeleted() || horse->GetDead()))
					ClearHorseWhistle(false, "horse-unavailable");
				else if (horse && (LivingMountHostile(horse) || horse->IsInCombat(false)))
					ClearHorseWhistle(false, "combat");
				else {
					UInt32 refID = s_horseWhistle.horseRefID;
					HorseWhistlePackageResult result = StartHorseWhistlePackage(refID);
					if (result == kHorseWhistlePackageRejected) {
						ClearHorseWhistle(false, "package-rejected");
						WhistleHorseMessage(ResolveWhistleHorse(refID), "is busy.");
					} else if (result == kHorseWhistlePackageWaiting) {
						s_horseWhistle.remaining -= dt;
						if (s_horseWhistle.remaining <= 0) {
							ClearHorseWhistle(false, "load-timeout");
							WhistleHorseMessage(ResolveWhistleHorse(refID),
								"could not reach you.");
						}
					}
				}
			} else if (!horse || horse->IsDeleted() || horse->GetDead())
				ClearHorseWhistle(false, "horse-unavailable");
			else if (!horse->parentCell || !horse->GetRefNiNode()
				|| !player->parentCell || !HorseWhistleSameSpace(player, horse))
				ClearHorseWhistle(true, "unloaded");
			else if (LivingMountHostile(horse) || horse->IsInCombat(false))
				ClearHorseWhistle(true, "combat");
			else {
				float distance = HorseWhistleDistance(player, horse);
				if (std::isfinite(distance) && distance <= kHorseWhistleArriveDistance) {
					UInt32 refID = horse->refID;
					ClearHorseWhistle(true, "arrived");
					WhistleHorseMessage(ResolveWhistleHorse(refID), "has arrived.");
				} else if (!OwnsWhistlePackage(horse) && horse->baseProcess
					&& horse->baseProcess->processLevel <= 1 && horse->baseProcess->GetInterruptPackage()) {
					UInt32 refID = horse->refID;
					ClearHorseWhistle(false, "package-ended");
					WhistleHorseMessage(ResolveWhistleHorse(refID),
						"could not reach you.");
				} else {
					s_horseWhistle.remaining -= dt;
					if (s_horseWhistle.remaining <= 0) {
						UInt32 refID = horse->refID;
						ClearHorseWhistle(true, "timeout");
						WhistleHorseMessage(ResolveWhistleHorse(refID),
							"could not reach you.");
					} else {
						s_horseWhistle.retryDelay -= dt;
						if (!OwnsWhistlePackage(horse) && s_horseWhistle.retryDelay <= 0) {
							UInt32 refID = horse->refID;
							s_horseWhistle.retryDelay = kHorseWhistleRetryDelay;
							//travel packages snapshot their destination, retry toward the player's current position
							if (StartHorseWhistlePackage(refID) == kHorseWhistlePackageRejected) {
								ClearHorseWhistle(false, "package-rejected");
								WhistleHorseMessage(ResolveWhistleHorse(refID), "could not reach you.");
							}
						}
					}
				}
			}
		}

		if (!pressed || HorseWhistleMounting() || s_horseWhistleGesture.horseRefID || s_whistleIdleStopping) return;
		if (TryHorseCareKey() || HorseWhistleDriving()) return;
		if (s_horseWhistle.horseRefID) {
			Actor* horse = ResolveWhistleHorse(s_horseWhistle.horseRefID);
			WhistleHorseMessage(horse, "is already coming.");
			return;
		}
		StartHorseWhistle();
	}

	void ResetHorseWhistle()
	{
		++s_whistleRequest;
		StopHorseWhistleGesture("world-reset");
		ClearHorseWhistle(true, "world-reset");
		s_horseWhistleKeyDown = false;
	}

	UInt32 HorseWhistleRefID() { return s_horseWhistle.horseRefID; }
}

namespace Drivables::RiderWhistle {
	//a horse nearer than this is walked to, one further than this does not hear its rider
	constexpr float kNear = 350.0f, kFar = 4200.0f;
	//the order is given again this often so the horse follows a rider who keeps walking, a call lasts this long, a horse that did not come is left this long
	constexpr float kRefresh = 2.0f, kPatience = 45.0f, kCooldown = 20.0f;
	constexpr unsigned kCalls = 8;
	struct Calling {
		UInt32 rider = 0, horse = 0, packageID = 0;
		TESPackage* package = nullptr;
		float remaining = 0, refresh = 0, cooldown = 0;
	};
	static Calling s_calls[kCalls];

	static Actor* Live(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
		return actor && !actor->IsDeleted() && !actor->GetDisabled() && !actor->GetDead() && actor->GetRefNiNode() ? actor : nullptr;
	}

	static bool Owns(const Calling& call, Actor* horse)
	{
		if (!call.package || !horse || !horse->baseProcess || horse->baseProcess->processLevel != 0) return false;
		TESPackage* package = horse->baseProcess->GetInterruptPackage();
		return package == call.package && package->refID == call.packageID;
	}

	static void End(unsigned index, const char* why, float cooldown)
	{
		Calling ended = s_calls[index];
		s_calls[index] = {};
		if (cooldown > 0) {
			s_calls[index].horse = ended.horse;
			s_calls[index].cooldown = cooldown;
		}
		Actor* horse = Live(ended.horse);
		if (Owns(ended, horse)) horse->baseProcess->StopInterruptPackage();
		Log("rider whistle: horse %08X %s", ended.horse, why);
	}

	//travel packages snapshot where their target stood, each sending aims at where the rider has got to
	static bool Send(unsigned index)
	{
		const UInt32 riderID = s_calls[index].rider, horseID = s_calls[index].horse;
		Actor* horse = Live(horseID);
		if (Owns(s_calls[index], horse)) horse->baseProcess->StopInterruptPackage();
		horse = Live(horseID);
		Actor* rider = Live(riderID);
		if (!horse || !rider || s_calls[index].horse != horseID || !horse->baseProcess || horse->baseProcess->processLevel != 0
			|| horse->baseProcess->GetInterruptPackage()) return false;
		BackUpPackage* created = horse->AddBackUpPackage(rider, nullptr, kPackageFlag_AllowSwimming | kPackageFlag_AllowFalls | kPackageFlag_AlwaysRun);
		horse = Live(horseID);
		TESPackage* package = horse && horse->baseProcess && horse->baseProcess->processLevel == 0 ? horse->baseProcess->GetInterruptPackage() : nullptr;
		if (!created || package != created || s_calls[index].horse != horseID) return false;
		s_calls[index].package = package;
		s_calls[index].packageID = package->refID;
		s_calls[index].refresh = kRefresh;
		return true;
	}

	void Call(unsigned riderID, unsigned horseID)
	{
		Actor* rider = Live(riderID);
		Actor* horse = Live(horseID);
		if (!rider || !horse || !IsLivingMountActor(horse) || !HorseWhistleSameSpace(rider, horse)) return;
		unsigned index = kCalls;
		for (unsigned i = 0; i < kCalls; i++) {
			if (s_calls[i].horse == horseID) {
				index = i;
				break;
			}
			if (!s_calls[i].horse && index == kCalls) index = i;
		}
		if (index == kCalls || s_calls[index].horse == horseID) return;
		float distance = HorseWhistleDistance(rider, horse);
		if (!(distance > kNear) || distance > kFar) return;
		//a horse being fought over or frightened off stays where it is, one already under a rider is not called
		if (rider->IsInCombat(false) || horse->IsInCombat(false) || LivingMountHostile(horse) || HorseWhistleRidden(horseID)) return;
		s_calls[index] = {};
		s_calls[index].rider = riderID;
		s_calls[index].horse = horseID;
		if (!Send(index)) {
			End(index, "took no order", kCooldown);
			return;
		}
		s_calls[index].remaining = kPatience;
		char path[260];
		//one channel, the engine places only those in the world: the player's own whistle files have two and play in the head
		if (SoundPlayback::PickFromFolder("Data\\Sound\\fx\\drivables\\hap_horse\\whistle_rider\\", path))
			HorseVoice::Play(riderID, path, 1.0f, HorseVoice::Greeting, 2);
		HorseVoice::Play(horseID, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\nicker.wav", .8f, HorseVoice::Friendly, 3);
		Log("rider whistle: %08X calls horse %08X from %.0f", riderID, horseID, distance);
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		for (unsigned i = 0; i < kCalls; i++) {
			Calling& call = s_calls[i];
			if (!call.horse) continue;
			if (!call.package) {
				call.cooldown -= dt;
				if (call.cooldown <= 0) call = {};
				continue;
			}
			Actor* horse = Live(call.horse);
			Actor* rider = Live(call.rider);
			if (!horse) call = {};
			else if (!rider) End(i, "has no rider to come to", 0);
			else if (HorseWhistleRidden(call.horse)) End(i, "is ridden", 0);
			else if (!Owns(call, horse)) End(i, "has come or been given another order", 0);
			else if (horse->IsInCombat(false)) End(i, "is in a fight", kCooldown);
			else if ((call.remaining -= dt) <= 0) End(i, "did not come", kCooldown);
			else if ((call.refresh -= dt) <= 0 && !Send(i)) End(i, "lost its order", kCooldown);
		}
	}

	void Reset()
	{
		for (Calling& call : s_calls) call = {};
	}
}

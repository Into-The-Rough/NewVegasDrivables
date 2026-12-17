#include "nvse/PluginAPI.h"
#include "LivingMount.h"
#include "nvse/GameAPI.h"
#include "PlayerPov.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "HorseCareAccess.h"
#include "HorseCommandRuntime.h"
#include "HorsePetting.h"
#include "IdleHandover.h"
#include "HorseCoat.h"
#include "HorseCoatPolicy.h"
#include "HorseMovementTrace.h"
#include "HorseWhistle.h"
#include "HorseOwnership.h"
#include "WildHorses.h"
#include "HorseMount.h"
#include "HorseReactions.h"
#include "HorseReciprocalCare.h"
#include "HorseTethers.h"
#include "HorsePetApproach.h"
#include "HorseStaminaRuntime.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceRuntime.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "MountInput.h"
#include "Log.h"
#include <cmath>
#include <atomic>
#include <cstdio>
#include <map>
#include <vector>

namespace Drivables
{
	constexpr UInt32 kHorseCommandGameXInput = 0x11F35A8;
	struct HorsePettingState
	{
		UInt32 horseRefID = 0;
		HorseAffinity::Token affinityToken = 0;
		HorseCoat::BrushToken brushToken = 0;
		bool brushing = false;
		bool taming = false;
		NiVector3 playerPosition = {};
		NiVector3 horsePosition = {};
		float horseYaw = 0;
		float playerYaw = 0;
		float elapsed = 0;
		float playingSeconds = 0;
		HorsePetApproach::Route route;
		HorsePetApproach::ReleaseGate inputGate;
		unsigned waypoint = 0;
		float lastDistance = -1;
		HorsePetApproach::Progress progress;
		float sideError = 0, forwardError = 0, heightError = 0;
		float settled = 0;
		float approachSeconds = 0;
		float holsterSeconds = 0;
		int cancelControl = -1;
		bool holstering = true;
		bool holsterRequested = false;
		bool approaching = true;
		bool walk = false;
		bool restrained = false;
		bool seen = false;
		bool interrupted = false;
		bool enjoyed = false;
	};
	static HorsePettingState s_horsePetting;
	static bool s_petIdleStopping = false;
	static UInt32 s_savedPettingHorse = 0;
	static unsigned s_petGeneration = 0;
	static bool s_petStarting = false;
	static bool s_petFinishing = false;
	static std::atomic<float> s_petStepBudget{-1};
	static std::atomic<unsigned> s_petLimitedSteps{0};
	static_assert(std::atomic<float>::is_always_lock_free);
	bool HorsePettingActive(UInt32 refID) { return refID && s_horsePetting.horseRefID == refID; }

	void LimitHorsePetApproachStep(Actor* actor, NiVector3* delta)
	{
		if (!delta || !actor || actor != PlayerCharacter::GetSingleton()) return;
		float budget = s_petStepBudget.load(std::memory_order_relaxed);
		if (budget < 0) return;
		//consume the allowance once; a second native update cannot take another full step.
		if (!s_petStepBudget.compare_exchange_strong(budget, 0, std::memory_order_relaxed)) {
			if (budget < 0) return;
			budget = 0;
		}
		float length = std::sqrt(delta->x * delta->x + delta->y * delta->y);
		float scale = HorsePetApproach::StepScale(length, budget);
		if (scale >= 1) return;
		delta->x *= scale;
		delta->y *= scale;
		s_petLimitedSteps.fetch_add(1, std::memory_order_relaxed);
	}

	static const ControlCode kHorsePetControls[] = {
		eCtrlID_Forward, eCtrlID_Backward, eCtrlID_Left, eCtrlID_Right,
		eCtrlID_Attack, eCtrlID_Activate, eCtrlID_AimBlock, eCtrlID_ReadyItem,
		eCtrlID_Crouch, eCtrlID_Run, eCtrlID_AlwaysRun, eCtrlID_AutoMove,
		eCtrlID_Jump, eCtrlID_TogglePOV, eCtrlID_VATS_
	};
	constexpr UInt32 kHorsePetPreviousXInput = 0x11F35B8;

	//forceuseraction has no consume counterpart. clear both stored copies of the
	//mapped input, including swapped mouse buttons and native controller codes.
	void SuppressMappedControlDevices(OSInputGlobals* input, ControlCode control,
		bool keyboard, bool mouseInput, bool controller)
	{
		unsigned key = input->keyBinds[control], mouse = input->mouseBinds[control];
		if (keyboard && key != 0xFF) input->currKeyStates[key] = input->lastKeyStates[key] = 0;
		if (mouseInput) {
			if (mouse < 2 && input->ltrtButtonState) mouse = 1 - mouse;
			if (mouse < 8) input->currButtonStates[mouse] = input->lastButtonStates[mouse] = 0;
			else if (mouse == 8 || mouse == 9)
				input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;
		}
		if (!controller) return;
		unsigned button = input->controllerBinds[control];
		UInt16 mask = (UInt16)((unsigned(__stdcall*)(unsigned))0xA24080)(button);
		XINPUT_GAMEPAD_EX* states[] = { (XINPUT_GAMEPAD_EX*)kHorseCommandGameXInput,
			(XINPUT_GAMEPAD_EX*)kHorsePetPreviousXInput };
		for (auto state : states) {
			state->wButtons &= ~mask;
			if (button == kXboxCtrl_LT) state->bLeftTrigger = 0;
			else if (button == kXboxCtrl_RT) state->bRightTrigger = 0;
			else if ((button == kXboxCtrl_LS_UP && state->sThumbLY > 0)
				|| (button == kXboxCtrl_LS_DOWN && state->sThumbLY < 0)) state->sThumbLY = 0;
			else if ((button == kXboxCtrl_LS_LEFT && state->sThumbLX < 0)
				|| (button == kXboxCtrl_LS_RIGHT && state->sThumbLX > 0)) state->sThumbLX = 0;
		}
	}

	void SuppressMappedControl(OSInputGlobals* input, ControlCode control)
	{
		SuppressMappedControlDevices(input, control, true, true, true);
	}

	void InjectHorsePettingInput(OSInputGlobals* input)
	{
		if (!s_horsePetting.horseRefID || !input || HorseCareDriving() || HorseCareMounting()
			|| s_horsePetting.interrupted) return;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !ui || ui->currentMode != 1 || ConsoleIsOpen() || ConfigMenu::IsOpen()) return;
		UInt32 down = 0;
		for (ControlCode control : kHorsePetControls)
			if (input->GetControlState(control, kKeyState_Held)) down |= 1u << control;
		UInt32 cancel = s_horsePetting.inputGate.Update(down);
		if (cancel) {
			for (ControlCode control : kHorsePetControls)
				if (cancel & (1u << control)) { s_horsePetting.cancelControl = control; break; }
			s_horsePetting.walk = false;
			if (s_horsePetting.approaching || s_horsePetting.holstering) {
				s_petStepBudget.store(-1, std::memory_order_relaxed);
				return;
			}
		}
		for (ControlCode control : kHorsePetControls) SuppressMappedControl(input, control);
		//horizontal look would turn the actor away from the authored contact pose.
		input->currMouseMovementX = input->lastMouseMovementX = 0;
		input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;
		auto pad = (XINPUT_GAMEPAD_EX*)kHorseCommandGameXInput;
		auto lastPad = (XINPUT_GAMEPAD_EX*)kHorsePetPreviousXInput;
		pad->sThumbLX = pad->sThumbLY = pad->sThumbRX = 0;
		lastPad->sThumbLX = lastPad->sThumbLY = lastPad->sThumbRX = 0;
		if (!s_horsePetting.walk) return;
		input->ForceControl(eCtrlID_Forward);
		if (*(UInt8*)0x11F35C8) {
			//the native force uses full stick deflection; half deflection walks.
			pad->sThumbLX /= 2;
			pad->sThumbLY /= 2;
		}
		else if (player->alwaysRun) input->ForceControl(eCtrlID_Run);
	}

	const char* HorsePettingReason(Actor* horse)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		static char s_reason[72];
		const char* noun = MountNounOf(horse);
		if (s_petStarting || s_petFinishing || s_horsePetting.horseRefID || s_petIdleStopping || HorseReciprocalCare::Busy())
			return MountNoun::Expand("Finish caring for your {mount} first.", noun, s_reason);
		if (!player || !HorseCommandCanUseInventory(horse) || HorseCareDriving() || HorseCareMounting()
			|| player->GetDead() || player->pcInCombat
			|| player->GetSitSleepState() || player->GetHasKnockedState()
			|| horse->GetSitSleepState() || horse->GetHasKnockedState()
			|| !player->baseProcess || !player->GetRefNiNode()
			|| player->parentCell != horse->parentCell
			|| ActorInWater(horse) || ActorInWater(player))
			return MountNoun::Expand("Wait until you and the {mount} are safe and standing.", noun, s_reason);
		if (IdleHandover::Busy(player->GetAnimData())) return "Finish your current interaction first.";
		float distance = HorseWhistleDistance(player, horse);
		if (!std::isfinite(distance) || distance > HorsePetApproach::kMaximumDistance)
			return MountNoun::Expand("Move nearer to your {mount} to pet it.", noun, s_reason);
		return nullptr;
	}

	void StopHorsePetting(bool completed, const char* reason)
	{
		HorsePettingState stopped = s_horsePetting;
		UInt32 refID = stopped.horseRefID;
		if (!refID) { if (s_petStarting) ++s_petGeneration; return; }
		const unsigned generation = ++s_petGeneration;
		s_petFinishing = true;
		struct Guard { ~Guard() { s_petFinishing = false; } } guard;
		s_horsePetting = HorsePettingState();
		s_petStepBudget.store(-1, std::memory_order_relaxed);
		s_petIdleStopping = true;
		HorseReciprocalCare::Stop();
		s_petIdleStopping = HorseReciprocalCare::Busy();
		Actor* horse = generation == s_petGeneration ? ResolveWhistleHorse(refID) : nullptr;
		if (stopped.restrained && horse && !horse->IsDeleted() && horse->GetRestrained()
			&& !AnySessionDriving(refID))
			ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Alive);
		completed = completed && generation == s_petGeneration;
		HorseMovementTrace::Mark(refID, completed ? HorseMovementTrace::Event::FinishedPet : HorseMovementTrace::Event::CancelledPet);
		float removed = HorseCoat::CompleteBrush(stopped.brushToken, completed);
		completed = completed && generation == s_petGeneration;
		bool gained = HorseAffinity::CompleteCare(refID, stopped.affinityToken, completed,
			removed >= HorseCoatPolicy::kBrushMinimum);
		completed = completed && generation == s_petGeneration;
		if (stopped.taming) WildHorses::FinishTaming(refID, completed);
		else if (completed) {
			char message[64];
			const char* noun = MountNounOf(ResolveWhistleHorse(refID));
			if (stopped.brushing && removed > 0)
				CornerMessage(MountNoun::Expand("Your {mount}'s coat is clean.", noun, message));
			else CornerMessage(MountNoun::Expand(gained ? "Your {mount} trusts you a little more." : "Your {mount} enjoys the attention.", noun, message));
		}
		if (stopped.brushing)
			Log("horse brush: %08X completed %u removed %.1f%% affinity %u", refID,
				completed ? 1u : 0u, removed * 100, gained ? 1u : 0u);
		Log("horse pet: %08X %s approach %.2f anim %.2f seen %u control %d distance %.3f best %.3f side-error %.3f forward-error %.3f height-error %.3f limited-steps %u",
			refID, reason, stopped.approachSeconds, stopped.playingSeconds,
			stopped.seen ? 1u : 0u, stopped.cancelControl, stopped.lastDistance,
			stopped.progress.best, stopped.sideError, stopped.forwardError, stopped.heightError,
			s_petLimitedSteps.load(std::memory_order_relaxed));
	}

	bool BeginHorsePetting(Actor* horse, bool taming)
	{
		if (taming && (!horse || !WildHorses::CanTame(horse->refID))) return false;
		if (const char* reason = HorsePettingReason(horse)) {
			CornerMessage(reason);
			return false;
		}
		s_petStarting = true;
		struct Guard { ~Guard() { s_petStarting = false; } } guard;
		unsigned generation = ++s_petGeneration;
		UInt32 refID = horse->refID;
		HorseMovementTrace::Begin(refID);
		ReleaseHorseWaitForInteraction(refID);
		if (HorseFollowRefID() == refID) ClearHorseFollowPackage(true, "petting");
		if (generation != s_petGeneration) return false;
		if (HorseWhistleRefID() == refID) ClearHorseWhistle(true, "petting");
		if (generation != s_petGeneration) return false;
		if (HorseFeedingRefID()) StopHorseFeeding(true, "petting");
		if (generation != s_petGeneration) return false;
		horse = ResolveWhistleHorse(refID);
		if (!HorseCommandCanUseInventory(horse)) return false;
		HorseMount::StopTetherIdle(horse);
		if (generation != s_petGeneration) return false;
		horse = ResolveWhistleHorse(refID);
		if (!HorseCommandCanUseInventory(horse)) return false;
		StopLivingMountMovement(horse);
		if (generation != s_petGeneration) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return false;
		if (IdleHandover::Busy(player->GetAnimData())) return false;
		bool firstPerson = !player->IsThirdPerson();
		if (firstPerson) RequestThirdPerson(player);
		if (generation != s_petGeneration) return false;
		horse = ResolveWhistleHorse(refID);
		player = PlayerCharacter::GetSingleton();
		if (!player || !HorseCommandCanUseInventory(horse) || HorseCareDriving() || HorseCareMounting()) return false;
		bool brushing = !taming && HorseCoat::Dirt(refID) >= HorseCoatPolicy::kBrushMinimum;
		auto brushToken = brushing ? HorseCoat::BeginBrush(refID) : 0;
		if (generation != s_petGeneration || (brushing && !brushToken)) {
			HorseCoat::CompleteBrush(brushToken, false);
			if (generation == s_petGeneration) CornerMessage("That coat cannot be brushed right now.");
			return false;
		}
		auto affinityToken = taming ? 0 : HorseAffinity::BeginCare(refID, brushing ? HorseAffinity::Care::Brush : HorseAffinity::Care::Pat);
		horse = ResolveWhistleHorse(refID);
		player = PlayerCharacter::GetSingleton();
		if (generation != s_petGeneration || !player || !HorseCommandCanUseInventory(horse)
			|| HorseCareDriving() || HorseCareMounting()) {
			HorseCoat::CompleteBrush(brushToken, false);
			HorseAffinity::CompleteCare(refID, affinityToken, false);
			return false;
		}
		player->autoMove = false;
		s_horsePetting.horseRefID = refID;
		s_petStepBudget.store(0, std::memory_order_relaxed);
		s_petLimitedSteps.store(0, std::memory_order_relaxed);
		s_horsePetting.affinityToken = affinityToken;
		s_horsePetting.brushToken = brushToken;
		s_horsePetting.brushing = brushing;
		s_horsePetting.taming = taming;
		s_horsePetting.playerPosition = player->position;
		s_horsePetting.horsePosition = horse->position;
		s_horsePetting.horseYaw = horse->rotation.z;
		s_horsePetting.enjoyed = HorseAffinity::Get(refID).stage >= HorseAffinityPolicy::Trusted;
		s_horsePetting.restrained = horse->lifeState == Actor::kLifeState_Alive;
		//petting starts outside combat; restoring restraint must not stop a new fight.
		if (s_horsePetting.restrained)
			ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Restrained);
		Log("horse pet: %08X approach requested, third person forced %u", refID, firstPerson ? 1u : 0u);
		return generation == s_petGeneration && s_horsePetting.horseRefID == refID;
	}

	static bool TurnForHorsePet(PlayerCharacter* player, float yaw, float dt)
	{
		float delta = LivingMount::WrapAngle(yaw - player->rotation.z);
		float next = player->rotation.z + HorsePetApproach::TurnStep(delta, dt);
		SetAngleZ(player, player->rotation.x, 0, next);
		return std::fabs(LivingMount::WrapAngle(yaw - next)) < 0.10f;
	}
	static float PetRootScale(Actor* actor)
	{
		auto* root = actor->GetRefNiNode();
		return root ? root->m_transformWorld.scale : 0;
	}

	static void UpdateHorsePetApproach(PlayerCharacter* player, Actor* horse, float dt)
	{
		auto& pet = s_horsePetting;
		unsigned generation = s_petGeneration;
		pet.approachSeconds += dt;
		pet.walk = false;
		if (pet.approachSeconds > 12.0f) {
			const char* noun = MountNounOf(horse);
			StopHorsePetting(false, "approach-timeout");
			char message[64];
			CornerMessage(MountNoun::Expand("Couldn't reach your {mount}. Try again from its side.", noun, message));
			return;
		}
		if (!pet.inputGate.sampled || !player->IsThirdPerson()) return;
		float sn = std::sin(horse->rotation.z), cs = std::cos(horse->rotation.z);
		float playerScale = PetRootScale(player), horseScale = PetRootScale(horse);
		if (!(playerScale > 0 && horseScale > 0) || !std::isfinite(playerScale) || !std::isfinite(horseScale)) {
			StopHorsePetting(false, "invalid-scale");
			return;
		}
		float side = (player->position.x - horse->position.x) * cs - (player->position.y - horse->position.y) * sn;
		float forward = (player->position.x - horse->position.x) * sn + (player->position.y - horse->position.y) * cs;
		if (!pet.route.count || !pet.route.MatchesScale(playerScale, horseScale)) {
			pet.route = HorsePetApproach::Plan(side, forward, playerScale, horseScale);
			pet.waypoint = 0;
			pet.settled = 0;
			pet.progress = {};
		}
		auto point = pet.route.points[pet.waypoint];
		float x = horse->position.x + cs * point.side + sn * point.forward;
		float y = horse->position.y - sn * point.side + cs * point.forward;
		float dx = x - player->position.x, dy = y - player->position.y;
		float distance = std::sqrt(dx * dx + dy * dy);
		pet.lastDistance = distance;
		auto target = pet.route.points[pet.route.count - 1];
		pet.sideError = side - target.side;
		pet.forwardError = forward - target.forward;
		pet.heightError = player->position.z-horse->position.z;
		bool final = pet.waypoint + 1 == pet.route.count;
		if (distance > (final ? HorsePetApproach::kContactArrive : HorsePetApproach::kArrive)) {
			pet.settled = 0;
			bool turned = TurnForHorsePet(player, std::atan2(dx, dy), dt);
			if (generation != s_petGeneration || PlayerCharacter::GetSingleton() != player
				|| ResolveWhistleHorse(pet.horseRefID) != horse) return;
			pet.walk = turned;
			if (pet.progress.Blocked(distance, dt, turned)) {
				const char* noun = MountNounOf(horse);
				StopHorsePetting(false, "approach-blocked");
				char message[72];
				CornerMessage(MountNoun::Expand("Something is in the way. Try petting from the {mount}'s side.", noun, message));
				return;
			}
			s_petStepBudget.store(turned ? HorsePetApproach::StepBudget(distance) : 0, std::memory_order_relaxed);
			return;
		}
		if (!final) { ++pet.waypoint; pet.progress = {}; return; }
		float yaw = horse->rotation.z - pet.route.sign * 1.5707963267948966f;
		TurnForHorsePet(player, yaw, dt);
		if (generation != s_petGeneration || PlayerCharacter::GetSingleton() != player
			|| ResolveWhistleHorse(pet.horseRefID) != horse) return;
		if (std::fabs(LivingMount::WrapAngle(yaw-player->rotation.z)) > HorsePetApproach::kContactYaw) { pet.settled = 0; return; }
		pet.settled += dt;
		if (pet.settled < 0.3f) return;
		pet.heightError = player->position.z - horse->position.z;
		if (!std::isfinite(pet.heightError)) {
			StopHorsePetting(false, "invalid-position");
			return;
		}
		UInt32 refID = pet.horseRefID;
		pet.approaching = false;
		pet.playerPosition = player->position;
		pet.playerYaw = player->rotation.z;
		pet.horsePosition = horse->position;
		pet.horseYaw = horse->rotation.z;
		bool started = HorseReciprocalCare::Begin(refID, pet.route.sign < 0, pet.enjoyed);
		if (generation != s_petGeneration) return;
		if (!started) {
			StopHorsePetting(false, "player-idle-busy");
			CornerMessage("Finish your current action before petting.");
			return;
		}
		Log("horse pet: %08X stroke began after %.2fs, player scale %.3f horse scale %.3f contact error %.3f side %.3f forward %.3f height %.3f",
			refID, pet.approachSeconds, playerScale, horseScale, distance, pet.sideError, pet.forwardError, pet.heightError);
	}

	static bool UpdateHorsePetHolster(PlayerCharacter* player, float dt)
	{
		auto& pet = s_horsePetting;
		pet.walk = false;
		pet.holsterSeconds += dt;
		if (pet.holsterSeconds > 5.0f) {
			StopHorsePetting(false, "holster-timeout");
			CornerMessage("Couldn't finish putting your weapon away. Try petting again.");
			return false;
		}
		if (!pet.inputGate.sampled || !player->IsThirdPerson()) return false;
		BaseProcess* process = player->baseProcess;
		if (!pet.holsterRequested) {
			pet.holsterRequested = true;
			if (process->IsWeaponOut() || process->GetWantsWeaponOut()) {
				Log("horse pet: %08X native holster requested", pet.horseRefID);
				player->SetWantsWeaponOut(false);
				return false;
			}
		}
		if (process->IsWeaponOut() || process->GetWantsWeaponOut()) return false;
		//the drawn flag can clear before the native unequip action finishes.
		switch (process->GetCurrentAction()) {
		case kAnimAction_Equip_Weapon:
		case kAnimAction_Unequip_Weapon:
		case kAnimAction_Reload:
		case kAnimAction_ReloadLoopStart:
		case kAnimAction_ReloadLoopEnd:
		case kAnimAction_ReloadLoop:
			return false;
		default:
			break;
		}
		pet.holstering = false;
		Log("horse pet: %08X weapon ready after %.2fs", pet.horseRefID, pet.holsterSeconds);
		return true;
	}

	void UpdateHorsePetting(float dt, InterfaceManager* ui)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (s_petIdleStopping) {
			HorseReciprocalCare::Update(0);
			player = PlayerCharacter::GetSingleton();
			s_petIdleStopping = HorseReciprocalCare::Busy();
		}
		if (!s_horsePetting.horseRefID) return;
		s_petStepBudget.store(0, std::memory_order_relaxed);
		if (s_horsePetting.cancelControl >= 0 && (s_horsePetting.approaching || s_horsePetting.holstering)) {
			StopHorsePetting(false, "player-input"); return;
		}
		Actor* horse = ResolveWhistleHorse(s_horsePetting.horseRefID);
		bool valid = !s_horsePetting.interrupted && player && horse && !horse->IsDeleted() && !horse->GetDead()
			&& !player->GetDead() && player->baseProcess
			&& !player->pcInCombat && !horse->IsInCombat(false)
			&& !HorseCareDriving() && !HorseCareMounting() && !AnySessionDriving(horse->refID)
			&& !player->GetHasKnockedState() && !player->GetSitSleepState()
			&& !horse->GetHasKnockedState() && !horse->GetSitSleepState()
			&& player->parentCell == horse->parentCell && horse->GetRefNiNode()
			&& player->GetRefNiNode() && !ActorInWater(horse) && !ActorInWater(player);
		if (!valid) { StopHorsePetting(false, "actor-state"); return; }
		NiVector3 horseDelta(horse->position - s_horsePetting.horsePosition.PS());
		if (horseDelta.x * horseDelta.x + horseDelta.y * horseDelta.y + horseDelta.z * horseDelta.z > 36
			|| std::fabs(LivingMount::WrapAngle(horse->rotation.z - s_horsePetting.horseYaw)) > 0.12f) {
			StopHorsePetting(false, "horse-moved");
			return;
		}
		if (!ui || ui->currentMode != 1 || ConsoleIsOpen() || ConfigMenu::IsOpen() || !(dt > 0)) {
			s_horsePetting.walk = false;
			s_horsePetting.inputGate = {};
			return;
		}
		if (s_horsePetting.holstering && !UpdateHorsePetHolster(player, dt)) return;
		if (player->baseProcess->IsWeaponOut() || player->baseProcess->GetWantsWeaponOut()) {
			StopHorsePetting(false, "weapon-drawn");
			return;
		}
		if (s_horsePetting.approaching) { UpdateHorsePetApproach(player, horse, dt); return; }
		if (!player->IsThirdPerson()) { StopHorsePetting(false, "perspective-changed"); return; }
		float sn = std::sin(horse->rotation.z), cs = std::cos(horse->rotation.z);
		float dx = player->position.x-horse->position.x, dy = player->position.y-horse->position.y;
		const auto& route = s_horsePetting.route;
		auto contact = HorsePetApproach::Contact(route.sign, route.playerScale, route.horseScale);
		float sideError = dx * cs - dy * sn - contact.side;
		float forwardError = dx * sn + dy * cs - contact.forward;
		if (!std::isfinite(sideError) || !std::isfinite(forwardError)
			|| !route.MatchesScale(PetRootScale(player), PetRootScale(horse))
			|| std::fabs(sideError) > HorsePetApproach::kContactArrive
			|| std::fabs(forwardError) > HorsePetApproach::kContactArrive
			|| !std::isfinite(player->position.z - horse->position.z)
			|| std::fabs(LivingMount::WrapAngle(horse->rotation.z - s_horsePetting.horseYaw)) > HorsePetApproach::kContactYaw) {
			StopHorsePetting(false, "player-moved");
			return;
		}
		unsigned generation = s_petGeneration;
		SetAngleZ(player, player->rotation.x, 0, s_horsePetting.playerYaw);
		if (generation != s_petGeneration) return;
		s_horsePetting.elapsed += dt;
		if (s_horsePetting.cancelControl >= 0) HorseReciprocalCare::Withdraw();
		auto sample = HorseReciprocalCare::Update(dt);
		if (generation != s_petGeneration) return;
		using Status = HorseReciprocalCare::Status;
		s_horsePetting.playingSeconds = sample.phase;
		if (sample.status == Status::Playing) s_horsePetting.seen = true;
		if (sample.contact) HorseReactions::StandingContact(s_horsePetting.horseRefID, s_horsePetting.brushing);
		if (generation != s_petGeneration) return;
		if (sample.status == Status::Completed) StopHorsePetting(s_horsePetting.cancelControl < 0, "finished");
		else if (sample.status == Status::Cancelled) StopHorsePetting(false, "player-input");
		else if (sample.status == Status::Failed) StopHorsePetting(false, "paired-animation-failed");
	}

	UInt32 HorsePettingRefID() { return s_horsePetting.horseRefID; }
	void InterruptHorsePetting(UInt32 refID) { if (HorsePettingActive(refID)) s_horsePetting.interrupted = true; }
	void ClearSavedHorsePetting() { s_savedPettingHorse = 0; }
	void ResetHorsePetIdleStop() { ++s_petGeneration; s_petStepBudget.store(-1, std::memory_order_relaxed); HorseReciprocalCare::Stop(); s_petIdleStopping = HorseReciprocalCare::Busy(); }
	void SaveHorsePetting(NVSESerializationInterface* ser)
	{
		if (s_horsePetting.restrained && s_horsePetting.horseRefID && ser->OpenRecord('HPET', 1))
			ser->WriteRecord32(s_horsePetting.horseRefID);
	}
	void LoadHorsePetting(NVSESerializationInterface* ser)
	{
		UInt32 refID = ser->ReadRecord32(), resolved = 0;
		if (!s_savedPettingHorse && ser->ResolveRefID(refID, &resolved))
			s_savedPettingHorse = resolved;
	}
	void FinishHorsePetLoad(bool succeeded)
	{
		if (succeeded && s_savedPettingHorse) {
			Actor* horse = ResolveWhistleHorse(s_savedPettingHorse);
			if (horse && !horse->IsDeleted() && horse->GetRestrained()
				&& !HorseIsTethered(horse) && !AnySessionDriving(horse->refID))
				SetVehicleLifeState(horse, Actor::kLifeState_Alive);
		}
		s_savedPettingHorse = 0;
	}
}

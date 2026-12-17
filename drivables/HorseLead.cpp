#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "HorseLead.h"
#include "nvse/GameExtraData.h"
#include "src/CowboyLassoIdentity.h"
#include "CowboyLasso.h"
#include "HorseLeadPolicy.h"
#include "HorseCareAccess.h"
#include "HorseCommandRuntime.h"
#include "HorseOwnership.h"
#include "HorseTethers.h"
#include "HorseMount.h"
#include "HorsePetting.h"
#include "HorseWhistle.h"
#include "HorseCommandMenu.h"
#include "HorseAppearance.h"
#include "HorseStandingGround.h"
#include "HorseAffinity.h"
#include "MountAnimation.h"
#include "LivingMount.h"
#include "ActorAnimationApi.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "audio/ContextActionAudio.h"
#include "EngineUI.h"
#include "RideControls.h"
#include "RideContinuation.h"
#include "RideNavigationAccess.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "Log.h"
#include <atomic>
#include <cmath>
#include <cstring>

namespace Drivables {
	void CornerMessage(const char* message);
}

namespace Drivables::HorseLead {
	constexpr UInt32 kGameControllerCurrent = 0x11F35A8;
	constexpr UInt32 kGameControllerPrevious = 0x11F35B8;
	constexpr UInt32 kUsingGamepadFlag = 0x11F35C8;

	enum ReleaseBit : UInt32 {
		kBitSprint = 1u << 0,
		kBitJump = 1u << 1,
		kBitCrouch = 1u << 2,
		kBitReadyItem = 1u << 3,
		kBitAttack = 1u << 4,
		kBitBoost = 1u << 5,
		kBitPadSprint = 1u << 6,
	};

	struct LeadState {
		UInt32 horseRefID = 0;
		UInt32 baseID = 0;
		HorseLeadPolicy::State motion;
		HorseLeadPolicy::ReleaseGate inputGate;
		MountAnimation::State animState;
		NiVector3 lastPlayerPos = {};
		bool havePlayerPos = false;
		bool restrained = false;
		bool holstering = false;
		float holsterSeconds = 0;
		UInt8 lastGroup = 0xFF;
	};

	static LeadState s_lead;
	static unsigned s_generation = 0;
	static bool s_starting = false;
	static bool s_stopping = false;

	//lock-free snapshots read by CreatureMoveHook and RiderAnim worker/anim hooks
	static std::atomic<UInt32> s_activeHorse{0};
	static std::atomic<float> s_moveWX{0};
	static std::atomic<float> s_moveWY{0};
	static std::atomic<float> s_playerStepCap{-1.0f};
	static std::atomic<UInt32> s_pendingInputRelease{0};
	static_assert(std::atomic<UInt32>::is_always_lock_free);
	static_assert(std::atomic<float>::is_always_lock_free);

	//the lead rope is part of the mount's own model, so a mount without the rope nodes is never offered a lead
	bool Leadable(TESObjectREFR* horse)
	{
		return IsLivingMountActor(horse) && HorseTethers::HasLeadRope(horse);
	}

	static Actor* ResolveLeadHorse(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* horse = (Actor*)form;
		if (horse->IsDeleted() || !IsLivingMountActor(horse)) return nullptr;
		return horse;
	}

	static UInt32 GaitToAnimGroup(HorseLeadPolicy::Gait gait)
	{
		switch (gait) {
			case HorseLeadPolicy::Gait::Walk: return LivingMount::kForwardGroup;
			case HorseLeadPolicy::Gait::Trot: return LivingMount::kFastForwardGroup;
			case HorseLeadPolicy::Gait::Back: return LivingMount::kBackwardGroup;
			case HorseLeadPolicy::Gait::TurnLeft: return LivingMount::kTurnLeftGroup;
			case HorseLeadPolicy::Gait::TurnRight: return LivingMount::kTurnRightGroup;
			default: return LivingMount::kIdleGroup;
		}
	}

	static bool UsableNode(NiAVObject* node)
	{
		if (!node) return false;
		const NiVector3& pos = node->m_transformWorld.translate;
		return std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(pos.z);
	}

	static bool ComputeHandAnchor(PlayerCharacter* player, int handSide, NiVector3& out)
	{
		if (!player) return false;
		if (player->IsThirdPerson()) {
			NiNode* root = player->GetRefNiNode();
			if (root) {
				static NiFixedString rightHand = NiFixedString::Intern("Bip01 R Hand");
				static NiFixedString leftHand = NiFixedString::Intern("Bip01 L Hand");
				NiAVObject* bone = root->GetObjectByName(handSide < 0 ? &leftHand : &rightHand);
				if (UsableNode(bone)) {
					out = bone->m_transformWorld.translate;
					return true;
				}
			}
		}
		float yaw = std::isfinite(player->rotation.z) ? player->rotation.z : 0;
		float fx = std::sin(yaw), fy = std::cos(yaw);
		float rx = std::cos(yaw) * (float)(handSide < 0 ? -1 : 1);
		float ry = -std::sin(yaw) * (float)(handSide < 0 ? -1 : 1);
		//1st-person or missing bone fallback: hip-height side anchor out of the near camera plane
		out.x = player->position.x + rx * 20.0f + fx * 10.0f;
		out.y = player->position.y + ry * 20.0f + fy * 10.0f;
		out.z = player->position.z + 64.0f;
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
	}

	static void PublishVelocity(float wx, float wy)
	{
		s_moveWX.store(std::isfinite(wx) ? wx : 0, std::memory_order_relaxed);
		s_moveWY.store(std::isfinite(wy) ? wy : 0, std::memory_order_relaxed);
	}

	bool Active()
	{
		return s_activeHorse.load(std::memory_order_relaxed) != 0;
	}

	bool Active(UInt32 horseRefID)
	{
		return horseRefID && s_activeHorse.load(std::memory_order_relaxed) == horseRefID;
	}

	UInt32 HorseRefID()
	{
		return s_activeHorse.load(std::memory_order_relaxed);
	}

	bool OwnsMovement(UInt32 horseRefID)
	{
		return Active(horseRefID);
	}

	bool ApplyMove(Actor* actor, float dt, NiVector3* delta)
	{
		if (!actor || !delta || !Active(actor->refID)) return false;
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.5f) {
			delta->x = delta->y = delta->z = 0;
			return true;
		}
		float wx = s_moveWX.load(std::memory_order_relaxed);
		float wy = s_moveWY.load(std::memory_order_relaxed);
		float ch = std::cos(actor->rotation.z), sh = std::sin(actor->rotation.z);
		delta->x = (wx * ch - wy * sh) * dt;
		delta->y = (wx * sh + wy * ch) * dt;
		delta->z = 0;
		return true;
	}

	void LimitPlayerStep(Actor* actor, NiVector3* delta)
	{
		if (!delta || !actor || actor != PlayerCharacter::GetSingleton()) return;
		float cap = s_playerStepCap.load(std::memory_order_relaxed);
		if (cap <= 0) return;
		float len = std::sqrt(delta->x * delta->x + delta->y * delta->y);
		if (len <= cap || len <= 0.0001f) return;
		float scale = cap / len;
		delta->x *= scale;
		delta->y *= scale;
	}

	static bool SameExteriorSpace(TESObjectREFR* a, TESObjectREFR* b)
	{
		if (!a || !b || !a->parentCell || !b->parentCell) return false;
		if (a->parentCell->IsInterior() || b->parentCell->IsInterior()) return false;
		return a->parentCell->worldSpace == b->parentCell->worldSpace;
	}

	static const char* EligibleReason(Actor* horse, PlayerCharacter* player)
	{
		if (!player || !horse || !HorseOwnership::IsStabled(horse->refID)
			|| !HorseCommandCanUseInventory(horse) || HorseCareDriving() || HorseCareMounting()
			|| HorsePettingActive(horse->refID) || player->GetDead() || player->pcInCombat
			|| player->GetSitSleepState() || player->GetHasKnockedState()
			|| horse->GetSitSleepState() || horse->GetHasKnockedState()
			|| !SameExteriorSpace(player, horse)
			|| ActorInWater(horse) || ActorInWater(player)) {
			static char s_reason[64];
			return MountNoun::Expand("You can only lead a calm {mount} outdoors.", MountNounOf(horse), s_reason);
		}
		float dx = horse->position.x - player->position.x;
		float dy = horse->position.y - player->position.y;
		float dist = std::sqrt(dx * dx + dy * dy);
		if (!std::isfinite(dist) || dist > HorseLeadPolicy::kStartMaxDistance)
			return "Move closer to take the lead.";
		return nullptr;
	}

	const char* BeginReason(Actor* horse)
	{
		if (s_starting || s_stopping) return "Finish your current action first.";
		return EligibleReason(horse, PlayerCharacter::GetSingleton());
	}

	void Stop(const char* reason, bool showMessage, const char* message)
	{
		if (!s_lead.horseRefID) {
			if (s_starting) ++s_generation;
			s_activeHorse.store(0, std::memory_order_relaxed);
			PublishVelocity(0, 0);
			s_playerStepCap.store(-1.0f, std::memory_order_relaxed);
			s_pendingInputRelease.store(0, std::memory_order_relaxed);
			return;
		}
		if (s_stopping) return;
		s_stopping = true;

		struct Guard {
			~Guard() { s_stopping = false; }
		} guard;

		const unsigned generation = ++s_generation;
		LeadState old = s_lead;
		s_lead = LeadState();
		s_activeHorse.store(0, std::memory_order_relaxed);
		PublishVelocity(0, 0);
		s_playerStepCap.store(-1.0f, std::memory_order_relaxed);
		s_pendingInputRelease.store(0, std::memory_order_relaxed);

		Actor* horse = ResolveLeadHorse(old.horseRefID);
		if (horse) {
			if (!HorseTethers::Contains(old.horseRefID))
				HorseTethers::ClearLeadRope(horse);
			if (AnimData* anim = horse->GetAnimData())
				RestoreLivingMountAnimRates(anim);
			ClearLivingMountMoveMode(horse);
			StopLivingMountMovement(horse);
			if (old.restrained && generation == s_generation
				&& !horse->IsDeleted() && !horse->GetDead()
				&& horse->lifeState == Actor::kLifeState_Restrained
				&& !AnySessionDriving(old.horseRefID)
				&& !HorseTethers::Contains(old.horseRefID)
				&& !HorseWaitOwnsRestraint(old.horseRefID))
				ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Alive);
		}
		if (showMessage && message && message[0]) CornerMessage(message);
		Log("horse lead: stopped %08X (%s)", old.horseRefID, reason ? reason : "stop");
	}

	bool Begin(Actor* horse)
	{
		if (!Leadable(horse) || (CaptiveIdentity::Created(horse->refID) && !CaptiveIdentity::Base(horse))) return false;
		if (const char* reason = BeginReason(horse)) {
			Log("horse lead: rejected %08X (%s)", horse ? horse->refID : 0, reason);
			CornerMessage(reason);
			return false;
		}
		UInt32 refID = horse->refID;
		if (s_lead.horseRefID) Stop("switch", false);
		horse = ResolveLeadHorse(refID);
		if (!horse || BeginReason(horse)) {
			Log("horse lead: rejected %08X after switch", refID);
			return false;
		}
		s_starting = true;

		struct Guard {
			~Guard() { s_starting = false; }
		} guard;

		const unsigned generation = ++s_generation;

		if (HorseTethers::Contains(refID)) HorseTethers::Release(horse);
		if (generation != s_generation) return false;
		ReleaseHorseWaitForInteraction(refID);
		if (HorseFollowRefID() == refID) ClearHorseFollowPackage(true, "leading");
		if (HorseWhistleRefID() == refID) ClearHorseWhistle(true, "leading");
		if (HorseFeedingRefID()) StopHorseFeeding(true, "leading");
		if (generation != s_generation) return false;

		horse = ResolveLeadHorse(refID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (const char* reason = EligibleReason(horse, player)) {
			Log("horse lead: rejected %08X after prep (%s)", refID, reason);
			return false;
		}

		HorseMount::StopTetherIdle(horse);
		HorseStandingGround::Release(refID);
		StopLivingMountMovement(horse);
		if (generation != s_generation) return false;

		horse = ResolveLeadHorse(refID);
		player = PlayerCharacter::GetSingleton();
		if (!horse || !player || !HorseCommandCanUseInventory(horse)) {
			Log("horse lead: rejected %08X after stop-move", refID);
			return false;
		}

		bool needsHolster = player->baseProcess
			&& (player->baseProcess->IsWeaponOut() || player->baseProcess->GetWantsWeaponOut());
		if (needsHolster) player->SetWantsWeaponOut(false);
		player->autoMove = false;

		s_lead = LeadState();
		s_lead.horseRefID = refID;
		s_lead.baseID = CaptiveIdentity::Base(horse);
		s_lead.holstering = needsHolster;
		s_lead.motion.heading = std::isfinite(horse->rotation.z) ? horse->rotation.z : 0;
		s_lead.motion.handSide = HorseLeadPolicy::ChooseHandSide(0,
			horse->position.x, horse->position.y,
			player->position.x, player->position.y, player->rotation.z);
		s_lead.lastPlayerPos = player->position;
		s_lead.havePlayerPos = true;
		s_lead.restrained = horse->lifeState == Actor::kLifeState_Alive;
		if (s_lead.restrained)
			ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Restrained);
		if (generation != s_generation) return false;

		s_activeHorse.store(refID, std::memory_order_relaxed);
		PublishVelocity(0, 0);
		s_pendingInputRelease.store(0, std::memory_order_relaxed);

		NiVector3 anchor;
		if (ComputeHandAnchor(player, s_lead.motion.handSide, anchor))
			HorseTethers::UpdateLeadRope(horse, anchor, HorseLeadPolicy::kMaxRopeSag);
		ContextActionAudio::PlayAt(horse->position, ContextActionAudio::Cue::Untether);
		char leading[64];
		CornerMessage(MountNoun::Expand("Leading {mount}. Sprint or jump to let go.", MountNounOf(horse), leading));
		Log("horse lead: started %08X side %d", refID, s_lead.motion.handSide);
		return true;
	}

	void InjectInput(OSInputGlobals* input)
	{
		if (!Active() || !input || HorseCareDriving() || HorseCareMounting()) return;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !ui || ui->currentMode != 1 || ConsoleIsOpen()
			|| ConfigMenu::IsOpen() || HorseCommandMenu::IsOpen())
			return;

		//read raw hardware state before ForceControl(Run) so we never self-trigger on our own walk clamp
		bool gamepad = *(UInt8*)kUsingGamepadFlag != 0;
		UInt32 down = 0;
		if (input->GetControlState(eCtrlID_Run, kKeyState_Held)) down |= kBitSprint;
		if (input->GetControlState(eCtrlID_Jump, kKeyState_Held)) down |= kBitJump;
		if (input->GetControlState(eCtrlID_Crouch, kKeyState_Held)) down |= kBitCrouch;
		if (input->GetControlState(eCtrlID_ReadyItem, kKeyState_Held)) down |= kBitReadyItem;
		if (input->GetControlState(eCtrlID_Attack, kKeyState_Held)) down |= kBitAttack;
		if (gamepad) {
			const volatile XINPUT_GAMEPAD_EX* pad = (const volatile XINPUT_GAMEPAD_EX*)kGameControllerCurrent;
			if (pad->wButtons & kXboxMask_LS_BUTTON) down |= kBitPadSprint;
		}

		UInt32 trigger = s_lead.inputGate.Update(down);
		if (trigger) {
			s_pendingInputRelease.store(trigger, std::memory_order_relaxed);
			s_playerStepCap.store(-1.0f, std::memory_order_relaxed);
			return;
		}

		//prevent auto-run toggle while leading; clamp walk pace cleanly
		SuppressMappedControl(input, eCtrlID_AutoMove);
		SuppressMappedControl(input, eCtrlID_AlwaysRun);
		if (gamepad) {
			auto* pad = (XINPUT_GAMEPAD_EX*)kGameControllerCurrent;
			auto* prev = (XINPUT_GAMEPAD_EX*)kGameControllerPrevious;
			HorseLeadPolicy::ClampGamepadWalkStick(pad->sThumbLX, pad->sThumbLY);
			HorseLeadPolicy::ClampGamepadWalkStick(prev->sThumbLX, prev->sThumbLY);
		} else if (player->alwaysRun) {
			input->ForceControl(eCtrlID_Run);
		}
	}

	void Update(float dt, InterfaceManager* ui)
	{
		UInt32 refID = s_lead.horseRefID;
		if (!refID) return;
		if (!std::isfinite(dt) || dt < 0) dt = 0;

		UInt32 released = s_pendingInputRelease.exchange(0, std::memory_order_relaxed);
		if (released) {
			const char* msg = (released & (kBitSprint | kBitBoost | kBitPadSprint))
				? "Released lead."
				: nullptr;
			Stop("player-input", msg != nullptr, msg);
			return;
		}

		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		Actor* horse = ResolveLeadHorse(refID);
		if (!player || !horse || player->GetDead() || horse->GetDead()
			|| HorseCareDriving() || HorseCareMounting() || HorsePettingActive(refID)
			|| HorseTethers::Contains(refID) || AnySessionDriving(refID)) {
			Stop("state-ended", false);
			return;
		}
		if (player->pcInCombat || LivingMountHostile(horse)) {
			char message[64];
			Stop("combat", true, MountNoun::Expand("Your {mount} pulled free in the commotion.", MountNounOf(horse), message));
			return;
		}
		if (player->GetSitSleepState() || player->GetHasKnockedState()
			|| horse->GetSitSleepState() || horse->GetHasKnockedState()
			|| ActorInWater(player) || ActorInWater(horse)) {
			Stop("unsafe-state", true, "Released lead.");
			return;
		}
		if (!SameExteriorSpace(player, horse)) {
			Stop("cell-change", false);
			return;
		}
		//pause velocity while menus/wheel/console are open so the horse never drifts
		bool gameplay = ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !ConsoleIsOpen() && !ConfigMenu::IsOpen() && !HorseCommandMenu::IsOpen();
		if (!gameplay) {
			PublishVelocity(0, 0);
			s_playerStepCap.store(-1.0f, std::memory_order_relaxed);
			s_lead.inputGate.Reset();
			return;
		}
		if (s_lead.holstering) {
			if (!player->baseProcess || (!player->baseProcess->IsWeaponOut() && !player->baseProcess->GetWantsWeaponOut())) {
				s_lead.holstering = false;
			} else {
				s_lead.holsterSeconds += dt;
				if (s_lead.holsterSeconds > 3.5f) {
					Stop("holster-timeout", true, "Released lead.");
					return;
				}
			}
		} else if (player->baseProcess
			&& (player->baseProcess->IsWeaponOut() || player->baseProcess->GetWantsWeaponOut())) {
			Stop("weapon-drawn", true, "Released lead.");
			return;
		}

		const unsigned generation = s_generation;
		auto horseToken = RideContinuation::Capture(horse);
		auto playerToken = RideContinuation::Capture(player);
		auto valid = [&]() {
			return s_generation == generation && s_lead.horseRefID == refID
				&& RideContinuation::Current(horseToken)
				&& RideContinuation::Current(playerToken);
		};

		if (horse->lifeState != Actor::kLifeState_Restrained) {
			ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Restrained);
			if (!valid()) return;
		}

		float playerSpeed = 0;
		if (s_lead.havePlayerPos && dt > 0.0001f) {
			float pdx = player->position.x - s_lead.lastPlayerPos.x;
			float pdy = player->position.y - s_lead.lastPlayerPos.y;
			playerSpeed = std::sqrt(pdx * pdx + pdy * pdy) / dt;
		}
		s_lead.lastPlayerPos = player->position;
		s_lead.havePlayerPos = true;
		s_playerStepCap.store(dt > 0 ? HorseLeadPolicy::kPlayerWalkCapUnits * dt : -1.0f,
			std::memory_order_relaxed);

		Config* profile = ProfileForForm(horse->baseForm->refID);
		HorseLeadPolicy::Input in;
		in.horseX = horse->position.x;
		in.horseY = horse->position.y;
		in.playerX = player->position.x;
		in.playerY = player->position.y;
		in.playerYaw = player->rotation.z;
		in.playerSpeed = playerSpeed;
		in.walkAnimSpeed = profile && profile->animSpeedBase > 20.0f ? profile->animSpeedBase : HorseLeadPolicy::kWalkSpeed;
		in.trotAnimSpeed = profile && profile->mountRunAnimSpeed > in.walkAnimSpeed ? profile->mountRunAnimSpeed : 240.0f;

		s_lead.motion.heading = std::isfinite(horse->rotation.z) ? horse->rotation.z : s_lead.motion.heading;
		HorseLeadPolicy::Output out = HorseLeadPolicy::Step(s_lead.motion, in, dt);
		if (out.broken != HorseLeadPolicy::BreakReason::None) {
			Stop(out.broken == HorseLeadPolicy::BreakReason::Stretched ? "stretched" : "blocked",
				true, "The lead slipped free.");
			return;
		}

		PublishVelocity(out.worldX, out.worldY);
		SetAngleZ(horse, 0, 0, out.heading);
		if (!valid()) return;

		UInt32 group = GaitToAnimGroup(out.gait);
		SetLivingMountMoveMode(horse, group);
		if (group != s_lead.lastGroup) {
			MountAnimation::Present(s_lead.animState, horse, group);
			s_lead.lastGroup = (UInt8)group;
		}
		if (!valid()) return;
		if (AnimData* anim = horse->GetAnimData()) {
			if (BSAnimGroupSequence* seq = anim->animSequence[AnimData::kSequence_Movement])
				SetSequenceFrequency(seq, out.animFrequency);
		}

		NiVector3 anchor;
		if (ComputeHandAnchor(player, s_lead.motion.handSide, anchor)) {
			float rdx = anchor.x - horse->position.x;
			float rdy = anchor.y - horse->position.y;
			float ropeDist = std::sqrt(rdx * rdx + rdy * rdy);
			HorseTethers::UpdateLeadRope(horse, anchor, HorseLeadPolicy::RopeSag(ropeDist));
		}
	}

	bool HitchToPost(TESObjectREFR* post)
	{
		UInt32 refID = s_lead.horseRefID;
		if (!refID || !HorseTethers::IsPost(post)) return false;
		UInt32 postID = post->refID;
		NiVector3 postPos = post->position;
		Actor* horse = ResolveLeadHorse(refID);
		if (!horse || horse->IsDeleted() || horse->GetDead()
			|| !SameExteriorSpace(horse, post)) {
			Stop("hitch-invalid", false);
			return false;
		}
		float dx = horse->position.x - postPos.x;
		float dy = horse->position.y - postPos.y;
		float dz = horse->position.z - postPos.z;
		char message[64];
		const char* noun = MountNounOf(horse);
		if (dx * dx + dy * dy + dz * dz > 450.0f * 450.0f) {
			CornerMessage(MountNoun::Expand("Bring your {mount} closer to the hitching rail.", noun, message));
			return false;
		}
		Stop("hitched", false);
		bool attached = HorseTethers::Attach(refID, postID, AnySessionDriving,
			RideNavigationAccess::GroundContext());
		if (attached) {
			PlayOneShotVol("Data\\Sound\\fx\\drivables\\hap_horse\\tether.wav",
				1.0f, &postPos);
			CornerMessage(MountNoun::Expand("{Mount} tethered.", noun, message));
			Log("horse lead: hitched %08X to post %08X", refID, postID);
			return true;
		}
		CornerMessage("This hitching post is full.");
		return false;
	}

	void Interrupt(UInt32 horseRefID, const char* reason)
	{
		if (!s_lead.horseRefID) return;
		if (horseRefID && s_lead.horseRefID != horseRefID) return;
		Stop(reason ? reason : "interrupted", false);
	}

	struct SavedLead {
		UInt32 id, base, restrained;
	};

	static SavedLead s_beforeLoad, s_loaded;
	static bool s_loading;

	static SavedLead Snapshot()
	{
		auto* horse = ResolveLeadHorse(s_lead.horseRefID);
		if (!horse || !horse->baseForm)
			return s_lead.restrained ? SavedLead{s_lead.horseRefID, s_lead.baseID, 1} : SavedLead{};
		return {horse->refID, CaptiveIdentity::Base(horse), s_lead.restrained ? 1u : 0u};
	}

	void Save(NVSESerializationInterface* ser)
	{
		SavedLead lead = Snapshot();
		if (ser && lead.id && ser->OpenRecord('DLHD', 1)) ser->WriteRecordData(&lead, sizeof(lead));
	}

	void BeginLoad()
	{
		if (s_loading) return;
		s_beforeLoad = Snapshot();
		s_loaded = {};
		s_loading = true;
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		SavedLead saved;
		if (!ser || !s_loading || s_loaded.id || version != 1 || length != sizeof(saved)
			|| ser->ReadRecordData(&saved, sizeof(saved)) != sizeof(saved) || saved.restrained > 1) return;
		UInt32 id = 0, base = 0;
		if (CaptiveIdentity::Resolve(ser, saved.id, saved.base, id, base))
			s_loaded = {id, base, saved.restrained};
		else if (saved.restrained && CaptiveIdentity::ResolveReference(ser, saved.id, id))
			s_loaded = {id, 0, 1};
	}

	void OnPostLoad(bool succeeded)
	{
		if (!s_loading) return;
		s_loading = false;
		SavedLead lead = succeeded ? s_loaded : s_beforeLoad;
		s_loaded = s_beforeLoad = {};
		auto* horse = ResolveLeadHorse(lead.id);
		if (!horse) {
			if (lead.restrained && !LookupForm(lead.id)) CowboyLasso::OweHorse(lead.id, lead.base, !succeeded);
			return;
		}
		if ((!succeeded && !CaptiveIdentity::Matches(horse, lead.base)) || horse->GetDead()
			|| HorseTethers::Contains(lead.id) || HorseWaitOwnsRestraint(lead.id) || CowboyLasso::OwnsHorseMovement(lead.id)) return;
		if (succeeded || AnySessionDriving(lead.id)) {
			if (lead.restrained && horse->lifeState == Actor::kLifeState_Restrained)
				ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Alive);
			return;
		}
		++s_generation;
		s_lead = LeadState();
		s_lead.horseRefID = lead.id;
		s_lead.baseID = lead.base;
		s_lead.restrained = lead.restrained != 0;
		s_lead.motion.heading = std::isfinite(horse->rotation.z) ? horse->rotation.z : 0;
		s_activeHorse.store(lead.id, std::memory_order_relaxed);
		if (s_lead.restrained && horse->lifeState == Actor::kLifeState_Alive)
			ThisCall<void>(kAddr_SetLifeState, horse, Actor::kLifeState_Restrained);
	}

	void OnWorldReset()
	{
		if (s_lead.horseRefID) Stop("world-reset", false);
		else {
			s_activeHorse.store(0, std::memory_order_relaxed);
			PublishVelocity(0, 0);
			s_playerStepCap.store(-1.0f, std::memory_order_relaxed);
			s_pendingInputRelease.store(0, std::memory_order_relaxed);
		}
	}
}

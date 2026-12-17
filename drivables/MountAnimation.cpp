#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "MountAnimation.h"
#include "RideContinuation.h"
#include "Config.h"
#include "ActorAnimationApi.h"
#include "LivingMount.h"
#include "HorseAnimClock.h"
#include "HorseMotion.h"
#include "MountSolo.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables
{
	Config* ProfileForForm(UInt32 formID);
	UInt8* GetVehicleAnimData(Actor* veh)
	{
		return (UInt8*)veh->GetAnimData();
	}

	const char* LivingMountSlotText(Actor* mount)
	{
		static char text[64];
		AnimData* animData = (AnimData*)GetVehicleAnimData(mount);
		BSAnimGroupSequence* held = animData
			? animData->animSequence[AnimData::kSequence_Movement] : nullptr;
		if (!held) snprintf(text, sizeof(text), "slot empty");
		else snprintf(text, sizeof(text), "slot %u state %u",
			animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF, held->state);
		return text;
	}

	void RestoreLivingMountAnimRates(AnimData* animData)
	{
		if (!animData) return;
		//native blendsequence retains the released movement in animSeq100, and
		//activation reuses its frequency. restore both before losing the slot.
		SetSequenceFrequency(animData->animSequence[AnimData::kSequence_Movement], 1.0f);
		SetSequenceFrequency(animData->animSeq100, 1.0f);
	}

	UInt32 LivingMountMoveMode(UInt32 animationGroup)
	{
		if (animationGroup == LivingMount::kForwardGroup
			|| animationGroup == LivingMount::kLeftGroup
			|| animationGroup == LivingMount::kRightGroup)
			return ActorMover::kMoveFlag_Forward | ActorMover::kMoveFlag_Walking;
		if (animationGroup == LivingMount::kFastForwardGroup
			|| animationGroup == LivingMount::kFastBackwardGroup
			|| animationGroup == LivingMount::kFastLeftGroup
			|| animationGroup == LivingMount::kFastRightGroup
			|| animationGroup == LivingMount::kDodgeLeftGroup
			|| animationGroup == LivingMount::kDodgeRightGroup
			|| animationGroup == LivingMount::kDodgeForwardGroup
			|| animationGroup == LivingMount::kJumpLoopForwardGroup
			|| animationGroup == LivingMount::kJumpLoopBackwardGroup
			|| animationGroup == LivingMount::kDodgeBackGroup
			|| animationGroup == LivingMount::kJumpLoopLeftGroup
			|| animationGroup == LivingMount::kJumpLoopRightGroup)
			return ActorMover::kMoveFlag_Forward | ActorMover::kMoveFlag_Running;
		if (animationGroup == LivingMount::kBackwardGroup)
			return ActorMover::kMoveFlag_Backward | ActorMover::kMoveFlag_Walking;
		return 0;
	}

	bool SetLivingMountMoveMode(Actor* mount, UInt32 animationGroup)
	{
		if (!mount || !mount->actorMover) return false;
		UInt32 mode = LivingMountMoveMode(animationGroup);
		if (!mount->actorMover->forcedMoveMode || mount->actorMover->forcedMovementFlags != mode)
			mount->actorMover->ForceMoveMode(mode);
		return true;
	}

	void ClearLivingMountMoveMode(Actor* mount)
	{
		if (mount && mount->actorMover)
			mount->actorMover->ClearForcedMoveMode();
	}

	//a mount taken mid-walk keeps its own path and move preference, and the engine
	//re-plays the walk over a released idle slot. ActorMover::Update runs on the ai
	//linear task thread, so the path is never touched from here, the mover's stop
	//request byte (+0x72) is set and its own update clears the handler and resets
	//itself on its thread, the preference mask is ActorMover::ClearMoveModePreference
	void StopLivingMountMovement(Actor* mount)
	{
		ActorMover* mover = mount ? mount->actorMover : nullptr;
		if (!mover) return;
		UInt32 before = mover->movementFlags1;
		bool pathing = mover->pathHandler != nullptr;
		if (pathing) mover->byte72 = 1;
		mover->ClearMoveModePreference(0xFFFFFFFF);
		Log("mount: own movement stop %s, preference %08X -> %08X published %08X pathing failed %u",
			pathing ? "requested" : "not needed", before, mover->movementFlags1,
			mover->movementFlags2, mover->bPathingFailed);
	}
}
namespace Drivables::MountAnimation
{
	static UInt32 PresentedGroup(Actor* mount, UInt32 group)
	{
		if (HorseMotion::GaitForGroup(group) == HorseMotion::GaitCount) return group;
		Config* profile = mount && mount->baseForm ? ProfileForForm(mount->baseForm->refID) : nullptr;
		return profile && profile->mountContinuousCanter && profile->mountRiderAnim && profile->mountRiderPhaseCarry
				&& HorseMotion::Prepared(mount, HorseMotion::GaitForGroup(group))
			? HorseMotion::StraightGroup(group)
			: group;
	}
	bool Play(State& state, Actor* veh, UInt32 groupID)
	{
		constexpr UInt32 kModified_Animation = 0x10000000;
		//some node-driven rigs still retain movement kfs
		Config* profile = veh && veh->baseForm ? ProfileForForm(veh->baseForm->refID) : nullptr;
		if (profile && !profile->creatureAnims) return true;
		AnimData* animData = (AnimData*)GetVehicleAnimData(veh);
		if (!animData) return false;
		auto continuation = RideContinuation::Capture(veh, animData);
		UInt32 fullID = ((UInt16(__thiscall*)(Actor*, UInt32, UInt32, UInt32, AnimData*))kAddr_GetGroupIDVariant)(veh, groupID, 0, 0, animData);
		BSAnimGroupSequence* before = animData->animSequence[AnimData::kSequence_Movement];
		float beforeTime = before ? before->lastScaledTime : 0;
		float beforeDur = before ? before->endKeyTime - before->beginKeyTime : 0;
		bool beforeLoops = before && before->cycleType == NiControllerSequence::kCycle_Loop;
		UInt32 beforeGroup = animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF;
		bool activeTrot = groupID == LivingMount::kFastForwardGroup && beforeGroup == groupID
			&& before && before->state == NiControllerSequence::kState_Animating;
		char beforeName[260];
		strncpy_s(beforeName, before && before->sequenceName ? before->sequenceName : "none", _TRUNCATE);
		if (profile && profile->livingMount) state.livingMountCarryPending = false;
		//Animation::StartGroup 0x4949A0 returns null for an npc movement-slot switch
		//while the slot's sequence is still easing in, the caller retries next frame
		void* accepted = ((void*(__thiscall*)(AnimData*, UInt32, UInt32, UInt32, UInt32))kAddr_AnimDataPlayGroup)(animData, fullID, 1, (UInt32)-1, (UInt32)-1);
		//knvse's synchronous play handler can end the ride or replace its actor data
		if (!RideContinuation::Current(continuation) || !accepted) return false;
		//config reload can replace the profile without changing the ride
		profile = veh->baseForm ? ProfileForForm(veh->baseForm->refID) : nullptr;
		if (profile && profile->livingMount) {
			//the engine starts the new gait clip at frame zero, so the stride jumps on
			//every curve switch. local time is (clock + offset) * frequency with the
			//offset set to minus the activation clock, so the new clip is pushed to the
			//old clip's stride phase, normalised by clip length across gaits
			BSAnimGroupSequence* after = animData->animSequence[AnimData::kSequence_Movement];
			float afterDur = after ? after->endKeyTime - after->beginKeyTime : 0;
			float carried = 0;
			//native playback can restart the active trot in place under the canter overlay
			bool replayedTrot = activeTrot && after && before == after && beforeDur == afterDur
				&& (animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF) == groupID;
			if (profile->mountRiderPhaseCarry && before && after && (before != after || replayedTrot)
				&& beforeLoops && after->cycleType == NiControllerSequence::kCycle_Loop
				&& !LivingMount::IsAirGroup(beforeGroup) && !LivingMount::IsAirGroup(groupID)
				&& beforeDur > 0.01f && afterDur > 0.01f) {
				float phase = fmodf(beforeTime / beforeDur, 1.0f);
				if (phase < 0) phase += 1.0f;
				carried = phase * afterDur;
				//seed once the frame's frequency is known; don't write only the cached phase.
				float now = animData->timePassed;
				state.livingMountCarryPending = true;
				state.livingMountCarryPhase = carried;
				state.livingMountCarryClock = now;
			}
			Log("mount: gait switch %s t %.3f/%.3f -> %s t %.3f/%.3f carried %.3f state %u",
				beforeName, beforeTime, beforeDur,
				after && after->sequenceName ? after->sequenceName : "none",
				after ? after->lastScaledTime : 0, afterDur, carried,
				after ? after->state : 0xFFFFFFFFu);
		}
		ThisCall(0x84A690, BGSSaveLoadGame::GetSingleton(), veh, kModified_Animation, 0);
		QueueAnimAction(veh, kAnimAction_Force_Script_Anim, animData->animSequence[AnimData::kSequence_Movement]);
		veh->SetAltered(true);
		return true;
	}

	bool Present(State& state, Actor* mount, UInt32 groupID)
	{
		if (!mount) return false;
		AnimData* animData = (AnimData*)GetVehicleAnimData(mount);
		RestoreLivingMountAnimRates(animData);
		if (groupID != LivingMount::kIdleGroup) {
			if (animData && LivingMount::IsAirGroup(groupID)
				&& (animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF) != groupID)
				//a physical transition cannot wait for the outgoing npc gait's ease-in.
				animData->BlendSequence(AnimData::kSequence_Movement);
			return Play(state, mount, groupID);
		}
		if (animData && animData->animSequence[AnimData::kSequence_Movement])
			animData->BlendSequence(AnimData::kSequence_Movement);
		BaseProcess* process = mount->baseProcess;
		if (process && process->GetCurrentAction() == kAnimAction_Force_Script_Anim)
			QueueAnimAction(mount, kAnimAction_None, nullptr);
		if (!animData) return false;
		mount->SetAltered(true);
		BSAnimGroupSequence* held = animData->animSequence[AnimData::kSequence_Movement];
		bool released = !held || held->state == NiControllerSequence::kState_Inactive
			|| held->state == NiControllerSequence::kState_EaseOut;
		Log("mount: movement released to idle%s", released ? "" : ", slot still busy");
		return released;
	}
	Frame Player(State& state, Actor* mount, UInt8& currentGroup, const Frame& desired,
		const Presentation& input, float animationSpeed, float dt)
	{
		auto continuation = RideContinuation::Capture(mount);
		UInt32 presentedGroup = PresentedGroup(mount, desired.group);
		if (!RideContinuation::Current(continuation)) return desired;
		float presentedFrequency = presentedGroup == LivingMount::kJumpStartGroup
			|| presentedGroup == LivingMount::kJumpLoopGroup
			|| presentedGroup == LivingMount::kJumpLandGroup
			? 1.0f : desired.frequency;
		//the engine clears the movement slot when a special idle plays on the horse and
		//never puts the gait back, so an empty slot while moving is presented again and
		//logged with what last played over the horse
		if (AnimData* slotData = (AnimData*)GetVehicleAnimData(mount)) {
			bool slotEmpty = !slotData->animSequence[AnimData::kSequence_Movement];
			bool overlay = input.solo != 0xFF || input.actionLocked;
			if (slotEmpty && !overlay && presentedGroup != LivingMount::kIdleGroup
				&& currentGroup == presentedGroup) {
				state.livingMountSlotEmptySeconds += dt;
				if (state.livingMountSlotEmptySeconds > 0.03f) {
					Log("mount: movement slot empty %.2fs wanting %u at %.0f u/s, %s %.2fs ago, presenting again",
						state.livingMountSlotEmptySeconds, presentedGroup, fabsf(input.speed),
						input.lastOverlay, input.sinceOverlay);
					currentGroup = 0xFF;
					state.livingMountSlotEmptySeconds = 0;
				}
			}
			else state.livingMountSlotEmptySeconds = 0;
		}
		//a movement-slot switch ends any special idle on the horse, so a transition,
		//turn or paired action holds the gait it started on until it has finished
		if (input.solo != 0xFF) presentedGroup = input.soloHold;
		else if (input.actionLocked && currentGroup != 0xFF) presentedGroup = currentGroup;
		if (input.swimming) presentedGroup = LivingMount::kIdleGroup;
		if (presentedGroup == LivingMount::kIdleGroup) presentedFrequency = 1.0f;
		else if (IsMountWalkEndClip(input.solo) && animationSpeed > 0)
			presentedFrequency = LivingMount::Clamp(std::fabs(input.speed) / animationSpeed, 0.05f, 3.0f);
		static UInt8 s_deferredGroup = 0xFF;
		static float s_deferredSeconds = 0;
		if (presentedGroup != currentGroup) {
			bool accepted = Present(state, mount, presentedGroup);
			if (!RideContinuation::Current(continuation)) return { presentedGroup, presentedFrequency };
			if (accepted) {
				if (s_deferredGroup == presentedGroup)
					Log("mount: gait %u accepted after %.2fs", presentedGroup,
						s_deferredSeconds);
				s_deferredGroup = 0xFF;
				currentGroup = (UInt8)presentedGroup;
			}
			else {
				if (s_deferredGroup != presentedGroup) {
					s_deferredGroup = (UInt8)presentedGroup;
					s_deferredSeconds = 0;
					AnimData* animData = (AnimData*)GetVehicleAnimData(mount);
					BSAnimGroupSequence* held = animData ? animData->animSequence[1] : nullptr;
					Log("mount: gait %u deferred, slot holds %u in state %u",
						presentedGroup, animData ? animData->animGroupIDs[1] & 0xFF : 0xFF,
						held ? held->state : 0xFFFFFFFFu);
				}
				s_deferredSeconds += dt;
			}
		}
		else s_deferredGroup = 0xFF;
		if (AnimData* animData = (AnimData*)GetVehicleAnimData(mount))
			if (BSAnimGroupSequence* sequence = animData->animSequence[1])
			{
				SetSequenceFrequency(sequence, presentedFrequency);
				HorseAnimClock::DriveLoop(sequence);
				if (state.livingMountCarryPending) {
					state.livingMountCarryPending = false;
					HorseAnimClock::SeedPhase(sequence, state.livingMountCarryPhase, state.livingMountCarryClock);
				}
			}
		//dev diagnostic: a stride jump is a local-time step that does not match the
		//frame's expected advance, wraps at the clip end excepted
		{
			static BSAnimGroupSequence* s_strideSeq = nullptr;
			static float s_stridePrev = 0;
			static float s_strideLogThrottle = 0;
			s_strideLogThrottle -= dt;
			AnimData* strideData = (AnimData*)GetVehicleAnimData(mount);
			BSAnimGroupSequence* strideSeq = strideData ? strideData->animSequence[1] : nullptr;
			if (strideSeq && strideSeq == s_strideSeq) {
				float dur = strideSeq->endKeyTime - strideSeq->beginKeyTime;
				float step = strideSeq->lastScaledTime - s_stridePrev;
				if (dur > 0.01f && step < -dur * 0.5f) step += dur;
				float expected = dt * strideSeq->frequency;
				if (fabsf(step - expected) > 0.05f && s_strideLogThrottle <= 0) {
					s_strideLogThrottle = 1.0f;
					Log("mount: stride jump %.3f expected %.3f at t %.3f/%.3f freq %.2f local %.3f offset %.3f",
						step, expected, strideSeq->lastScaledTime, dur, strideSeq->frequency,
						strideSeq->lastTime, strideSeq->offset);
				}
			}
			s_strideSeq = strideSeq;
			s_stridePrev = strideSeq ? strideSeq->lastScaledTime : 0;
		}
		return { presentedGroup, presentedFrequency };
	}
	Frame Ai(State& state, Actor* mount, UInt8& currentGroup, const Frame& desired, float dt)
	{
		auto continuation = RideContinuation::Capture(mount);
		UInt32 presentedGroup = PresentedGroup(mount, desired.group);
		if (!RideContinuation::Current(continuation)) return desired;
		float presentedFrequency = desired.frequency;
		if (presentedGroup != currentGroup) {
			bool accepted = Present(state, mount, presentedGroup);
			if (!RideContinuation::Current(continuation)) return { presentedGroup, presentedFrequency };
			if (accepted) {
				if (state.livingMountDeferredGroup == presentedGroup)
					Log("ai: mount gait %u accepted after %.2fs", presentedGroup,
						state.livingMountDeferredSeconds);
				state.livingMountDeferredGroup = 0xFF;
				currentGroup = (UInt8)presentedGroup;
			}
			else {
				if (state.livingMountDeferredGroup != presentedGroup) {
					state.livingMountDeferredGroup = (UInt8)presentedGroup;
					state.livingMountDeferredSeconds = 0;
				}
				state.livingMountDeferredSeconds += dt;
			}
		}
		else state.livingMountDeferredGroup = 0xFF;
		if (AnimData* animData = (AnimData*)GetVehicleAnimData(mount))
			if (BSAnimGroupSequence* sequence = animData->animSequence[1])
			{
				SetSequenceFrequency(sequence, presentedFrequency);
				HorseAnimClock::DriveLoop(sequence);
				if (state.livingMountCarryPending) {
					state.livingMountCarryPending = false;
					HorseAnimClock::SeedPhase(sequence, state.livingMountCarryPhase, state.livingMountCarryClock);
				}
			}
		//the engine can hand the slot a movement clip again while idle is held, the
		//idle edge is then presented again next frame and the deferral log says so
		if (presentedGroup == LivingMount::kIdleGroup && currentGroup == LivingMount::kIdleGroup)
			if (AnimData* animData = (AnimData*)GetVehicleAnimData(mount))
				if (BSAnimGroupSequence* held = animData->animSequence[AnimData::kSequence_Movement])
					if (held->state == NiControllerSequence::kState_Animating
						|| held->state == NiControllerSequence::kState_EaseIn) {
						Log("mount: idle slot re-taken by %s state %u, releasing again",
							held->sequenceName ? held->sequenceName : "?", held->state);
						currentGroup = 0xFF;
					}
		return { presentedGroup, presentedFrequency };
	}

}

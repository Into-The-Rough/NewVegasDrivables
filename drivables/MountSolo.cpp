#include "nvse/GameAPI.h"
#include "Hints.h"
#include "RideControls.h"
#include "nvse/GameObjects.h"
#include "MountSolo.h"
#include "RideContinuation.h"
#include "MountAnimation.h"
#include "Config.h"
#include "MountAbility.h"
#include "Log.h"
#include <cmath>
namespace Drivables
{
	bool KeyHeld(UInt32 scanCode);
	void ResetMountKickContext();
	void DeliverMountKick(Actor* mount, PlayerCharacter* rider, bool front);
}
namespace Drivables::MountSolo
{
	float Update(State& state, Actor* mount, PlayerCharacter* pc, const Config& config,
		const LivingMount::State& motion, const LivingMount::Input& command, Input input, float dt)
	{
		//horse-only clips over the gait: a first stride, a last stride, and the pack's
		//135 and 180 degree turns when the view asks for a sharp change. the turn
		//clips lost their root yaw in the bake, so the sweep turns the heading under them
		float sweepYaw = HorseMount::ActionSweepRate();
		state.livingMountSoloSweepReleased = false;
		float walkTop = config.mountRunThreshold > 0 ? config.mountRunThreshold * 0.875f : 0;
		if (state.livingMountSoloCooldown > 0) state.livingMountSoloCooldown -= dt;
		//the horn key kicks: forward held strikes with the front legs, a steer key kicks
		//with that side's hind leg, plain is the double barrel. slow or standing only.
		//a profile horn clip takes the key over the kicks, its run clip takes the key above a walk
		bool hornClip = MountAbility::HornClip(config);
		bool slow = walkTop > 0 && std::fabs(motion.speed) < walkTop;
		bool hornRun = walkTop > 0 && !slow && MountAbility::HornRunClip(config);
		bool kickKey = MountAbility::Horn(config) && !input.mountPhase && RideControls::Held(RideControls::Action::Horn);
		bool kickPressed = kickKey && !state.livingMountKickKeyDown;
		state.livingMountKickKeyDown = kickKey;
		if (kickPressed && !input.patActive && state.livingMountSolo == 0xFF && input.panic <= 0 && !input.swimming
			&& (!input.actionLocked || HorseMount::PivotActive())
			&& input.onGround && !input.inAir && !input.jumping && (slow ? hornClip || MountAbility::Kick(config) : hornRun)) {
			//a steer key at a stop is a pivot pair, the kick ends it and plays over it
			if (HorseMount::ReleasePivot()) Log("mount: kick ends the pivot");
			UInt8 want = hornRun                                        ? (UInt8)HorseMount::kSoloMountHornRun
				: hornClip                                              ? (UInt8)HorseMount::kSoloMountHorn
				: RideControls::Held(RideControls::Action::MoveForward) ? (UInt8)HorseMount::kSoloAttackFrontLegs
				: RideControls::Held(RideControls::Action::MoveRight)   ? (UInt8)HorseMount::kSoloAttackBackLegRight
				: RideControls::Held(RideControls::Action::MoveLeft)    ? (UInt8)HorseMount::kSoloAttackBackLeg
																		: (UInt8)HorseMount::kSoloAttackBackLegs;
			if (HorseMount::PlaySoloClip(mount, want, &config)) {
				state.livingMountSolo = want;
				state.livingMountSoloFrequency = 1.0f;
				state.livingMountSoloLength = HorseMount::SoloClipSeconds(want, &config);
				state.livingMountSoloTimer = state.livingMountSoloLength;
				state.livingMountSoloRate = 0;
				ResetMountKickContext();
				input.panic = 0;
				input.swimming = false;
				state.livingMountSoloStruck = false;
				state.livingMountSoloHold = std::fabs(motion.speed) <= 0.5f ? (UInt8)LivingMount::kIdleGroup
					: input.currentGroup != 0xFF ? input.currentGroup : (UInt8)input.locomotionGroup;
				Log("mount: %s at %.0f u/s over %.2fs, hold %u, %s", HorseMount::SoloClipName(want),
					std::fabs(motion.speed), state.livingMountSoloLength, state.livingMountSoloHold,
					LivingMountSlotText(mount));
				Hints::Used(hornClip || hornRun ? "mount.horn" : "horse.kick");
			} else Log("mount: kick clip refused, %s", LivingMountSlotText(mount));
		} else if (kickPressed)
			Log("mount: kick refused, solo %u action %d ground %d air %d jump %d speed %.0f of %.0f",
				state.livingMountSolo, input.actionLocked ? 1 : 0, input.onGround ? 1 : 0, input.inAir ? 1 : 0,
				input.jumping ? 1 : 0, std::fabs(motion.speed), walkTop);
		state.livingMountSinceOverlay += dt;
		if (state.livingMountActionWasLocked && !input.actionLocked) {
			state.livingMountLastOverlay = HorseMount::LastActionName();
			state.livingMountSinceOverlay = 0;
			Log("mount: paired %s released the horse at %.0f u/s, %s",
				state.livingMountLastOverlay, fabsf(motion.speed), LivingMountSlotText(mount));
		}
		state.livingMountActionWasLocked = input.actionLocked;
		if (state.livingMountSolo != 0xFF) {
			float seconds = state.livingMountSoloLength;
			float left = state.livingMountSoloTimer;
			state.livingMountSoloTimer -= dt;
			HorseMount::HoldSoloClipRate(mount, state.livingMountSolo, state.livingMountSoloFrequency);
			bool playing = HorseMount::SoloClipActive(mount);
			bool lost = !playing && state.livingMountSoloTimer < seconds - 0.3f;
			//a first stride is a straight clip, a turn arriving under it hands over to the curve
			bool steered = state.livingMountSolo == HorseMount::kSoloWalkStart
				&& std::fabs(motion.yawRate) > 20.0f;
			bool interrupted = IsMountWalkEndClip(state.livingMountSolo)
				&& (!LivingMount::RelaxedStop(command, motion.yawRate)
					|| input.panic > 0 || input.patActive);
			if (state.livingMountSolo == HorseMount::kSoloWalkStart) {
				bool fastRung = command.cap <= 0 || (walkTop > 0 && command.cap > walkTop * 1.15f);
				bool fastExit = fastRung && (seconds - state.livingMountSoloTimer) >= 0.35f;
				interrupted = fastExit || command.forward <= 0.05f || command.reverse > 0.05f
					|| command.brake > 0.05f || command.sprint || input.panic > 0 || input.patActive;
			}
			if (IsMountMovingTurn(state.livingMountSolo)) {
				interrupted = !input.viewSteer || input.panic > 0 || input.patActive || input.swimming
					|| !input.onGround || command.sprint || command.forward <= 0.05f
					|| command.brake > 0.05f || command.reverse > 0.05f;
			}
			//a call gives way to the rider moving off, a strike plays through
			if (state.livingMountSolo == HorseMount::kSoloMountHorn && config.mountHornStrikeAt <= 0)
				interrupted = command.forward > 0.05f || command.reverse > 0.05f || command.sprint || input.panic > 0;
			bool paired = input.actionLocked && !HorseMount::PivotActive();
			//a turn sweeps what is left of the view's error over what is left of the clip
			float sweep = state.livingMountSoloRate != 0 && input.viewSteer
				? LivingMount::MatchSweep(state.livingMountSoloRate,
					  LivingMount::WrapAngle(input.viewYaw - motion.heading) * 57.2957795f, left, dt)
				: state.livingMountSoloRate;
			bool lined = state.livingMountSoloRate != 0 && sweep == 0;
			if (state.livingMountSoloTimer <= 0 || lost || paired || input.inAir
				|| input.jumping || steered || interrupted || lined) {
				//a refused ease-in release stays pending without restricting movement
				state.livingMountSoloSweepReleased = state.livingMountSoloRate != 0;
				state.livingMountSoloTimer = 0;
				state.livingMountSoloRate = 0;
				auto mountContinuation = RideContinuation::Capture(mount);
				auto riderContinuation = RideContinuation::Capture(pc);
				bool stopped = HorseMount::StopSoloClip(mount);
				if (!RideContinuation::Current(mountContinuation)
					|| !RideContinuation::Current(riderContinuation)) return sweepYaw;
				if (stopped) {
					Log("mount: %s ends%s at %.0f u/s, %s", HorseMount::SoloClipName(state.livingMountSolo),
						lost ? " (clip lost)" : interrupted ? " (input)"
							: lined                         ? " (lined up)"
															: "",
						fabsf(motion.speed), LivingMountSlotText(mount));
					state.livingMountLastOverlay = HorseMount::SoloClipName(state.livingMountSolo);
					state.livingMountSinceOverlay = 0;
					state.livingMountSolo = 0xFF;
					state.livingMountSoloCooldown = 1.0f;
				}
			} else if (sweep != 0) sweepYaw = sweep;
			if (IsMountKickClip(state.livingMountSolo) && !state.livingMountSoloStruck
				&& state.livingMountSoloTimer > 0) {
				//the front strike lands past its rear, the hind kicks at full extension
				float strikeAt = state.livingMountSolo == HorseMount::kSoloAttackFrontLegs ? 0.55f : 0.45f;
				if (seconds - state.livingMountSoloTimer >= seconds * strikeAt) {
					state.livingMountSoloStruck = true;
					DeliverMountKick(mount, pc, state.livingMountSolo == HorseMount::kSoloAttackFrontLegs);
				}
			}
			//a horn clip with no strike time is a call and never lands a blow
			float hornStrikeAt = state.livingMountSolo == HorseMount::kSoloMountHornRun ? config.mountHornRunStrikeAt
																						: config.mountHornStrikeAt;
			if (IsMountHornClip(state.livingMountSolo) && hornStrikeAt > 0
				&& !state.livingMountSoloStruck && state.livingMountSoloTimer > 0
				&& seconds - state.livingMountSoloTimer >= hornStrikeAt) {
				state.livingMountSoloStruck = true;
				DeliverMountKick(mount, pc, config.mountHornStrikeFront);
			}
		}
		else if (config.mountTransitions && !input.mountPhase && !input.actionLocked && !input.patActive && input.onGround && !input.swimming
			&& !input.inAir && !input.jumping && !input.rearReady
			&& state.livingMountSoloCooldown <= 0 && walkTop > 0) {
			float speed = std::fabs(motion.speed);
			bool walking = speed > 0.5f && speed < walkTop && !motion.running;
			bool going = command.forward > 0.05f && command.reverse <= 0.05f && command.brake <= 0.05f;
			float error = input.viewSteer && going
				? LivingMount::WrapAngle(input.viewYaw - motion.heading)
				: 0;
			float turn = std::fabs(error) * 57.2957795f;
			UInt8 want = 0xFF;
			UInt32 motionGroupForHold = input.locomotionGroup;
			bool trot = input.locomotionGroup == LivingMount::kFastForwardGroup
				|| input.locomotionGroup == LivingMount::kFastLeftGroup || input.locomotionGroup == LivingMount::kFastRightGroup;
			if (turn >= 115.0f && motion.speed >= walkTop && !command.sprint && input.panic <= 0
				&& (trot || LivingMount::IsCanterGroup(input.locomotionGroup))) {
				if (trot) want = error < 0 ? HorseMount::kSoloTrotLeft135 : HorseMount::kSoloTrotRight135;
				else want = error < 0 ? HorseMount::kSoloCanterLeft135 : HorseMount::kSoloCanterRight135;
			} else if ((walking || speed <= 0.5f) && turn >= 150.0f)
				want = error < 0 ? HorseMount::kSoloWalkLeft180 : HorseMount::kSoloWalkRight180;
			else if ((walking || speed <= 0.5f) && turn >= 100.0f)
				want = error < 0 ? HorseMount::kSoloWalkLeft135 : HorseMount::kSoloWalkRight135;
			else if (speed <= 0.5f && going && !command.sprint && std::fabs(command.steer) < 0.3f)
				want = HorseMount::kSoloWalkStart;
			else if (walking && motion.speed > 0.5f && input.panic <= 0
				&& LivingMount::RelaxedStop(command, motion.yawRate)) {
				AnimData* strideData = (AnimData*)GetVehicleAnimData(mount);
				BSAnimGroupSequence* stride = strideData ? strideData->animSequence[AnimData::kSequence_Movement] : nullptr;
				float half = stride ? stride->beginKeyTime + (stride->endKeyTime - stride->beginKeyTime) * 0.5f : 0;
				want = stride && stride->lastScaledTime > half
					? HorseMount::kSoloWalkEndRight : HorseMount::kSoloWalkEndLeft;
			}
			if (want != 0xFF) {
				auto mountContinuation = RideContinuation::Capture(mount);
				auto riderContinuation = RideContinuation::Capture(pc);
				if (!HorseMount::PlaySoloClip(mount, want) || !RideContinuation::Current(mountContinuation)
					|| !RideContinuation::Current(riderContinuation)) return sweepYaw;
				//a turn clip authored faster than the sweep limit is slowed to it, the
				//clip keeps its shape and the heading keeps pace with the legs
				float seconds = HorseMount::SoloClipSeconds(want);
				float degrees = HorseMount::SoloClipSweepDegrees(want);
				float authored = degrees != 0 && seconds > 0 ? std::fabs(degrees) / seconds : 0;
				float frequency = authored > LivingMount::kSoloTurnRateLimit
					? LivingMount::kSoloTurnRateLimit / authored : 1.0f;
				state.livingMountSolo = want;
				state.livingMountSoloFrequency = frequency;
				state.livingMountSoloLength = seconds / frequency;
				state.livingMountSoloTimer = state.livingMountSoloLength;
				state.livingMountSoloRate = degrees * frequency / (seconds > 0 ? seconds : 1.0f);
				//a stride or turn from a stop plays over the released slot, a moving one
				//over the gait the horse is on
				state.livingMountSoloHold = speed <= 0.5f ? (UInt8)LivingMount::kIdleGroup
					: input.currentGroup != 0xFF ? input.currentGroup : (UInt8)motionGroupForHold;
				Log("mount: %s at %.0f u/s, view off by %.0f, rate %.0f deg/s at %.2fx over %.2fs, hold %u, %s",
					HorseMount::SoloClipName(want), speed, error * 57.2957795f,
					state.livingMountSoloRate, frequency, state.livingMountSoloLength, state.livingMountSoloHold,
					LivingMountSlotText(mount));
			}
		}
		return sweepYaw;
	}
}

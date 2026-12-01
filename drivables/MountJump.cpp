#include "nvse/GameAPI.h"
#include "MountJump.h"
#include "SessionLimits.h"
#include "HorseMount.h"
#include "dynamics/HopperDynamics.h"
#include "Log.h"
#include <cmath>
namespace Drivables
{
	void PlayAttachedVehicleSound(const char* path, float volume);
}
namespace Drivables::MountJump
{
	Frame Player(State& state, Launch launch, const Input& input, float dt)
	{
		bool jumpInput = input.enabled;
		bool jumpKey = input.key;
		if (!jumpInput) state.livingMountJumpBuffered = 0;
		LivingMount::JumpState jump = {
			state.livingMountJumpKeyDown, state.livingMountJumping,
			state.livingMountSawAirborne, state.livingMountJumpTime, state.livingMountJumpBuffered
		};
		//a canter or sprint takeoff becomes a paired special idle, slower gaits keep
		//the movement-slot jump start
		bool pairedJumpReady = !input.actionLocked && HorseMount::CanPairJump()
			&& input.fastGait;
		LivingMount::JumpOutput jumpOutput = LivingMount::StepJump(jump,
			jumpKey, jumpInput && !input.actionLocked && input.onGround && input.velocity > 0
				&& input.fallCooldown <= 0, input.inAir, dt, true);
		if (!jumpInput) jump.buffered = 0;
		if (jumpOutput.request && !(jumpKey && !state.livingMountJumpKeyDown))
			Log("mount: buffered jump accepted");
		bool pairedTakeoff = jumpOutput.request && pairedJumpReady;
		bool pairedJump = pairedTakeoff || HorseMount::JumpActionActive();
		//a pair whose clip runs out before the ground arrives hands the rest of the
		//flight to the jump state, which lands it like an unpaired leap
		if (state.livingMountPairedAir && !pairedJump && input.inAir && !jump.active) {
			jump.active = true;
			jump.sawAirborne = true;
			jump.elapsed = LivingMount::kJumpTouchdownSeconds;
			jumpOutput.present = true;
			Log("mount: paired jump ended airborne, the jump state carries the fall");
		}
		state.livingMountPairedAir = pairedJump && input.inAir;
		if (pairedTakeoff) {
			//the pair owns the leap, its authored takeoff frame fires the launch
			jump.active = false;
			jump.sawAirborne = false;
			jump.elapsed = 0;
			jumpOutput.present = false;
		}
		state.livingMountJumpKeyDown = jump.keyDown;
		state.livingMountJumping = jump.active;
		state.livingMountSawAirborne = jump.sawAirborne;
		state.livingMountJumpTime = jump.elapsed;
		state.livingMountJumpBuffered = jump.buffered;
		if (jumpOutput.request && !pairedTakeoff) {
			launch.velocity = input.velocity;
			if (!input.impactAudio)
				PlayAttachedVehicleSound(
					"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\takeoff.wav", 1.0f);
			float grace = HopperDynamics::RiseGrace(input.velocity);
			if (launch.grace < grace) launch.grace = grace;
			state.livingMountLandTimer = 0;
			Log("mount: jump requested %.2fm/s", input.velocity);
		}
		if (jumpOutput.finished) {
			launch.velocity = 0;
			Log("mount: jump finished");
		}
		if (launch.grace > 0 && std::isfinite(dt) && dt > 0) {
			launch.grace -= dt;
			if (launch.grace < 0) launch.grace = 0;
		}
		return { jumpOutput, pairedTakeoff, pairedJump };
	}
	Frame Ai(State& state, Launch launch, const Input& input, UInt32 index, UInt32 mountID, UInt32 controllerState, float dt)
	{
		//the race planner works the jump key, the same edge and takeoff path as the player
		bool jumpKey = input.key;
		LivingMount::JumpState jump = {
			state.livingMountJumpKeyDown, state.livingMountJumping,
			state.livingMountSawAirborne, state.livingMountJumpTime, state.livingMountJumpBuffered
		};
		bool pairedJumpReady = !input.actionLocked && index < kMaxAiSessions
			&& HorseMount::AiCanPairJump(index)
			&& input.fastGait;
		LivingMount::JumpOutput jumpOutput = LivingMount::StepJump(jump,
			jumpKey, !input.actionLocked && input.onGround && input.velocity > 0
				&& input.fallCooldown <= 0, input.inAir, dt, true);
		if (jumpKey && !jumpOutput.request)
			Log("ai mount: jump buffered %08X state %u locked %u active %u cooldown %.2f", mountID,
				controllerState,
				input.actionLocked, jump.active, input.fallCooldown);
		bool pairedTakeoff = jumpOutput.request && pairedJumpReady;
		bool pairedJump = pairedTakeoff
			|| (index < kMaxAiSessions && HorseMount::AiJumpActionActive(index));
		if (state.livingMountPairedAir && !pairedJump && input.inAir && !jump.active) {
			jump.active = true;
			jump.sawAirborne = true;
			jump.elapsed = LivingMount::kJumpTouchdownSeconds;
			jumpOutput.present = true;
			Log("ai mount: paired jump ended airborne, the jump state carries the fall");
		}
		state.livingMountPairedAir = pairedJump && input.inAir;
		if (pairedTakeoff) {
			jump.active = false;
			jump.sawAirborne = false;
			jump.elapsed = 0;
			jumpOutput.present = false;
		}
		state.livingMountJumpKeyDown = jump.keyDown;
		state.livingMountJumping = jump.active;
		state.livingMountSawAirborne = jump.sawAirborne;
		state.livingMountJumpTime = jump.elapsed;
		state.livingMountJumpBuffered = jump.buffered;
		if (jumpOutput.request && !pairedTakeoff) {
			launch.velocity = input.velocity;
			PlayAttachedVehicleSound(
				"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\takeoff.wav", 1.0f);
			float grace = HopperDynamics::RiseGrace(input.velocity);
			if (launch.grace < grace) launch.grace = grace;
			state.livingMountLandTimer = 0;
			Log("ai mount: jump launch unpaired %.2fm/s", input.velocity);
		}
		if (jumpOutput.finished) launch.velocity = 0;
		if (launch.grace > 0 && std::isfinite(dt) && dt > 0) {
			launch.grace -= dt;
			if (launch.grace < 0) launch.grace = 0;
		}
		return { jumpOutput, pairedTakeoff, pairedJump };
	}
	void PlayerLaunch(Launch launch, bool pairedTakeoff, float velocity, bool impactAudio)
	{
		if (HorseMount::TakeJumpLaunch()
			|| (pairedTakeoff && !HorseMount::JumpActionActive())) {
			launch.velocity = velocity;
			if (!impactAudio)
				PlayAttachedVehicleSound(
					"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\takeoff.wav", 1.0f);
			float grace = HopperDynamics::RiseGrace(velocity);
			if (launch.grace < grace) launch.grace = grace;
			Log("mount: %s jump launch %.2fm/s",
				HorseMount::JumpActionActive() ? "paired" : "unpaired", velocity);
		}
	}
	void AiLaunch(Launch launch, bool pairedTakeoff, float velocity, UInt32 index)
	{
		if (index < kMaxAiSessions && (HorseMount::AiTakeJumpLaunch(index)
			|| (pairedTakeoff && !HorseMount::AiJumpActionActive(index)))) {
			launch.velocity = velocity;
			PlayAttachedVehicleSound(
				"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\takeoff.wav", 1.0f);
			float grace = HopperDynamics::RiseGrace(velocity);
			if (launch.grace < grace) launch.grace = grace;
			Log("ai mount: jump launch %s %.2fm/s",
				HorseMount::AiJumpActionActive(index) ? "paired" : "unpaired", velocity);
		}
	}
}

#pragma once
#include "LivingMount.h"
namespace Drivables::MountJump
{
	struct State
	{
		bool livingMountJumpKeyDown = false;
		bool livingMountJumping = false;
		bool livingMountSawAirborne = false;
		bool livingMountPairedAir = false;
		float livingMountJumpTime = 0;
		float livingMountJumpBuffered = 0;
		float livingMountLandTimer = 0;
	};
	struct Launch { float& velocity; float& grace; };
	struct Input
	{
		bool enabled, key, actionLocked, onGround, inAir, fastGait;
		float velocity, fallCooldown;
		bool impactAudio = false;
	};
	struct Frame
	{
		LivingMount::JumpOutput output;
		bool pairedTakeoff, pairedJump;
	};
	Frame Player(State& state, Launch launch, const Input& input, float dt);
	Frame Ai(State& state, Launch launch, const Input& input, UInt32 index,
		UInt32 mountID, UInt32 controllerState, float dt);
	void PlayerLaunch(Launch launch, bool pairedTakeoff, float velocity, bool impactAudio = false);
	void AiLaunch(Launch launch, bool pairedTakeoff, float velocity, UInt32 index);
}

#pragma once
#include "HorseStamina.h"

class Actor;
namespace LivingMount { struct Input; }
namespace Drivables
{
	struct Config;
	constexpr float kHorseStaminaCapacity = 100.0f;
}

namespace Drivables::HorseStaminaRuntime
{
	struct Frame
	{
		UInt32 refID;
		float speed, dt;
		bool grounded, swimming, actionLocked, panic, playerRide;
		bool race, gaitLadder, recoverySounds;
		void (*playAttached)(const char*, float);
		float drainScale;
	};
	void Begin(HorseStamina::State& state, Actor* horse, const Config& config,
		bool playerRide, UInt32 hudRefID);
	void Remember(Actor* horse, const Config& config, const HorseStamina::State& state, bool playerRide);
	float Resting(Actor* horse, const Config& config, float* restCredit = nullptr);
	float Feed(Actor* horse, float amount, const Config& config);
	HorseStamina::Output Update(HorseStamina::State& state, LivingMount::Input& command,
		UInt8& gait, const Config& config, const Frame& frame);
	void UpdateResting(float dt, bool gameplay, const Config& config, bool recoverySounds);
	void HideHUD();
	void Forget(UInt32 refID);
	void Reset();
}

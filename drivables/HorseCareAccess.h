#pragma once

namespace Drivables
{
	constexpr float kMountApproachTurn = 7.0f;
	constexpr UInt32 kAddr_SetLifeState = 0x8A1800;				//Actor::SetLifeState(state), writes +0x108 with side effects
	bool HorseCareDriving();
	bool HorseCareMountedRidden(UInt32 refID);
	const char* HorseCareMountedBlockReason(UInt32 refID, bool saddlebags);
	bool HorseCareMountedDismount();
	bool HorseCareMountedHitch(UInt32 refID);
	bool TryHorseCareKey();
	bool HorseCareMounting();
	bool HorseCareMounting(UInt32 refID);
	bool HorseCareStaminaEnabled();
	UInt32 HorseCareMovingHorse();
	bool AnySessionDriving(UInt32 refID);
	bool LivingMountHostile(Actor* horse);
	bool ActorInWater(Actor* actor);
	bool HorseIsTethered(Actor* horse);
	void SetVehicleLifeState(Actor* horse, UInt32 state);
	void StopLivingMountMovement(Actor* horse);
	bool BeginHorseCommandMount(UInt32 refID);
	float VehicleBaseHealth(TESObjectREFR* vehicle);
	float VehicleCurrentHealth(TESObjectREFR* vehicle);
	float HorseCareRestingStamina(Actor* horse);
	float HorseCareFeedStamina(Actor* horse, float amount);
	void PlayOneShotVol(const char* file, float volume, const NiVector3* at);
	bool KeyHeld(UInt32 scanCode);
}

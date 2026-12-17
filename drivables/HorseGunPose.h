#pragma once

class BaseProcess;
class PlayerCharacter;
class TESObjectWEAP;

namespace HorseGunPose
{
	enum RiderMode : UInt8
	{
		kRiderNone,
		kRiderHorse,
		kRiderBicycle,
		kRiderDeck,
		kRiderUnicycle,
		kRiderMotorcycle,
		kRiderWheelchair,
		kRiderHopper,
		kRiderPogo,
		kRiderHoverBike
	};

	void Reset();
	void End(PlayerCharacter* pc);
	bool WeaponChangeQueued(const BaseProcess* process);
	bool SupportsWeapon(const TESObjectWEAP* weapon);
	void Update(PlayerCharacter* pc, UInt32 weaponID, bool switchPending, float dt,
		bool suppressAim, RiderMode mode, float facingYaw, bool facingValid);
	void Shot(UInt32 weaponID);
	bool OwnsRightArm();
	//a gun is out on a rider whose body keeps its own clip under the posed right arm
	bool RightArmRider();
	//mounted one-handed pistol keeps the left arm on the seat clip holding the left rein
	bool HoldsLeftRein();
	bool Apply(PlayerCharacter* pc);
}

#pragma once

#include "VehiclePresentation.h"
#include "../drivables/DoorDamage.h"

namespace CarTransitionProfile
{
	enum : unsigned char {
		kType736, kHighwayman, kHotrod, kOldRustyCar, kPatrolCar,
		kDeathCar, kCorvega, kInterceptor, kDeSoto, kCount, kInvalid = 0xFF
	};
	struct Profile
	{
		unsigned int baseLow;
		const char* name;
		const char* folder;
		const char* sequences[2];
		float standingForward;
		float standingSide;
		float standingHeight;
		unsigned char authoredDoors = Drivables::DoorDamage::kBoth;
		unsigned char driverDoor = Drivables::DoorDamage::kLeft;
	};

	constexpr Profile kProfiles[kCount] = {
		{ 0x00000AF8, "type736", "buggy_736\\", {
			"SpecialIdle_DrvCar_Car_GetIn_Driver",
			"SpecialIdle_DrvCar_Car_GetOut_Driver" }, -8.1f, 68.6f, 20.0f, 0 },
		{ 0x00000B03, "highwayman", "highwayman\\", {
			"SpecialIdle_DrvCar_Highwayman_GetIn_Driver",
			"SpecialIdle_DrvCar_Highwayman_GetOut_Driver" }, -8.1f, 68.6f, 20.0f },
		{ 0x00000ADF, "hotrod", "hotrod\\", {
			"SpecialIdle_DrvCar_Hotrod_GetIn_Driver",
			"SpecialIdle_DrvCar_Hotrod_GetOut_Driver" }, -8.1f, 68.6f, 20.0f },
		{ 0x00000AF3, "old_rusty_car", "old_rusty_car\\", {
			"SpecialIdle_DrvCar_OldRustyCar_GetIn_Driver",
			"SpecialIdle_DrvCar_OldRustyCar_GetOut_Driver" }, -8.1f, 68.6f, 20.0f },
		{ 0x00000B10, "patrol_car", "patrol_car\\", {
			"SpecialIdle_DrvCar_PatrolCar_GetIn_Driver",
			"SpecialIdle_DrvCar_PatrolCar_GetOut_Driver" }, -8.1f, 68.6f, 20.0f, Drivables::DoorDamage::kLeft },
		{ 0x00000B17, "death_car", "death_car\\", {
			"SpecialIdle_DrvCar_DeathCar_GetIn_Driver",
			"SpecialIdle_DrvCar_DeathCar_GetOut_Driver" }, -8.1f, 68.6f, 20.0f },
		{ 0x00000AFB, "corvega", "corvega\\", {
			"SpecialIdle_DrvCar_Corvega_GetIn_Driver",
			"SpecialIdle_DrvCar_Corvega_GetOut_Driver" }, -8.1f, 68.6f, 20.0f },
		{ 0x00000C8A, "interceptor", "interceptor\\", {
			"SpecialIdle_DrvCar_Interceptor_GetIn_Driver",
			"SpecialIdle_DrvCar_Interceptor_GetOut_Driver" }, -8.1f, -68.6f, 20.0f,
			Drivables::DoorDamage::kBoth, Drivables::DoorDamage::kRight },
		{ 0x00000C8C, "desoto", "desoto\\", {
			"SpecialIdle_DrvCar_DeSoto_GetIn_Driver",
			"SpecialIdle_DrvCar_DeSoto_GetOut_Driver" }, -8.1f, 68.6f, 20.0f },
	};

	inline unsigned char Find(unsigned int baseLow)
	{
		baseLow = VehiclePresentation::BaseLow(baseLow);
		for (unsigned char i = 0; i < kCount; ++i)
			if (kProfiles[i].baseLow == baseLow) return i;
		return kInvalid;
	}

	inline bool Supported(unsigned int baseLow) { return Find(baseLow) != kInvalid; }

	inline unsigned char PresentDoors(unsigned int baseLow, unsigned char missing)
	{
		unsigned char index = Find(baseLow);
		unsigned char authored = index < kCount ? kProfiles[index].authoredDoors
			: Drivables::DoorDamage::kBoth;
		return Drivables::DoorDamage::PresentMask(authored, missing);
	}

	inline bool DriverClipAvailable(unsigned int baseLow, unsigned char missing)
	{
		unsigned char index = Find(baseLow);
		return index < kCount && (PresentDoors(baseLow, missing) & kProfiles[index].driverDoor) != 0;
	}
}

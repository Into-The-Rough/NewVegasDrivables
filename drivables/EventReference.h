#pragma once
#include "nvse/GameObjects.h"

namespace Drivables {
	//xnvse passes game event arguments raw and delivers off-thread events a frame late, either can be a freed object
	inline TESObjectREFR* EventReference(void* pointer)
	{
		if (!pointer) return nullptr;
		switch (*(UInt32*)pointer) {
			case kVtbl_PlayerCharacter:
			case kVtbl_Character:
			case kVtbl_Creature:
			case kVtbl_TESObjectREFR:
			case kVtbl_MobileObject:
			case kVtbl_Actor:
			case kVtbl_Explosion:
			case kVtbl_Projectile:
			case kVtbl_BeamProjectile:
			case kVtbl_ContinuousBeamProjectile:
			case kVtbl_FlameProjectile:
			case kVtbl_GrenadeProjectile:
			case kVtbl_MissileProjectile:
			case kVtbl_ArrowProjectile:
			case kVtbl_MagicProjectile:
			case kVtbl_MagicBallProjectile:
			case kVtbl_MagicBoltProjectile:
			case kVtbl_MagicFogProjectile:
			case kVtbl_MagicSprayProjectile:
				return (TESObjectREFR*)pointer;
		}
		return nullptr;
	}
}

#pragma once
#include "drivables/HorseHoofTrace.h"

class TESObjectREFR;

namespace Drivables
{
	//TESCreature sound types, the engine's own names at 0x1197710
	enum CreatureSoundSlot : UInt32 {
		kCreatureSound_LeftFoot = 0,
		kCreatureSound_RightFoot = 1,
		kCreatureSound_LeftBackFoot = 2,
		kCreatureSound_RightBackFoot = 3,
		kCreatureSound_Idle = 4,
		kCreatureSound_Aware = 5,
		kCreatureSound_Attack = 6,
		kCreatureSound_Hit = 7,
		kCreatureSound_Death = 8,
		kCreatureSound_Weapon = 9,
		kCreatureSound_Auxiliary1 = 12
	};

	bool PlayCreatureSound(TESObjectREFR* actor, UInt32 slot, bool spatial = true,
		bool report = false, HorseHoofTrace::Playback* trace = nullptr);
	void BindHorseHoofSound(UInt8 modIndex);
	void PlayHorseHoofSound(TESObjectREFR* actor, HorseHoofTrace::Playback& trace);
}

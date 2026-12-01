#pragma once
#include "drivables/HorseHoofTrace.h"

class TESObjectREFR;

namespace Drivables
{
	bool PlayCreatureSound(TESObjectREFR* actor, UInt32 slot, bool spatial = true,
		bool report = false, HorseHoofTrace::Playback* trace = nullptr);
	void BindHorseHoofSound(UInt8 modIndex);
	void PlayHorseHoofSound(TESObjectREFR* actor, HorseHoofTrace::Playback& trace);
}

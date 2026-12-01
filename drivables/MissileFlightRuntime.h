#pragma once
#include "../dynamics/VertibirdHardpoints.h"

class TESForm;
class TESObjectREFR;
class PlayerCharacter;

namespace Drivables::MissileFlightRuntime
{
	bool Fire(TESObjectREFR* vehicle, TESForm* weapon, const float* direction,
		bool valid, UInt32 targetID, VertibirdHardpoints::Payload payload, bool loadedBomb = false);
	bool Update(TESObjectREFR*& vehicle, PlayerCharacter*& player, float dt,
		VertibirdHardpoints::Payload currentPayload, bool gunStowed, bool mounting);
	void Queue(UInt32 vehicleID, UInt32 weaponID, UInt32 targetID,
		VertibirdHardpoints::Payload payload, const float* direction);
	void CancelRipple();
	void Stop();
}

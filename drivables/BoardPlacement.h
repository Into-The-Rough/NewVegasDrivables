#pragma once

class TESObjectREFR;
class PlayerCharacter;
struct NiVector3;

namespace Drivables::BoardPlacement {
	bool Find(PlayerCharacter* player, NiVector3& position, float& heading, TESObjectREFR* drop);
	bool ForwardHeld();
	void QueueRide(TESObjectREFR* board, PlayerCharacter* player);
	void Update();
	void Reset();
}

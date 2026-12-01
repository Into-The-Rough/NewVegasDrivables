#pragma once

class Actor;
class PlayerCharacter;
class TESObjectREFR;

namespace Drivables::HorseGateTransit
{
	void InitHooks();
	bool TryActivate(PlayerCharacter* player, Actor* horse, TESObjectREFR* crosshair, bool settled);
	bool DoorNear(PlayerCharacter* player, Actor* horse);
	void ObserveTravel(PlayerCharacter* player, Actor* horse);
	bool Hold(PlayerCharacter* player, float dt);
	void Finish();
	bool Active();
	void Reset(const char* reason);
}

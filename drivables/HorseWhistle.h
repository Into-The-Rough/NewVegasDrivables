#pragma once

class Actor;
class PlayerCharacter;
class TESObjectREFR;
class InterfaceManager;

namespace Drivables
{
	Actor* ResolveWhistleHorse(UInt32 refID);
	bool HorseWhistleSameSpace(TESObjectREFR* first, TESObjectREFR* second);
	bool HorseWhistlePlayerOutdoors(PlayerCharacter* player);
	float HorseWhistleDistance(TESObjectREFR* first, TESObjectREFR* second);
	void WhistleHorseMessage(Actor* horse, const char* suffix);
	UInt32 HorseWhistleRefID();
	void ClearHorseWhistle(bool stopPackage, const char* reason);
	void UpdateHorseWhistle(float dt, InterfaceManager* ui);
	void ResetHorseWhistle();
}

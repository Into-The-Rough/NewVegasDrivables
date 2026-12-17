#pragma once
#include "RideTransition.h"

class Actor;
class PlayerCharacter;
struct NiVector3;

namespace Drivables::RideTransition
{
	UInt8 PresentDoors(TESObjectREFR* vehicle, UInt8 requestedMask);
	UInt8 DriverDoor(TESObjectREFR* vehicle);
	bool DriverClipAvailable(TESObjectREFR* vehicle);
	bool IsCar(TESObjectREFR* vehicle);
	bool StandingPoint(TESObjectREFR* vehicle, NiVector3& feet, float& yaw);
	void UpdateApproach(State& state, float dt);
	void ChooseHorseExitSide(TESObjectREFR* vehicle, const Config& config);
	float BeginHorseExitClip();
	bool UpdateHorseExit(State& state, float dt);
	const NiVector3* ConsumeStandingExit();
	void FinishApproach();
}

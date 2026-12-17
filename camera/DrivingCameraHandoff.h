#pragma once
#include <cstdint>

class NiAVObject;
class PlayerCharacter;

namespace Drivables::DrivingCameraHandoff {
	void Reset();
	void Capture(NiAVObject* camera, PlayerCharacter* player, uint32_t owner, uint32_t frame, bool horseStepDown = false);
	void FinishRide(uint32_t horse, uint32_t frame);
	bool HorseExitActive();
	bool ApplyHorseExit(NiAVObject* camera, PlayerCharacter* player, uint32_t frame, float dt);
	bool Apply(NiAVObject* camera, PlayerCharacter* player, uint32_t owner, uint32_t frame, float dt);
}

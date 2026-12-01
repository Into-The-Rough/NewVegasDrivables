#pragma once
#include <cstdint>

class NiAVObject;
class PlayerCharacter;

namespace Drivables::DrivingCameraHandoff {
	void Reset();
	void Capture(NiAVObject* camera, PlayerCharacter* player, uint32_t owner, uint32_t frame);
	bool Apply(NiAVObject* camera, PlayerCharacter* player, uint32_t owner, uint32_t frame, float dt);
}

#pragma once

class PlayerCharacter;

namespace Drivables::FovProbe {
	void Arm(const char* reason);
	void Tick(PlayerCharacter* player, float dt);
}

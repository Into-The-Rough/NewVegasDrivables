#pragma once

class PlayerCharacter;

namespace Drivables::FovProbe {
	void Arm(const char* reason);
	void HorseExit(unsigned horseID);
	void Tick(PlayerCharacter* player, float dt);
}

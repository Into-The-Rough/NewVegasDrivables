#pragma once

class Actor;
class PlayerCharacter;

namespace Drivables::HorseExitAnchor {
	void Begin(Actor* horse, PlayerCharacter* player);
	void Check();
	void Cancel();
}

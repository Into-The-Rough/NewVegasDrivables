#pragma once

class OSInputGlobals;
class PlayerCharacter;
struct NiVector3;

namespace Drivables::HorseJogLanding {
	void Begin(PlayerCharacter* player, unsigned horseID, const NiVector3& landing, const NiVector3& velocity);
	void Inject(OSInputGlobals* input);
	void Reset();
}

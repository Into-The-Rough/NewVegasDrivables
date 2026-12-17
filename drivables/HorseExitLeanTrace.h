#pragma once

#include "src/BuildMode.h"

class PlayerCharacter;

namespace Drivables::HorseExitLeanTrace {
#if DRIVABLES_BUILD_MODE == 0
	void Begin(unsigned horseID, bool boostHeld);
	void Clip(const char* actualStaticClipName);
	void Released(unsigned horseID);
	void Sample(PlayerCharacter* player, unsigned frame);
	void Cancel();
#else
	inline void Begin(unsigned, bool) {}

	inline void Clip(const char*) {}

	inline void Released(unsigned) {}

	inline void Sample(PlayerCharacter*, unsigned) {}

	inline void Cancel() {}
#endif
}

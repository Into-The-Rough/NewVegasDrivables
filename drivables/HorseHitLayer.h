#pragma once

namespace Drivables::HorseHitLayer {
	bool Begin(unsigned horseID, unsigned direction, float phase);
	bool Playing(unsigned horseID);
	void Stop(unsigned horseID, unsigned direction);

	inline const char* Name(bool body) { return body ? "body layer" : "full clip"; }
}

#pragma once

namespace Drivables::Hostility {
	//someone the driver and they would fight is driven at, never waited for, the native run-over owns the rest
	bool RunDown(unsigned driverID, unsigned actorID);
	//the engine's own rule for whether actor would attack other, one way, main thread only
	bool Attacks(unsigned actorID, unsigned otherID);
}

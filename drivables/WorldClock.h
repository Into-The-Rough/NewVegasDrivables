#pragma once

namespace Drivables::WorldClock {
	void Begin();
	//havok does not step this frame
	bool Held();
	//simulation seconds havok stepped since the previous Begin, 0 on a resync
	float Stepped();
}

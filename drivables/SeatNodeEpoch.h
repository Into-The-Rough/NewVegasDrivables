#pragma once

namespace Drivables::SeatNodeEpoch
{
	//a node found inside actor or vehicle 3d is trusted for one engine callback, a rebuild can free it under a root at the same address
	extern UInt32 g_current;
	inline void Begin() { if (!++g_current) g_current = 1; }
	inline bool Stale(UInt32& stamp)
	{
		if (stamp == g_current) return false;
		stamp = g_current;
		return true;
	}
}

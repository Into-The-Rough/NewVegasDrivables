#pragma once

//the onhit handler only records refids here, the traffic update applies them on the main thread before it walks its rides

namespace Drivables::TrafficEvents
{
	void QueueHit(UInt32 victimRefID);
	void Drain();
	void Clear();
}

#pragma once

struct NiVector3;

namespace Drivables::RiderStepsAside {
	//a rider on foot is asked to walk to this spot by the road, from no further than the reach and for no longer than the
	//patience, true when the order is taken up
	bool Ask(UInt32 rider, const NiVector3& verge, float reach, float patience);
	//the same from inside a ride's lane, with the reach and patience of a step to the verge
	bool Ask(UInt32 rider, const NiVector3& verge);
	//the rider has an order it has not finished walking
	bool Walking(UInt32 rider);
	void Update(float dt);
	void Reset();
	//the markers standing for orders given or cooling down, written into a save as things to clear after its load
	UInt32 Markers(UInt32* ids, UInt32 capacity);
}

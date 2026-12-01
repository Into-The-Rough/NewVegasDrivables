#pragma once

namespace Drivables
{
	//purges a deleted refid from the seen/live/pending caches
	void ForgetVehicleRef(UInt32 refID);
}

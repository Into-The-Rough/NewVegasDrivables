#pragma once

namespace Drivables::CrashMarker
{
	enum Cause {
		kCrash,
		kDelivery,
		kLocate
	};
	bool Place(UInt32 refID, Cause cause = kCrash);
	void Update(float dt);
	void Reset();
}

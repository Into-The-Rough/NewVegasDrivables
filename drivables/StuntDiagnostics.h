#pragma once

namespace Drivables::StuntDiagnostics
{
	struct TakeoffSample
	{
		float time = 0;
		float pitch = 0;
		float pitchRate = 0, rollRate = 0;
		float support[4] = {};
		float spring[4] = {};
	};

	//the last frames before a takeoff, dumped when the wheels leave
	void Sample(const TakeoffSample& sample);
	void Takeoff();
	//ramps placed by DrvPlaceRamp, logged when their 3d loads, unloads or is culled
	void TrackRamp(UInt32 refID);
	void Update(float dt);
}

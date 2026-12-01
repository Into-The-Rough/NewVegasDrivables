#pragma once

//road surfaces put on their wet texture twins while the ground is wet, and take them off as it dries
namespace Drivables::WetRoads {
	void Update(float dt);
	void Reset();
}

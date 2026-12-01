#pragma once

//cargo piles: a vehicle mesh carrying CargoPile20..CargoPile100 nodes shows the one its
//stored weight reaches as a share of the profile's cargo limit

namespace Drivables::CargoPiles
{
	//main loop, every frame: sweeps the loaded hulls a few times a second
	void Update(float dt);
}

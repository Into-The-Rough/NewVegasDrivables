#pragma once

class TESObjectREFR;

namespace Drivables {
	struct Config;
}

namespace Drivables::HullClearance {
	//the one-body hull's lowest point above its rest tyre bottoms in profile units, 0 when unmeasured
	float Measure(TESObjectREFR* vehicle, const Config& config);
}

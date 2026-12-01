#pragma once
#include "src/LaneRoad.h"
#include <cstdint>
#include <vector>

//a static's collision as a road meets it, read by short rays along the road through its bounds box at heights a ride's
//body stands at over the ground beneath, so an arch, a gantry or a lamp arm blocks only where its solid parts stand
namespace Drivables::LaneSlices {
	constexpr float kStep = 40.0f; //across spacing of the rays
	constexpr uint32_t kMaxSamples = 24; //across samples a static takes at most, a wider one is sampled more coarsely

	//one footprint per stretch across the road its rays hit, none when none does. false when its 3D is not loaded or a
	//ray could not run, out is then not to be used
	bool Slice(uint32_t road, const Lanes::Road& lanes, const Lanes::Footprint& print, std::vector<Lanes::Footprint>& out);
}

#pragma once

#include "drivables/BalloonCanvas.h"

typedef unsigned long UInt32;

namespace Drivables::BalloonIdle {
	//the nearest parked balloons breathe, lean in the wind off their baskets and fly their streamers
	void Update(float dt);
	//a load or a new game: the hulls tracked so far belong to the old game
	void Reset();
	//a balloon the pilot leaves keeps its fabric's motion, false when it cannot be held
	bool Adopt(UInt32 hull, const BalloonCanvas::State& state);
	//the pilot boards a balloon with its fabric as the idle left it
	void Take(UInt32 hull, BalloonCanvas::State& state);
}

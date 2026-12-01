#pragma once

//a rider the player robs or shoves off its ride goes after the thief only when it carries a weapon or its nature is to
//fight, anyone else lets the ride go and walks off on its own package

namespace Drivables::RobbedRiderPolicy {
	//the engine's Aggression actor value from which an actor attacks enemies on sight, 0 is Unaggressive
	constexpr float kAggressive = 1.0f;

	inline bool Chases(bool armed, float aggression) { return armed || aggression >= kAggressive; }
}

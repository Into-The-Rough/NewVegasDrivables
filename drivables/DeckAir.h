#pragma once

namespace Drivables::DeckAir {
	//once a frame after the follower has read the body, holds an airborne board level and on its travel line
	void Update(float dt);
	//the current deck ride is off the ground: its wheels have left it, or stand clear of it under a low pop the wheel
	//probes never lose the ground on
	bool Aloft();
}

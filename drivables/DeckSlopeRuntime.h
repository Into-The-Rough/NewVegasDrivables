#pragma once

namespace Drivables::DeckSlopeRuntime {
	//m/s2 the ground drives the current deck ride along its nose: a slope's pull and the player's pump, 0 off the ground
	float Grade();
	//the player's board is pivoting round where it stalled, its speed model holds still
	bool Turning();
	//the player's ramp-riding cycle has its tyres off the surface, or its front past a steep face's top, and keeps the
	//attitude it left with. they steer and drive nothing
	bool AirHeld();
	//once a frame after the follower has read the body, turns a stalled board on a slope while a steer key is held
	void Update(float dt);
}

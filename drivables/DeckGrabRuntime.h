#pragma once

//the player's hand on the skateboard in the air while the manual key is held
namespace Drivables::DeckGrabRuntime {
	//once a frame on the player's board, after its grind and its air have been stepped
	void Update(float dt, bool key);
	//DeckGrab's reach, 0 the clip's own arms and 1 the hand on the board
	float Reach();
	//a ride began or ended
	void Reset();
}

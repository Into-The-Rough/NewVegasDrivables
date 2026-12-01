#pragma once

//the player's skateboard spun in the air with the steer keys: the drawing turns, the body keeps its nose to the travel
namespace Drivables::DeckSpinRuntime {
	//once a frame on the player's board, after its grind and its air have been stepped
	void Update(float dt);
	//radians the player's board and rider are drawn turned from the body, anticlockwise from above
	float Yaw();
	//the board rests half round on its travel after a half spin, the rider rides the other way round
	bool Switch();
	//1 with the drawn rider facing the body's way, -1 half round, the sign a lean in the rider's own axes takes
	float Stance();
	//a ride began or ended
	void Reset();
}

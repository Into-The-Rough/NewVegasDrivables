#pragma once

//the player's skateboard on the rails a world publishes in Data\config\drivables\grinds
namespace Drivables::DeckGrindRuntime {
	//once a frame after the follower has read the body, true while a rail holds the board
	bool Update(float dt);
	//a rail is under the player's board and carries it as ground
	bool Active();
	//the DeckTricks trick being ground, DeckTricks::kTrickCount when none is
	unsigned char Trick();
	//m/s along the rail the player's board grinds, 0 off a rail
	float Speed();
	//DeckGrind::Leading for the player's board
	int Across();
	//the player's board is within DeckGrind::kHintReach of a rail
	bool RailsNear();
	//once a frame as the board is drawn: units its drawing sinks under its body to rest on the rail
	float DrawnSink(float dt);
	//the ollie popped the board off its rail
	void Popped();
	//a ride began or ended
	void Reset();
	//the next update reads the rail files again
	void Reload();
}

#pragma once

#include "../dynamics/JumpJudge.h"

//the player's skateboard tricks: scores them as they happen and banks the combo once it ends clean
namespace Drivables::DeckTricksRuntime {
	//once a frame on the player's board, before its pop
	void Frame(float dt, bool grounded, bool manual, bool bailing);
	//flight is the seconds the pop keeps the board up on flat ground
	void Popped(float scale, bool flip, float flight);
	void Landed(float upDot, float fall);
	//the board came down having turned this many half turns in the air
	void Spun(unsigned halves);
	//once a frame, held while a hand is on the board in the air
	void Grab(float dt, bool held);
	void Judged(const JumpJudge::Result& verdict);
	void Bailed(const char* cause);
	void Reset();
	//banners name each trick, landing and lost combo as it happens, the combo card shows either way
	void Configure(bool banners);
}

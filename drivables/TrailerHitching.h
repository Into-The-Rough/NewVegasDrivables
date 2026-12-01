#pragma once

typedef unsigned long UInt32;

//the player's side of the hitch: the catch scan behind the driven tug, the hint, the held detach and
//the command wheel, with the messages they show. the pair registry tells it what it drops and forgets

namespace Drivables::TrailerHitching {
	//a released trailer stays out of the catch until its tug has pulled clear
	void NoteReleased(UInt32 trailerRefID, UInt32 tugRefID);
	void Forget(UInt32 refID);
	void Reset();
}

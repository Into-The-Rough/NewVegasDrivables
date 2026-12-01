#pragma once

class PlayerCharacter;

namespace Drivables::ArenaLoans {
	//the monster truck, the stunt biplane and the skatepark's board
	constexpr unsigned kLoanCount = 3;
	bool Prepare(unsigned slot);
	bool MayFollow(unsigned vehicle, PlayerCharacter* player);
}

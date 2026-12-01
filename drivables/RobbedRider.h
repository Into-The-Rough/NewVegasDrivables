#pragma once

//the answer of a rider the player robs off its ride, given before the shove: the attacked reaction bails on a ragdoll

namespace Drivables::RobbedRider {
	//every rider takes the engine's attacked reaction, so the assault is a crime its witnesses see. an armed or
	//aggressive one fights the thief, anyone else lets go of the crime and the fight and goes back to its package.
	//true when it chases
	bool Answer(UInt32 riderID, UInt32 thiefID);
}

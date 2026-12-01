#pragma once

#include <cstdint>

class Actor;

//a seated shooter's weapon stance through the engine's own path: its iron sights while it holds a target, its plain
//weapon-out aim otherwise
namespace Drivables::SeatSights {
	struct State {
		bool wanted = false; //the sights the settled body was last given
		bool cleared = true; //the sights have been cleared since the gun last went away
		//re-sets inside the current second, a settled body whose sights something else keeps clearing is logged once
		uint32_t sets = 0;
		float window = 0;
		bool fightLogged = false;
	};

	//settled is the gun out and the body held restrained, away the gun put away, target a held target line. the flag is
	//left to the engine through a draw or a holster
	void Keep(State& state, Actor* actor, bool settled, bool away, bool target, float dt);
	//sights off once for a living body leaving its seat
	void Release(State& state, Actor* actor);
}

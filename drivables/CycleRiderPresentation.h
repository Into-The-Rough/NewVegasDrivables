#pragma once

class PlayerCharacter;
#include "RideControlsPolicy.h"

namespace Drivables { struct Config; }

namespace Drivables::CycleRiderPresentation
{
	struct State
	{
		float wheelieTime = 0;
	};

	struct DeckMotion
	{
		float speed, kickPhase, jumpGrace, flipTime, balanceOverload;
		bool airborne;
		//the jump key is winding an ollie up
		bool winding;
		//the back key is pushing the board backwards
		bool reversing;
		bool grinding;
		//DeckGrind::Leading while it grinds
		signed char railAcross;
		//the board rests half round after a half spin, the rider rides the other way round
		bool switched;
	};

	struct CycleMotion
	{
		float forwardSpeed;
		bool airborne, boost;
		float cadenceRPM;
		bool pedalling;
	};

	void NotifyJump();
	void UpdateDeck(PlayerCharacter* player, const Config& config, const DeckMotion& motion,
		float dt, bool (*held)(RideControls::Action));
	bool UpdateCycle(PlayerCharacter* player, const Config& config, const CycleMotion& motion,
		float dt, bool (*held)(RideControls::Action));
	void AdvanceWheelie(State& state, bool held, bool airborne, float dt);
	void UpdateUnpacked(State& state, const Config& config, float forwardSpeed,
		bool aiDriving, bool airborne, float dt, bool (*held)(RideControls::Action));
}

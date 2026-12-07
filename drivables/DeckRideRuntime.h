#pragma once

#include "Config.h"
#include "../dynamics/DeckDynamics.h"
#include "../dynamics/DeckOllie.h"

class Actor;

namespace Drivables::DeckRideRuntime
{
	struct State
	{
		DeckDynamics::State motion;
		float flipTime = 0;
		float manualTime = 0;
		DeckOllie::State ollie;
		bool grinding = false;
	};

	struct Command
	{
		float dt, throttle, brake, handbrake, gradeAcceleration;
		bool boost, airborne;
		UInt8 surface;
		//a rail holds the board, its speed is the rail's
		bool grinding;
		//the board pivots round where it stalled on a slope, it holds still meanwhile
		bool turning;
		float seedForward;
	};

	enum class Landing : UInt8 {
		Clean,
		Sketchy,
		Bad
	};

	float Advance(State& state, DrivingDynamics::State& dynamics,
		const Config& config, Actor* actor, Command command, bool& balanceBailout);
	Landing JudgeLanding(float upDot, float fall);
	void GradeLanding(State& state, float upDot, float fall, bool& impactBailout);
}

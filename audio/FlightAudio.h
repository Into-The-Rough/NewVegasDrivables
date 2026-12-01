#pragma once
#include "drivables/Config.h"

namespace Drivables::SessionAudio { struct State; }

namespace Drivables::FlightAudio
{
	struct State
	{
		bool known = false;
		bool moving = false;
		float retry = 0;
	};
	struct Frame
	{
		const UInt32& vehicle;
		const UInt32& phase;
		const float& speed;
		const float& health;
		const float& damageTime;
		const float& roll;
		const float& groundGap;
		const bool& engineOn;
		const bool& ai;
		const bool& authority;
	};
	void Update(SessionAudio::State& audio, const Config& config, const Frame& frame, float dt);
	void UpdateGear(State& state, SessionAudio::State& audio, const Config& config,
		UInt32 vehicle, UInt32 phase, float dt);
}

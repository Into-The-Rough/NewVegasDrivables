#pragma once
#include "Config.h"
namespace Drivables::JumpSlowMotion
{
	struct State
	{
		bool slowmoOn = false;
		bool slowmoSpent = false;
		float slowmoLinger = 0;
		float slowmoTime = 0;
		float slowmoGroundT = 0;
	};
	struct Frame
	{
		bool passive, ai, airborne, tumbling;
		float airDuration, verticalSpeed;
		//metres from the hull origin down to the ground under the wheels, negative when beyond probe reach
		float groundGap;
	};
	//seconds of flight a jump is heading for, from its air so far, vertical speed and the gap below
	float PredictedFlight(float airDuration, float verticalSpeed, float groundGap);
	void Release(State& state, const Config& config);
	void Advance(State& state, const Config& config, Frame frame, float dt);
}

#pragma once
#include "DriveActions.h"

namespace Drivables::SpringHealthDiagnostics
{
	struct State
	{
		float timer = 0;
		float minimum[4] = { 999.0f, 999.0f, 999.0f, 999.0f };
		float maximum[4] = { -999.0f, -999.0f, -999.0f, -999.0f };
		UInt8 mode = 0;
	};
	struct Frame
	{
		bool calibrated;
		float speed;
		const float* length;
		const bool* grounded;
		bool fallback;
		float rawFront, rawRear, anchorFront, anchorRear, bodyOffset;
	};
	void Reset(State& state, UInt8 mode);
	void Update(State& state, const Config& config, const DriveActions& actions,
		const Frame& frame, float dt);
}

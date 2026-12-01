#pragma once

namespace Drivables::VehicleAudioFrame
{
	struct State
	{
		float prevShiftTimer = 0;
		SInt32 prevDirection = 1;
		bool shiftStartPending = false;
		bool shiftReversalPending = false;
		float audioDbgElapsed = 0;
		float suspLoud = 0;
		bool dismountAudioStarted = false;
	};
}

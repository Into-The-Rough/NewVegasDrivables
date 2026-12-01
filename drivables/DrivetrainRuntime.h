#pragma once

#include "Config.h"

namespace Drivables::VehicleAudioFrame { struct State; }

namespace Drivables::DrivetrainRuntime
{
	struct State
	{
		float rpm = 800.0f;
		UInt8 gear = 1;
		float clutch = 1.0f;
		float driveWheelMS = 0;
		float torqueNorm = 0;
		float tireLoadFront = 0.5f, tireLoadLeft = 0.5f;
		float tireUseFront = 0, tireUseRear = 0;
	};
	struct ShiftServices
	{
		void (*notifyGear)();
		bool (*profileAudio)();
	};
	bool Step(State& state, DrivingDynamics::State& dynamics,
		const DrivingDynamics::Parameters& parameters, const DrivingDynamics::FrameInput& input,
		const Config& config, VehicleAudioFrame::State& audio, const float& speed,
		const ShiftServices& services);
	void ObservePatchLoads(State& state, const DrivingDynamics::State& dynamics);
}

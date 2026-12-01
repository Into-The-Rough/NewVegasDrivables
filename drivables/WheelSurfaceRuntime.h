#pragma once
#include "Config.h"

namespace Drivables
{
	struct SuspensionContactFrame;
	namespace SessionAudio { struct State; }
}

namespace Drivables::WheelSurfaceRuntime
{
	struct State
	{
		DrivingDynamics::SurfaceMemory surfaceMemory[4];
		DrivingDynamics::SurfaceMemory aggregateSurfaceMemory;
		UInt8 wheelSurface[4] = {};
		SInt32 wheelMaterial[4] = { -1, -1, -1, -1 };
		float wheelMu[4] = { 0.90f, 0.90f, 0.90f, 0.90f };
		UInt8 surface = 0;
	};
	float Friction(const Config& config, UInt8 surface);
	void Advance(State& state, SessionAudio::State& audio, const Config& config,
		const DrivingDynamics::State& dynamics, const SuspensionContactFrame& frame, float dt);
}

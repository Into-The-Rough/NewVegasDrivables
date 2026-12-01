#pragma once

#include "AudioFrameState.h"

namespace DrivingDynamics { struct State; }
namespace VehicleAudio { struct PostLoadFade; }
namespace Drivables
{
	struct Config;
	namespace SessionAudio { struct State; struct MixInput; }
	namespace SoundPlayback { struct Source; }
}

namespace Drivables::VehicleAudioFrame
{
	constexpr float kClutchVolume = 0.15f;

	struct LiveSignals
	{
		const float& rpm;
		const float& torqueNorm;
		const float& clutch;
		const UInt8& gear;
		const float& boostCharge;
		const DrivingDynamics::State& dynamics;
	};

	enum class Start { Continue, Wait, StartLoops };
	Start Prepare(bool ai, VehicleAudio::PostLoadFade& fade, float& engineStartTimer, float dt);
	void ObserveShift(State& state, float shiftTimer, SInt32 direction);
	void BeginLoops(State& state);
	void Present(SessionAudio::State& state, const Config& config, const SessionAudio::MixInput& input,
		const LiveSignals& live, const SoundPlayback::Source& source, float dt);
}

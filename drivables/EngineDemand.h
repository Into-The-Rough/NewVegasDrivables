#pragma once
#include "RideControlsPolicy.h"

class TESObjectREFR;
namespace Drivables
{
	struct Config;
	namespace SessionAudio { struct State; }
	namespace SoundPlayback { struct Source; }
}

namespace Drivables::EngineDemand
{
	struct State
	{
		float startTimer = 0;
		bool running = false;
		float healthFraction = 1.0f;
		float healthPoll = 0;
		float misfireTimer = 0;
		float misfireCut = 0;
		unsigned kicks = 0;
		float kickClock = 0;
		bool kickSample = false;
	};

	struct Outputs
	{
		float& rpm;
		float& engineOmega;
		bool& boostActive;
	};

	bool ProfileAudio(const SoundPlayback::Source& source);
	void PlayLifecycleSound(const Config& config, const SoundPlayback::Source& source, const char* path);
	void Start(State& state, SessionAudio::State& audio, const Config& config,
		const Outputs& output, const SoundPlayback::Source& source, UInt8 surface);
	void Cut(State& state, SessionAudio::State& audio, const Config& config,
		const Outputs& output, const SoundPlayback::Source& source, const char* reason);
	//the refusals Ignite applies, a dry tank or failed aircraft engines
	bool CanStart(const Config& config, UInt32 vehicle);
	//running, or a motorised engine that throttle would start
	bool CanRun(const State& state, const Config& config, UInt32 vehicle);
	void Ignite(State& state, SessionAudio::State& audio, const Config& config,
		const SoundPlayback::Source& source, unsigned kicks = 0);
	//advances a kick sequence, the catch sample plays at the bottom of the last stroke
	void Crank(State& state, SessionAudio::State& audio, const Config& config,
		const SoundPlayback::Source& source, float dt);
	void ApplyDamage(State& state, TESObjectREFR* vehicle, const Config& config,
		float dt, float& throttle, const SessionAudio::State& audio, const SoundPlayback::Source& source);
	void UpdateIgnition(State& state, SessionAudio::State& audio, const Config& config,
		const Outputs& output, const SoundPlayback::Source& source, float& throttle, bool (*held)(RideControls::Action), unsigned kicks = 0);
	void ResetPlayerThrottle();
}

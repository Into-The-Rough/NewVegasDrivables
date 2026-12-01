#pragma once
#include "SessionAudio.h"

namespace Drivables { struct Config; }
namespace Drivables::SessionAudio
{
	struct MixInput
	{
		float speed = 0, rpm = 0, throttle = 0, brake = 0, torqueNorm = 0, clutch = 0;
		float load = 0, accelerationLat = 0;
		bool boosting = false, engineOn = false, exiting = false, profileAudio = false, airborne = false;
		UInt32 mountPhase = 0;
		struct Wheel { float slipPower = 0; UInt8 surface = 0; } wheel[4];
	};
	struct MixLevels { float roadDb, windDb, driftPower, metresPerSecond; };
	bool VertibirdAudio(const Config& config);
	void SilenceTyreLoops(State& state);
	void SetRoadLoopSurface(State& state, const Config& config, UInt8 surface);
	void StartFallbackEngineLoops(State& state, const Config& config);
	void StartBeds(State& state, const Config& config, bool profileAudio, UInt32 refID, UInt8 surface);
	void SeedMix(State& state, const Config& config, bool profileAudio, float rpm);
	MixLevels UpdateMix(State& state, const Config& config, const MixInput& input, float dt);
	unsigned TyreAudibleCuts();		//tyre loops stopped while still audible, for the 2 s audio log
}

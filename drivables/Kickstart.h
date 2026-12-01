#pragma once
#include "nvse/GameObjects.h"

namespace Drivables {
	struct Config;
	namespace EngineDemand {
		struct State;
	}
}

namespace Drivables::Kickstart {
	bool Owns(const Config& config, bool ai);
	//the first start of a bike in the session is a kick, every start after it is the usual one
	bool Due(const Config& config, bool ai, UInt32 refID);
	unsigned Kicks(const Config& config, bool ai, UInt32 refID);
	//lever cue as the stroke advances, marks the bike kicked, logs the sequence
	void Update(UInt32 refID, const Config& config, const EngineDemand::State& engine, float dt);
	//the kicking leg: stroke index and 0..1 phase while a kick is under way
	bool Stroke(const EngineDemand::State& engine, unsigned& index, float& t);
	//throttle against the brake at a standstill, true the frame the engine dies
	bool Stalled(const Config& config, bool running, float throttle, float brake, float speed, float clutch, float dt);
	void Reset();
}

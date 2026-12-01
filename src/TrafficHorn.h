#pragma once
#include <cstdint>

class TESObjectREFR;

namespace Drivables {
	struct Config;
}

namespace Drivables::TrafficHorn {
	struct State {
		uint32_t blocker = 0;
		float waiting = 0, cooldown = 0;
		float poll = 0, trace = 0;
		uint32_t sensed = 0;
	};

	void Update(State& state, TESObjectREFR* vehicle, const Config& config, uint32_t blocker, float dt);
	void Observe(State& state, TESObjectREFR* vehicle, const Config& config, float heading, float speed, bool enabled, float dt);
}

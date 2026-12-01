#pragma once

#include <cstdint>

class TESObjectREFR;

namespace Drivables::VehicleIntroduction {
	enum class Action : uint8_t {
		Inspect,
		Board
	};
	bool Defer(TESObjectREFR* vehicle, Action action);
	void Update();
	void Cancel();
}

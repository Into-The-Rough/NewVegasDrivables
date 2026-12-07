#pragma once

class TESObjectREFR;

namespace Drivables::BoardPickup {
	constexpr unsigned kVehicleBase = 0xAEF;

	bool CanUseShortcut();
	TESObjectREFR* ShortcutTarget();
	bool Available(TESObjectREFR* board);
	bool Begin(TESObjectREFR* board);
	void Update();
	void Reset();
}

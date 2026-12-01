#pragma once

class TESObjectREFR;
class PlayerCharacter;

namespace PlaneHUD {
	struct Telemetry;
}

namespace Drivables {
	struct Config;

	namespace NuclearRack {
		unsigned Capacity(const Config& config);
		unsigned Count(UInt32 vehicleID, const Config& config);
		bool Parked(const PlaneHUD::Telemetry& telemetry);
		bool Reload(TESObjectREFR*& vehicle, PlayerCharacter*& player, const Config& config);
		bool Take(UInt32 vehicleID, const Config& config);
		void Refund(UInt32 vehicleID, const Config& config);
	}
}

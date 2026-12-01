#pragma once

class TESObjectREFR;

//what the hostiles near a craft that carries the player make of it, written to a developer build's log: whether each
//has detected the player, whom it fights, and how far its gun reaches. it changes nothing
namespace Drivables::GroundWatch {
	//game units round the craft that is watched, s between two reports, the nearest hostiles reported, the high actors walked
	constexpr float kRange = 7000.0f, kReportSeconds = 2.0f;
	constexpr UInt32 kReported = 6, kScanned = 256;
	void Update(TESObjectREFR* ride, float dt);
	void Reset();
}

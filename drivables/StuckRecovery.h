#pragma once
#include "RecoveryPolicy.h"
#include "StuckRecoveryPolicy.h"
class TESObjectREFR;
struct hkMatrix3x4;

namespace Drivables {
	//the live body pose, its rotation and the lowest point of its resting shape
	TESObjectREFR* ReadRecoverySource(TESObjectREFR* veh, RecoveryPolicy::Pose& source,
		hkMatrix3x4& rotation, float& bottom);
	//the car seated on the ground at a spot with the ground's attitude, proven clear
	bool SeatRecoverySpot(TESObjectREFR* veh, const RecoveryPolicy::Pose& at, bool inPlace,
		hkMatrix3x4& rotation, StuckRecovery::Fit& fit, const char*& rejected);
	bool FindStuckRecovery(TESObjectREFR* veh, const RecoveryPolicy::State& state,
		RecoveryPolicy::Pose& target, hkMatrix3x4& rotation, bool& inPlace);
}

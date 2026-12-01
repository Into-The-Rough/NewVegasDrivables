#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables::CycleBoarding {
	bool Available(TESObjectREFR* vehicle);
	bool StandingPoint(TESObjectREFR* vehicle, NiVector3& feet, float& yaw, bool right = false);
	bool ApproachPoint(TESObjectREFR* vehicle, bool right, NiVector3& feet, float& yaw);
	bool NearestApproach(TESObjectREFR* vehicle, const NiVector3& player, bool& right, NiVector3& feet, float& yaw);
}

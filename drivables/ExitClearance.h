#pragma once

class TESObjectREFR;

namespace Drivables::ExitClearance {
	struct Ride {
		TESObjectREFR* ref = nullptr;
		UInt32 proxyID = 0; //the ride's own physics stand-in, never in the way
		float heading = 0;
	};

	//the spot a player leaving a ride stands on: the preferred one when nothing stands between it and the ride and
	//there is room to stand, else the other side, behind, then on top of the ride, else the preferred one as given
	bool HorseLane(TESObjectREFR* horse, const NiVector3& feet, float yaw, float advance);
	NiVector3 Choose(const Ride& ride, const NiVector3& preferred);
	//a player set down by a ride who pushes to move and goes nowhere, walled off from it, is moved to a clear spot by it
	void Watch(const Ride& ride, const NiVector3& preferred);
	void Update(float dt, bool riding);
	void Reset();
}

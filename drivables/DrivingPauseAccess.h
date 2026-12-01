#pragma once

class TESObjectREFR;

namespace Drivables::DrivingPauseAccess
{
	void HoldStill(bool begin, float dt);
	void Becalm(TESObjectREFR* vehicle);
	void TrackTravel(TESObjectREFR* vehicle);
	void BeginTravel();
	void VehicleMissing();
}

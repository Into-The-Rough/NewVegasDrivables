#pragma once

class TESObjectREFR;
class Actor;

namespace Drivables
{
	struct Config;

	void BeginCompanionRide(TESObjectREFR* veh, const Config& cfg, bool boarding = true);
	void UpdateCompanionRide(float dt);
	void LateUpdateCompanionRide();
	void ApplyCompanionPassengerVisual();
	void EndCompanionRide(bool moveToVehicle = true);
	void BeginCompanionDismount();
	void RestoreCompanionSway();
	void ReleaseCompanionRideForSave();
	bool HasCompanionPassenger();
	bool HasCompanionGunner(UInt32 vehicleRefID);
	bool HasVisibleCompanionPassenger(UInt32 vehicleRefID);
	UInt8 CompanionPassengerDoorMask(UInt32 vehicleRefID);
	bool SuppressCompanionRootMotion(UInt32 refID);
	bool IsCompanionPassenger(UInt32 refID);
	//loaded, enabled and within boarding range of the player
	bool TeammatePresent(Actor* actor);
	UInt32 SeatedCompanions(UInt32* refs, UInt32 capacity);
	UInt32 SnapshotCompanionRide(UInt32* refs, UInt32 capacity);
}

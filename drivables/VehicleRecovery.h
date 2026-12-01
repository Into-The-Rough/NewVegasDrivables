#pragma once
#include "RecoveryPolicy.h"

class TESObjectCELL;

namespace Drivables
{
	enum MountRightResult { kMountRightFailed, kMountRightUnchanged, kMountRightApplied,
		kMountRightWaiting, kMountRightSceneWaiting };
	//standUp receives the up of the stance the ground fit chose, the righted test reads it
	MountRightResult RightVehicleForMount(TESObjectREFR* veh, bool unoccupied = false, float* standUp = nullptr);
	MountRightResult PrepareVehicleForMount(TESObjectREFR* veh);
	//a fallen hull moving faster than it can be stood up at, a rider waits for it to lie still
	bool MountRightWaits(TESObjectREFR* veh);
	constexpr float kContactFullOvertravel = 18.0f;
	constexpr float kContactReleaseOvertravel = 70.0f;
	void ApplyWheelTravel(UInt8* root, const char* boneName, const char* ownName, float travel);
	constexpr float kRecoveryFadeDuration = 0.80f;
	bool BeginRecovery(RecoveryPolicy::Cause cause);
	void ObserveManualRecovery(TESObjectREFR* veh, float dt);
	bool RequestManualRecovery();
	UInt32 PlayerRecoveryVehicle();
	bool RequestPlayerRecovery(UInt32 expectedVehicle);
	void ResetWalkerChannels(Actor* veh);
	void ReplaceDriveProxy(Actor* veh);
	void ResetDriveCommonState(TESObjectREFR* veh);
	void ResetDriveVelocity();
	void SeedDriveTracking(const NiVector3& at);
	//rights or frees the current bank's vehicle on flat clear ground within 500 units and no nearer than leastShift, false when
	//none fits
	bool RecoverVehicle(float leastShift = 0);
	//moves the current bank's hull to the point and starts its drive state afresh there
	bool RelocateDrivenVehicle(TESObjectREFR* veh, const NiVector3& at, float yaw, float pitch, float roll);
	void ResetAfterPlayerTravel(TESObjectREFR* veh, PlayerCharacter* pc);
	bool RecoveryFloorAt(TESObjectREFR* veh, float x, float y, float referenceZ, float* floor);
	//skyClearance above 0 also demands nothing solid that far above the footprint
	bool RecoveryBodyClear(float x, float y, float groundZ, float yaw,
		float front, float rear, float halfTrack, const Config& c, UInt32 filterInfo,
		float skyClearance);
	bool RecoveryFleetOverlaps(const NiVector3& at, float radius, TESObjectCELL* cell, UInt32 ignoreRefID = 0);
	//nearest footprint for the profile that sits flat and clear of statics, rings out
	//from centre to maxRadius, candidates inside the avoid circle or over a fleet vehicle are skipped.
	//maxTilt is the steepest pitch along the heading accepted, 0 keeps the parking limit
	bool FindClearGround(TESObjectREFR* anchor, const Config& c, UInt32 filterInfo,
		const NiVector3& centre, float heading, float footprintRadius, float maxRadius,
		const NiVector3& avoidAt, float avoidRadius, NiVector3* outPosition, float* outFloor,
		float* outPitch = nullptr, float* outRoll = nullptr, float* outPlane = nullptr, float maxTilt = 0,
		UInt32 diagnosticBase = 0, float searchedRadius = 0);
}

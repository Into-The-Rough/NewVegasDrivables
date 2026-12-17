#pragma once
#include "HavokBodyApi.h"
#include "SuspensionAudioApi.h"

#include "ParkedVehicles.h"
#include "SceneApi.h"

namespace Drivables::CarCrushClimb {
	struct Input;
}

namespace Drivables {

	extern UInt32 s_hkLeanDiag;
	extern ParkedPose s_hkHandoffPose;

	void HkDropContactListener();
	void HkResetBipedContacts();
	UInt32 HkRecentPlayerContact();
	void HkAttachBumpedHullFilter(UInt8* body, UInt32 hullRefID);
	void HkDetachBumpedHullFilter(UInt32 hullRefID, UInt8* currentBody);
	void HkClearBumpedHullFilters();
	void HkHandOffContactListener();
	bool HkRolled();
	void HkLogPose(const char* tag, TESObjectREFR* veh);
	bool HkRecentBodyContact(float maximumAge);
	struct HkBodyTouch {
		float age = 1000.0f;
		UInt32 otherBody = 0;
		UInt32 layer = 0;
		float x = 0, y = 0, z = 0;
		bool point = false;
	};
	//the hull met a surface within maximumAge, the point is the newest drained contact
	bool HkRecentBodyTouch(float maximumAge, HkBodyTouch& out);
	void HkFollowerDespawn();
	void HkBisectSample(const char* tag, TESObjectREFR* veh);
	void HkBisectDump(const char* reason);
	bool HkBisectPhantom(TESObjectREFR* veh, NiVector3* out, void** proxyOut);
	void HkSpawnProxy(TESObjectREFR* veh, bool captureBaselines = true,
		bool force = false);
	void HkDespawnProxy(bool settlePlayerHull = false);
	bool HkReleaseDriverFilter();
	bool HkFramePrep(TESObjectREFR* veh, float dt);
	float HkDriveDrain(float seedFwd, float seedLeft);
	void HkApplyDriveDeltas(float newFwd, float newLeft, float newYaw,
		float seedFwd, float seedLeft, float seedYaw, float headingDelta);
	bool HkSetVerticalVelocity(float metresPerSecond);
	//a ride clear of the surface falls at its profile's share of gravity
	void HkAirGravity(float dt);
	void HkStabilizeRiddenHopper(float dt);
	void HkShiftMotorcycleAirWeight(float dt);
	void HkApplySuspension(TESObjectREFR* veh, float dt);
	constexpr int kBumpedHullFilterSlots = 4;
	const char* HkSnagName(HavokBody::SnagKind kind);
	const char* HkSnagSupportName(HavokBody::SnagSupportMode mode);
	void HkApplySnagAssist(TESObjectREFR* veh, float dt, float throttle,
		float serviceBrake, float handbrake, float headingVel, UInt32 filterInfo);
	float RolloverHullClearance(NiAVObject* rot, TESObjectREFR* veh,
		const float* ground, const bool* hit, const float* side, const float* forward,
		float planePitch, float planeRoll, float sinHeading, float cosHeading,
		DrivingDynamics::SupportPose* poseOut = nullptr);
	void LogRolloverVisualState(TESObjectREFR* veh, const char* phase);
	//pushOnly knocks actors over and leaves props and health alone, the hopper's run-over
	void HkForwardSweep(TESObjectREFR* veh, bool pushOnly = false);
	bool HkDrainBumpCandidate(TESObjectREFR* vehicle, const Config& config, const CarCrushClimb::Input& input, float speed);
	void BeginRollover(int wheel, float dir, float speed, float score, float startRoll, const char* reason);
	void BeginAirRollover(const LandingImpact& impact, float speed);
	void UpdateHkRollover(float dt);
}

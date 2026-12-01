#pragma once

#include <map>
#include "ParkedVehicleApi.h"
#include "VehicleBailout.h"
#include "ActorVelocity.h"

namespace Drivables
{
	struct VehicleSessionState;
	constexpr UInt32 kParkedPoseRecordVersion = 2;
	constexpr UInt32 kParkedPoseEntrySize = sizeof(UInt32) + sizeof(float) * 20 + sizeof(UInt8);
	constexpr int kMaxUnoccupiedCoasts = 16;

	struct UnoccupiedCoastState {
		bool active = false;
		UInt32 vehRefID = 0;
		float missingTime = 0;
		float liftLoss = 0;
		float age = 0, departingHeld = 0;
		float speed = HUGE_VALF; //m/s, unmeasured until the first step
		VehicleBailout::CoastRestState rest;
	};
	extern float s_dbgHullClip, s_dbgHullPost, s_dbgHullAnchorZ;

	struct ParkedPose
	{
		NiVector3 refPosition;
		float refYaw;
		hkQuaternion bodyRotation;
		NiMatrix33 leanRotation;
		NiVector3 leanTranslation;
		bool fromProxy;

		ParkedPose()
			: refPosition{ 0, 0, 0 }, refYaw(0), bodyRotation(0, 0, 0, 1),
			leanTranslation{ 0, 0, 0 }, fromProxy(false)
		{
			memset(&leanRotation, 0, sizeof(leanRotation));
			leanRotation.cr[0][0] = leanRotation.cr[1][1] = leanRotation.cr[2][2] = 1.0f;
		}
	};
	struct ParkedMotionState
	{
		UInt8* root = nullptr;
		NiVector3 lastPosition = {};
		float settleTime = 0;
		float stableTime = 0;
		bool frozen = false;
		bool poseBound = false;
	};
	extern std::map<UInt32, ParkedPose> s_parkedPoses;
	extern std::map<UInt32, ParkedMotionState> s_parkedMotion;

	void ParkedHullDrop(UInt32 vehRefID);
	void ParkedHullDropAll();
	void ParkedHullDrainQueue();
	void ParkedHullArmPending();
	bool ResolveSupportHull(UInt32 id, const DrivingDynamics::SupportPoint*& supportHull,
		size_t& supportHullCount);
	float SupportHullReach(UInt32 id);
	bool HoodHitCheck(TESObjectREFR* veh, const NiVector3& pos);
	bool ParkedPoseFinite(const ParkedPose& pose);
	//kParkedPose_None means the vehicle never had a usable pose. kParkedPose_Displaced
	//means it has one and is not standing on it, which is a failure to be corrected and
	//not a new parking spot
	enum ParkedPoseState { kParkedPose_None, kParkedPose_Held, kParkedPose_Displaced };
	ParkedPoseState LookupParkedPose(Actor* veh, const ParkedPose** outPose);
	bool ParkedPoseBeyondEnvelope(const NiVector3& position, const ParkedPose& pose);
	const ParkedPose* FindParkedPose(Actor* veh);
	void ResetParkedPoseRecovery();
	void ResetParkedChildPose(TESObjectREFR* veh);
	void ResetParkedPoseChannels(TESObjectREFR* veh);
	bool ApplyLeanMatrix(Actor* veh, const float* rotation, float zOff);
	bool ApplyParkedPose(Actor* veh, const ParkedPose& pose);
	bool CaptureParkedPose(Actor* veh, bool fromProxy);
	bool ParkedSupportDatum(Actor* veh, float* outDatum, float* outCorners = nullptr);
	void PrepareFreshParkedPose(Actor* veh);
	void MarkParkedFrozen(Actor* veh);
	void ResetParkedHoldFight();
	void ParkedHullGhost(UInt32 vehRefID);
	void ParkedHullEnsure(Actor* veh);
	void ParkedHullReconcile();
	bool CapturePresentedBodyRotation(Actor* veh, HavokBody::Rotation& rotation);
	void ParkedFrozenRemove(UInt32 refID);

	struct BailoutCoastPending {
		BailoutSnapshot bailout;
		VehicleBailout::Vector3 linear;
		VehicleBailout::Vector3 angular;
		HavokBody::Rotation bodyRotation;
		UInt32 vehRefID = 0;
		float wait = 0;
		bool active = false;
		bool bodyRotationValid = false;
		bool stabilized = false;
	};
	extern BailoutCoastPending s_bailoutCoastPending;

	void BeginUnoccupiedCoast(TESObjectREFR* veh);
	bool AnyUnoccupiedCoast();
	bool IsUnoccupiedCoasting(UInt32 vehRefID);
	float UnoccupiedCoastSpeed(UInt32 vehRefID);
	VehicleSessionState* UnoccupiedCoastBank(UInt32 vehRefID);
	bool ResumeUnoccupiedCoast(UInt32 vehRefID, VehicleSessionState& destination);
	void ClearUnoccupiedCoasts();
	void UpdateUnoccupiedCoast(float dt);
	bool ArmBailoutCoast(Actor* veh, const BailoutSnapshot& snapshot);
	bool SeedBailoutCoastBody(const BailoutCoastPending& pending);
	bool IsRecoveryParkedProxy(TESForm* baseForm);
}

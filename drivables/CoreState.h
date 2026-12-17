#include "AiDriver.h"
#include "ActorProtectionApi.h"
#include "GlassDamageRuntime.h"
#include "VehiclePersistence.h"
#include "../audio/CueApi.h"
#include "../audio/CreatureSounds.h"
#include "ControllerSupport.h"
#include "HopperRuntime.h"
#include "WallResponse.h"
#include "LandingRuntime.h"
#include "ChassisAttitude.h"
#include "RolloverPose.h"
#include "VehiclePoseDiagnostics.h"
#include "JumpSlowMotion.h"
#include "BodyHeaveRuntime.h"
#include "MountSeat.h"
#include "DrivingSeat.h"
#include "CycleRiderPresentation.h"
#include "MountGaitInput.h"
#include "MountSolo.h"
#include "SessionLimits.h"
#include "MountJump.h"
#include "MountAnimation.h"
#include "MountSwimming.h"
#include "WheelSurfacePresentation.h"
#include "ChassisPresentation.h"
#include "WheelPose.h"
#include "WheelClearance.h"
#include "ContactSampling.h"
#include "MountSuspension.h"
#include "RoadSupportRuntime.h"
#include "WheelSurfaceRuntime.h"
#include "SuspensionSpringState.h"
#include "SteeringRuntime.h"
#include "PlanarMotionRuntime.h"
#include "DrivetrainRuntime.h"
#include "DriveActions.h"
#include "RideNavigation.h"
#include "RideIntent.h"
#include "RideStop.h"
#include "MountMotion.h"
#include "HorseFootwork.h"
#include "MountTemperament.h"
#include "EngineDemand.h"
#include "SpringHealthDiagnostics.h"
#include "DynamicsDiagnostics.h"
#include "ActorAnimationApi.h"
#include "CameraSettings.h"
#include "HeadlightRuntime.h"
#include "HoodDamageRuntime.h"
#include "HavokBodyApi.h"
#include "BeachedAssist.h"
#include "RoadsideDestruction.h"
#include "HorseCareAccess.h"
#pragma once
#include "IdleQueue.h"
#include "ParkedDiscovery.h"
#include "VehicleRootPose.h"
#include "RideTransition.h"
#include "ActorPlacementApi.h"
#include "VehicleProfiles.h"
#include "RideEvents.h"
#include "MaterialApi.h"
#include "../audio/LoopApi.h"
#include "HudApi.h"
#include "audio/FlightAudio.h"

#include <map>
#include <set>
#include <vector>
#include "DoorAnimation.h"
#include "RoadsideFx.h"
#include "ExhaustFx.h"
#include "VehicleBailout.h"
#include "../dynamics/HopperDynamics.h"
#include "MotorcycleDramaFx.h"
#include "../dynamics/MotorcyclePitch.h"
#include "../dynamics/MotorcycleRiderRelease.h"
#include "../dynamics/LandingDamage.h"
#include "../dynamics/HoverDynamics.h"
#include "../dynamics/HoverBikeHop.h"
#include "../dynamics/HoverBikeDodge.h"
#include "../dynamics/BoatDynamics.h"
#include "../dynamics/HoverGlide.h"
#include "../dynamics/FlightPlanner.h"
#include "../dynamics/RotorcraftDamage.h"
#include "../dynamics/AiSteering.h"
#include "../dynamics/FormationFollow.h"
#include "../dynamics/WanderSteer.h"
#include "DeckRideRuntime.h"
#include "../dynamics/HavokBody.h"
#include "../audio/BicycleAudioState.h"
#include "../audio/SessionAudio.h"
#include "CarAnim.h"
#include "CycleAnim.h"
#include "DeckAnim.h"
#include "SceneApi.h"
#include "SuspensionRuntime.h"
#include "SceneQueries.h"
#include "OccupantSway.h"
#include "LivingMount.h"
#include "HorseFall.h"
#include "HorseStamina.h"
#include "HorseHoofTrace.h"
#include "RecoveryPolicy.h"
#include "CompanionMountPolicy.h"
#include "CompanionMountCatchup.h"
#include "ReferenceMoveApi.h"
#include "ReferenceLifetimeApi.h"
#include "SpawnRetirement.h"

//shared surface of Drivables.cpp core state, definitions stay in the cpp
//include after the engine headers

namespace Drivables {
	typedef UInt32(__thiscall* SetLocationFn)(TESObjectREFR*, const NiVector3*);
	typedef bool(__thiscall* RootMotionFn)(UInt8*, NiVector3*, Actor*, UInt32, UInt32);
	typedef double(__thiscall* CameraRiderPrepareFn)(PlayerCharacter*);
	typedef int(__thiscall* CameraUpdateFn)(void*, void*);

	struct RecentHit {
		UInt32 refID;
		float cooldown;
	};

	struct BailoutSnapshot {
		VehicleBailout::Outcome outcome;
		VehicleBailout::Vector3 velocity;
		VehicleBailout::Vector3 outward;
		NiVector3 exitPosition = {};
		bool exitPositionValid = false;
		bool retainVehicleMotion = false;
		bool bicycleFall = false;
	};

	//thiscall(Actor*, char). resolves the controller through process vtbl+0x28C then sets
	//or clears bit 0x800 in charCtrl+0x414. with it set MobileObject::Move skips the
	//GetPosition read-back at 0x930080 and commands the proxy toward the ref instead
	constexpr UInt32 kAddr_SetProxyFollowsRef = 0x931FB0;
	constexpr UInt32 kAddr_SoundSetVolume = 0xAD89E0; //thiscall(handle, float)
	constexpr UInt32 kForm_GrenadeGasExplosion = 0x0012701D;
	constexpr UInt32 kFunc_CdBodyRoot = 0x624020; //hkpCdBody parent walk, +0x0C
	constexpr UInt32 kFunc_ListenerNoOp = 0x4534F0; //the engine's own listener stub
	constexpr UInt32 kParkedHullArmFrames = 120;

	struct SnagRuntime {
		float stalledTime = 0;
		float probeCooldown = 0;
		float assistTime = 0;
		float retryCooldown = 0;
		float centerRise = 0;
		float leadRise = 0;
		float exitRise = 0;
		float liftDelta = 0;
		UInt32 centerBase = 0;
		UInt32 leadBase = 0;
		UInt32 exitBase = 0;
		HavokBody::SnagKind kind = HavokBody::kSnagNone;
		HavokBody::SnagSupportMode supportMode = HavokBody::kSnagSupportNone;
		UInt32 gateMask = 0;
		float drivenSlip = 0;
		int direction = 0;
		bool ramp = false;
	};

	using ContactPatch = DrivingDynamics::ContactPatch;

	constexpr UInt32 kAddr_TESPtr = 0x11DEA10;
	constexpr UInt32 kFunc_UpdateCFilter = 0xC9D5D0; //bhkEntity::UpdateCFilter
	constexpr UInt32 kFunc_AddContactListener = 0xC9C540; //hkpEntity, hkSmallArray at +0x200
	//a listener it cannot find is written at array[-1], so only ever call it on a body we
	//have just re-proven is the proxy's live entity
	constexpr UInt32 kFunc_RemoveContactListener = 0xC9C140;
	constexpr UInt32 kAddr_ActorDamageModAV = 0x881130; //Actor::DamageModActorValue float, positive restores
	constexpr UInt32 kAddr_InterfaceManager = 0x11D8A80;

	extern Config s_cfgGlobal;
	extern NiVector3 s_savedPlayerRotation;
	extern RecentHit s_recentHits[16];
	extern UInt32 s_dbgAirChassis;
	extern UInt32 s_dbgZCaps, s_dbgAirTethers;
	extern UInt32 s_dbgLandCapture;
	extern UInt32 s_dbgRailFrames;
	extern UInt32 s_dbgRoadGapFrames;
	extern UInt32 s_dbgRoadPost;
	extern UInt32 s_dbgRealityCuts;
	extern UInt32 s_recentHitCount;
	extern bool s_camPinned;
	extern bool s_dbCrosshair;
	extern bool s_dbDrawn;
	Actor* CurrentDriverActor();
	extern bool s_impactShakeApplied;
	extern bool s_savedPlayerRotationValid;
	extern float s_savedChaseMax, s_savedVanityMin;
	extern float s_dbgAirUp, s_dbgAirGap, s_dbgAirContactGap;
	extern float s_dbgGndStep;
	extern float s_dbgRailAmp;
	extern float s_dbgRoadPlane, s_dbgRoadGap;
	extern float s_impactShakeMult, s_impactShakeTime, s_impactShakeDuration;
	extern float s_impactShakePitch, s_impactShakeRoll;
	extern float s_savedShoulderX, s_savedShoulderZ;
	extern float s_dbgTripScore;
	extern volatile UInt32 s_liveVehicles[16];
	extern UInt32 s_snagProbeCount;
	extern bool s_prevLightKey;
	extern std::map<UInt32, UInt32> s_parkedHull;
	extern std::map<UInt32, UInt32> s_parkedHullArm;
	extern std::set<UInt32> s_parkedHullSkip;
	extern std::vector<UInt32> s_parkedHullQueue;

	bool ProbeRay(float x0, float y0, float z0, float x1, float y1, float z1,
		UInt32 filterInfo, float* outFrac, UInt32* outActorRefID = nullptr,
		TESObjectREFR** outOwner = nullptr, int* outMaterial = nullptr,
		UInt8** outHkBody = nullptr, NiVector3* outNormal = nullptr,
		bool skipDriveBody = true, bool* outComplete = nullptr, UInt32* outLandTextureID = nullptr);

	TESObjectREFR* ResolveVehicleRef();
	Actor* ResolveVehicle();
	void StartLoopFile(SoundHandle* h, const char* file, float vol);
	void StopLoopHandle(SoundHandle& handle);
	bool IsRegisteredVehicleActor(TESObjectREFR* refr);
	bool IsLivingMountActor(TESObjectREFR* refr);
	UInt8* GetCharCtrl(Actor* actor);
	char RouteVehicleActivation(Actor* veh, TESObjectREFR* activator,
		UInt8 arg3, TESForm* arg4, UInt32 arg5);
	char RouteHullActivation(TESObjectREFR* hull, TESObjectREFR* activator,
		UInt8 arg3, TESForm* arg4, UInt32 arg5);
	//true while the vehicle interaction message box is open for this refID
	bool VehicleMenuOpenFor(UInt32 refID);
	float HoverAscendLift();
	float HoverVerticalCommand();
	UInt32 SiblingFormID(TESObjectREFR* veh, UInt32 lowID);
	Config* ProfileForForm(UInt32 baseFormID);
	Config* ProfileForVehicle(TESObjectREFR* veh);
	float PrepareHullFireDamage(UInt32 refID, UInt32 profileForm, float health,
		float amount);
	float RestHover(TESObjectREFR* veh, const Config& c, const float* gnd);
	float Remap(float v, float inA, float inB, float outA, float outB);
	int MaterialSurfaceType(int material);
	bool ProbeGround(float x, float y, float z, UInt32 filterInfo, float* outZ,
		int* outMaterial, TESForm** outBaseForm = nullptr,
		TESObjectREFR* ignoreA = nullptr, TESObjectREFR* ignoreB = nullptr,
		UInt32* outOwnerRefID = nullptr, UInt8** outHkBody = nullptr,
		NiVector3* outNormal = nullptr, GroundContactTrace* outTrace = nullptr);
	bool ProbeRotorSurface(const NiVector3& hub, UInt32 filterInfo, float* outZ,
		int* outMaterial, TESObjectREFR* hull, TESObjectREFR* proxy, NiVector3* normal,
		bool& complete);
	using SceneQueries::ProbeWaterHeight;

	UInt32 DrivablesFrame();
	bool PlayerBodyCulledThisFrame();
	void TearHood(TESObjectREFR* veh, float velWX, float velWY);
	UInt8* FindHoodBone(TESObjectREFR* veh);
	TESObjectREFR* NearestKnownVehicle(const NiVector3& pos, float maxDist);
	bool KeyHeld(UInt32 scancode);
	void SetCrosshairVisible(bool visible);
	void BindNodeRest(UInt8* root);
	UInt8* NodeWheel(UInt8* root, const char* name, float spinAng, float travel);
	void ApplyWheelSteer(TESObjectREFR* veh, float steer, float dt);
	void ApplyChassisLeanBody(TESObjectREFR* veh);
	bool ProbeTandemSideGround(TESObjectREFR* veh, TESObjectREFR* ignoreB, const Config& c,
		float sh, float ch, float pz, UInt32 filterInfo, float lateral, float* ground);
	void HulkSwap(TESObjectREFR* veh);
	void FreezeAllSequences(Actor* veh);
	void ResetTandemPresentation(float groundZ);
	void ResetDynamicsState(UInt32 baseFormID);
	bool ResumeRaceMotion(UInt32 vehicle, float speed, float dt);
	void ResetFallTime(Actor* actor, UInt8* rawCtrl);
	void ReleaseSlowmo();
	void SetVehicleLifeState(Actor* veh, UInt32 target);
	bool IsRegisteredVehicleBase(TESForm* base);
	void QueueCollisionDamage(float speed, bool tumble = false, float energyKJ = 0);
	float WrapDegrees(float angle);
	void SetLoopVolDb(SoundHandle& h, float db);
	void SetLoopPitchPct(SoundHandle& h, float pct);

	void SampleSuspensionContacts(TESObjectREFR* veh, TESObjectREFR* ignore,
		UInt32 filterInfo, SuspensionContactFrame& frame);
	void UpdateSuspensionSprings(TESObjectREFR* veh, SuspensionContactFrame& frame,
		float dt, bool wheelEligible, float verticalSpeed, bool effects);
	void PoseSuspensionWheels(UInt8* root, const float railTravel[4],
		SuspensionWheelVisualFrame& frame);
	bool UpdatePassiveVehiclePhysics(TESObjectREFR* veh, float dt);

	//per-session simulation bank: one instance per concurrently driven vehicle,
	//s_cur selects the bank and the defines below keep the historical names working
	struct VehicleSessionState {
		//Drivables.cpp
		bool driving = false;
		UInt32 vehRefID = 0;
		float heading = 0;
		NiVector3 prevPos;
		UInt32 crashFrames = 0;
		float prevTrueVel = 0;
		float crashSpeed = 0;
		bool impactBailoutPending = false;
		bool balanceBailoutPending = false;
		bool driveActive = false;
		UInt8 livingMountSavedLifeState = 0;
		bool livingMountLifeStateSaved = false;
		bool livingMountLifeStateLent = false; //the saved state stands in for the restraint while a save is written
		bool aiDriving = false;
		bool passiveMotion = false;
		UInt32 aiHandoverMountID = 0;
		bool aiHandoverRob = false;
		UInt32 pendingStopRefID = 0;
		UInt8 curAnimGroup = 0;
		MountMotion::State mountMotion;
		HorseFootwork::State horseFootwork;
		MountTemperament::State mountTemperament;
		float livingMountAirSeconds = 0;
		bool livingMountSoundAirborne = false;
		bool livingMountFallAirborne = false;
		HorseFall::Presentation livingMountFallPresentation;
		float livingMountFallCooldown = 0;
		float livingMountFallLogTimer = 0;
		unsigned livingMountRaceEntrant = ~0u;
		HorseStamina::State livingMountStamina;
		LivingMount::FastHoofState livingMountFastHooves;
		float appliedPitch = 0;
		float appliedRoll = 0;
		float leanPrevSpeed = 0;
		float terrainPitch = 0;
		float terrainRoll = 0;
		float leanPrevHeading = 0;
		bool airborne = false;
		float vz = 0;
		float prevVehZ = 0;
		float airTime = 0;
		float attPrevPitch = 0;
		float attPrevRoll = 0;
		float bounceOff = 0;
		float bounceVel = 0;
		bool wheelAir[4] = {};
		float boostCharge = 100.0f;
		bool boostBlocked = false;
		bool boostActive = false;
		float driftP = 0;
		MotorcycleDramaFx::State motorcycleFx;
		float wheelspin = 0;
		bool handbrake = false;
		SessionAudio::State audio;
		EngineDemand::State engineDemand;
		bool fuelWarned = false;
		SteeringRuntime::State steering;
		PlanarMotionRuntime::State planarMotion;
		DrivetrainRuntime::State drivetrain;
		ContactSampling::State contacts;
		SuspensionSprings::State springs;
		MountSuspension::State mountSuspension;
		RoadSupportRuntime::State roadSupport;
		WheelSurfaceRuntime::State wheelSurfaceRuntime;
		bool fFrontGnd = true;
		bool fRearGnd = true;
		float fBodyZ = 0;
		bool fZeroed = false;
		float fZBias = 0;
		float fBodyZVel = 0;
		HopperRuntime::State hopper;
		HoverDynamics::State hoverMotion;
		HoverBikeHop::State hoverHop;
		HoverBikeDodge::State hoverDodge;
		BoatDynamics::State boatMotion;
		HoverGlide::State hoverGlide;
		VehiclePoseDiagnostics::HoverPublicationState hoverPublication;
		float hoverAscend = 0;
		float hoverVertCmd = 0;
		bool hoverClimbRequested = false;
		float hoverAscendDiag = 0;
		FlightPlanner::State flight;
		FlightPlanner::Command flightCmd;
		RotorcraftDamage::State rotorDamage;
		float rotorDamageTime = 0;
		float rotorScrapeGain = 0;
		float rotorScrapeRetry = 0;
		int rotorDamageStage = -1;
		bool rotorScraping = false;
		//a rotorcraft clear of the ground and the s since it last was with no lift left, the s its hull has been spent
		//under an ai driver and the s since the player was put out of it
		bool rotorAloft = false;
		float rotorFallAge = 1e9f, spentClock = 0, spentFuse = 0;
		FlightAudio::State flightAudio;
		bool flightCmdValid = false;
		//set each main loop pass, the rigid shell owns translation while true and the
		//follower chase, glide lift and car crash detection all stand down
		bool flightAuthority = false;
		float gndAvgPrev = 0;
		float gndVz = 0;
		float gndGrace = 0;
		float fFrontGrace = 0;
		float fRearGrace = 0;
		UInt32 departingRiderID = 0;
		UInt16 departingRiderGroup = 0;
		LandingDamage::State landingDamage;
		RolloverPose::State rolloverPose;
		UInt32 realityFrames = 0;
		float fRollSLERP = 0;
		float fPitchSLERP = 0;
		int fStuckFrames = 0;
		float fCollVel = 0;
		float fCollTimer = 0;
		float fCollEnergyKJ = 0;
		bool fCollTumble = false;
		DrivingDynamics::TumbleDamageState tumbleDamage;
		float fLastX = 0;
		float fLastY = 0;
		float fLastZ = 0;
		float dbgTrueX = 0;
		float dbgTrueY = 0;
		float dbgTrueT = 0;
		bool dbgTrueValid = false;
		float wheelAirTelem = 0;
		float trueHorizMS = 0;
		float trueVzMS = 0;
		float trueWX = 0;
		float trueWY = 0;
		float moveWX = 0;
		float moveWY = 0;
		DriveActions actions;
		bool motorcycleAirBoostReleased = false;
		float motorcycleAirPitchInput = 0;
		float motorcycleAirPitchDelta = 0;
		float motorcycleSideFallTime = 0;
		MotorcycleRiderRelease::Landing motorcycleLanding;
		DrivingDynamics::State dynamics;
		SpringHealthDiagnostics::State springHealth;
		DynamicsDiagnostics::LoadWindow loadWindow;
		HeadlightState headlights;
		UInt8 rearLampState = 0;
		ExhaustFx::State exhaust;
		UInt32 hkProxyID = 0;
		UInt8 hkContactSlot = 0xFF;
		bool hkLive = false;
		float hkLenRest[4] = {};
		SnagRuntime snag;
		BeachedAssist::State beached;
		UInt32 snagAssistCount = 0;
		HoodDamage::State hoodDamage;
		float glassAssert = 0;
		RideTransition::State transition;

		RideNavigation::State navigation;
		CompanionMountCatchup::State companionCatchup;
		const char* aiEndReason = nullptr;
		AiDriver::State aiNpc;
		UInt32 chaseSpawnedDriverID = 0;
		//the player put the driver at the controls: the ride is handed back, never taken from it
		bool lent = false;
		UInt32 rootMotionDriverRefID = 0;
		//drivables/RideApi.h ride orchestration
		UInt8 rideSource = 0; //RideSource
		UInt32 rideDriverParamID = 0; //caller-supplied driver, 0 = configured test default
		UInt8 rideEndReason = 0; //RideEndReason
		RideIntent::State intent;
		bool aiMountRight = false; //the side the npc climbed on from
		UInt8 aiDismountStage = 0; //1 pulling up, 2 clip playing, 3 stepped off
		float aiDismountTimer = 0;
		RideStop::Plan aiStop;
		DeckRideRuntime::State deckRide;
		WheelSurfacePresentation::State wheelSurfacePresentation;
		ChassisPresentation::State chassisPresentation;
		WheelPose::State wheelPose;
		WheelClearance::State wheelClearance;
		ControllerSupport::State controllerSupport;
		WallResponse::State wallResponse;
		LandingRuntime::State landing;
		ChassisAttitude::State chassisAttitude;
		JumpSlowMotion::State jumpSlowMotion;
		BodyHeaveRuntime::State bodyHeave;
		MountSeat::State mountSeat;
		MountGaitInput::State mountGaitInput;
		MountSolo::State mountSolo;
		MountJump::State mountJump;
		MountAnimation::State mountAnimation;
		MountSwimming::State mountSwimming;
		//drivables/HavokPhysics.cpp
		HavokBody::PhysicalRolloverState hkRollover;
		float hkDuSmooth[4] = {};
		float hkSuspN[4] = {};
		float hkBumpDepthPrev[4] = {};
		float hkBumpRate[4] = {};
		bool hkBumpDepthValid[4] = {};
		HavokBody::SuspensionBumpFrame hkBumpFrame;
		float hkDvAccum = 0;
		float hkDvLatAccum = 0;
		float hkDYawAccum = 0;
		float hkPrevCmdWX = 0;
		float hkPrevCmdWY = 0;
		float hkPrevCmdYaw = 0;
		float hkDrainAccum = 0;
		float hkDrainLatAccum = 0;
		float hkDrainYawAccum = 0;
		bool hkPrevCmdValid = false;
		float hkMassGrace = 0;
		float hkRespawnCd = 0;
		float hkPinnedTime = 0;
		float hkPinnedFloor = 0;
		float hkPinnedCooldown = 0;
		float hkTelem = 0;
		UInt32 hkFollowID = 0;
		bool hkFollowLive = false;
		//a tumbling follower is the solver's, the chase stands down and the tumble
		//pose is read back from the body until recovery rights it
		bool hkFollowSolverOwned = false;
		float hkTumblePrevPitch = 0;
		float hkTumblePrevRoll = 0;
		bool hkTumblePrevValid = false;
		float hkFollowCd = 0;
		NiVector3 hkFollowPrev = {};
		NiVector3 hkFollowBodyStart = {};
		NiVector3 hkFollowFramePrev = {};
		float hkFollowPrevYaw = 0;
		float hkFollowSync = 0;
		bool hkFollowPrevValid = false;
		float hkSunkTime = 0;
		UInt8 hkGroundRejectLogs = 0;
		float hkFrameDt = 0.016f;
		DrivingSeat::State riderSeat;
		float hkPrevVzRaw = 0;
		float hkKickDiagCooldown = 0;
		UInt32 hkSuspensionDiagBody = 0, hkSuspensionDiagFrame = 0;
		float hkSuspensionDiagImpulse = 0, hkSuspensionDiagDeltaRaw = 0;
		UInt32 hkFreeFrames = 0;
		bool hkPrevVzValid = false;
		bool hkImpulsedThisFrame = false;
		UInt8* hkWorldObj = nullptr;
		NiAVObject* hkRoot = nullptr;
		TESObjectREFR* hkRef = nullptr;
		float hkLastContactAge = 1000.0f;
		float hkLastTouchAge = 1000.0f;
		HavokBody::Frame hkFrame;
		bool hkPosePending = false;
		bool hkPoseHandoff = false;
		bool hkMountRightPending = false;
		float hkMountRightWait = 0;
		//drivables/Tyres.cpp
		SkidMarks::Track skidTracks[6];
		float skidCredit = 0;
		UInt8 skidNextTrack = 0;
		UInt32 skidVariantRun = 0;
		//drivables/VehicleRecovery.cpp
		float wheelTravel[4] = {};
		float recoveryCooldown = 0;
		RecoveryPolicy::State recovery;
		RecoveryPolicy::Cause recoveryCause = RecoveryPolicy::Cause::Automatic;
		float recoveryProbeTimer = 0;
		bool recoveryNearGround = false, recoveryNoFloor = false, recoveryBelowTerrain = false;
		RecoveryPolicy::Pose recoveryProbePose;
		bool recoveryCooldownNotice = false;
		Config cfg;
		UInt32 uncullFrames = 0;

		float hkComX = 0;
		float hkComY = 0;
		UInt8* hkBody = nullptr; //frame-scope, refreshed by HkFramePrep
		UInt8 tyrePopped = 0; //bit per wheel, fl fr rl rr r2l r2r
		UInt8 tyreLeak = 0; //bit per wheel, losing air toward a flat
		float tyreDeflate[6] = {}; //0 inflated .. 1 flat, drives visuals and stance
		CycleRiderPresentation::State cyclePresentation;
		MotorcyclePitch::State motorcyclePitch;
		//drivables/RiderAnim.cpp driver and rider core
		VehicleBailout::BalanceLossState riderBalance;
		bool seatedRiderActive = false;
		OccupantSway::State driverSway;
		UInt32 seatedRiderIdleFormID = 0;
		CarAnim::Rider carAnim;
		CycleAnim::Rider cycleAnim;
		DeckAnim::Rider deckAnim;
		IdleQueue::Request driverIdle;
		UInt32 seatedRiderIdleRequests = 0;
		float seatedRiderIdleRetry = 0;
		bool seatedRiderIdleActive = false;
		bool seatedRiderIdleEverActive = false;
		UInt32 seatedRiderBaseLow = 0;
		NiVector3 seatedRiderSeatLocal = {};
		NiVector3 seatedRiderWorld = {};
		NiMatrix33 seatedRiderRotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		NiMatrix33 seatedRiderAxisCorrection = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		bool seatedRiderWorldValid = false;
		NiNode* seatedRiderVehicleSceneRoot = nullptr;
		NiAVObject* seatedRiderVehicleFrame = nullptr;
		bool seatedRiderVehicleFrameMissingLogged = false;
		NiNode* seatedRiderSceneRoot = nullptr;
		NiNode* seatedRiderVisualPivot = nullptr;
		bool seatedRiderVisualActive = false;
		bool seatedRiderVisualMissingLogged = false;
		UInt32 seatedRiderNodeVehicle = 0;
		UInt32 seatedRiderNodeEpoch = 0;
		UInt32 seatedRiderPivotEpoch = 0;
		NiVector3 seatedRiderRootRef = {}; //the seat clip's Bip01 NonAccum, held once captured
		NiMatrix33 seatedRiderRootRefRotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		bool seatedRiderRootRefValid = false;
		bool seatedRiderWeaponStateSaved = false;
		bool seatedRiderSavedWantsWeaponOut = false;
		bool seatedRiderSavedWeaponOut = false;
		float bicycleLean = 0;
		BicycleAudio::State bicycleAudio;
		float bicyclePitchTimer = 0;
	};

	static_assert(HorseHoofTrace::kSlots == kMaxAiSessions + 1);
	extern VehicleSessionState s_playerSession;
	extern VehicleSessionState s_aiSessions[kMaxAiSessions];
	extern UInt32 s_aiSessionCap; //ini iMaxAiDrivers, 1..kMaxAiSessions
	//thread local: the engine moves actors on ai linear task threads, a shared pointer
	//would let a worker's bank swap tear the main thread's view mid frame
	extern thread_local VehicleSessionState* s_cur;

	//swaps the live bank for a scope, engine-time hooks and the frame handler restore on exit
	struct BankScope {
		VehicleSessionState* prev;
		BankScope(VehicleSessionState* bank)
		{
			prev = s_cur;
			s_cur = bank;
		}
		~BankScope() { s_cur = prev; }
	};

	inline bool IsAiBank(const VehicleSessionState* bank)
	{
		return bank >= s_aiSessions && bank < s_aiSessions + kMaxAiSessions;
	}

	inline VehicleSessionState* SessionForVehicle(UInt32 refID)
	{
		if (s_playerSession.driveActive && s_playerSession.vehRefID == refID)
			return &s_playerSession;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driveActive && s_aiSessions[i].vehRefID == refID)
				return &s_aiSessions[i];
		return nullptr;
	}

	inline bool AnySessionDriving(UInt32 refID)
	{
		if (s_playerSession.driving && s_playerSession.vehRefID == refID) return true;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving && s_aiSessions[i].vehRefID == refID) return true;
		return false;
	}

	inline VehicleSessionState* AiBankAcquire()
	{
		UInt32 cap = s_aiSessionCap ? s_aiSessionCap : kMaxAiSessions;
		if (cap > kMaxAiSessions) cap = kMaxAiSessions;
		for (UInt32 i = 0; i < cap; i++) {
			VehicleSessionState& b = s_aiSessions[i];
			if (!b.driving && !b.driveActive && !b.transition.phase) return &b;
		}
		return nullptr;
	}

	inline UInt32 AiBanksDriving()
	{
		UInt32 n = 0;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving) n++;
		return n;
	}

	inline bool IsAiSessionDriver(UInt32 refID)
	{
		if (!refID) return false;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].aiNpc.RefID() == refID) return true;
		return false;
	}
}

#define s_actions (s_cur->actions)
#define s_aiDriving (s_cur->aiDriving)
#define s_aiEndReason (s_cur->aiEndReason)
#define s_chaseDriverSpawnedID (s_cur->chaseSpawnedDriverID)
#define s_aiHandoverMountID (s_cur->aiHandoverMountID)
#define s_aiNpc (s_cur->aiNpc)
#define s_airAttitude (s_cur->chassisAttitude.airAttitude)
#define s_airDur (s_cur->landing.airDur)
#define s_airPresentation (s_cur->chassisAttitude.airPresentation)
#define s_airSpd (s_cur->landing.airSpd)
#define s_airTerr (s_cur->landing.airTerr)
#define s_airTime (s_cur->airTime)
#define s_airborne (s_cur->airborne)
#define s_appliedPitch (s_cur->appliedPitch)
#define s_appliedRoll (s_cur->appliedRoll)
#define s_attPrevPitch (s_cur->attPrevPitch)
#define s_attPrevRoll (s_cur->attPrevRoll)
#define s_balanceBailoutPending (s_cur->balanceBailoutPending)
#define s_bodyOff (s_cur->bodyHeave.bodyOff)
#define s_boostActive (s_cur->boostActive)
#define s_boostBlocked (s_cur->boostBlocked)
#define s_boostCharge (s_cur->boostCharge)
#define s_bounceOff (s_cur->bounceOff)
#define s_bounceVel (s_cur->bounceVel)
#define s_crankAng (s_cur->wheelPose.crankAng)
#define s_crashFrames (s_cur->crashFrames)
#define s_crashSpeed (s_cur->crashSpeed)
#define s_curAnimGroup (s_cur->curAnimGroup)
#define s_dbgTrueT (s_cur->dbgTrueT)
#define s_dbgTrueValid (s_cur->dbgTrueValid)
#define s_dbgTrueX (s_cur->dbgTrueX)
#define s_dbgTrueY (s_cur->dbgTrueY)
#define s_dmgHpFrac (s_cur->engineDemand.healthFraction)
#define s_dmgPoll (s_cur->engineDemand.healthPoll)
#define s_driftP (s_cur->driftP)
#define s_driveActive (s_cur->driveActive)
#define s_livingMountSavedLifeState (s_cur->livingMountSavedLifeState)
#define s_livingMountLifeStateSaved (s_cur->livingMountLifeStateSaved)
#define s_livingMountSolo (s_cur->mountSolo.livingMountSolo)
#define s_livingMountSoloTimer (s_cur->mountSolo.livingMountSoloTimer)
#define s_livingMountSwimming (s_cur->mountSwimming.livingMountSwimming)
#define s_livingMountSwimClip (s_cur->mountSwimming.livingMountSwimClip)
#define s_livingMountSwimSwitch (s_cur->mountSwimming.livingMountSwimSwitch)
#define s_livingMountSwimEnter (s_cur->mountSwimming.livingMountSwimEnter)
#define s_livingMountSplashPending (s_cur->mountSwimming.livingMountSplashPending)
#define s_livingMountSoloCooldown (s_cur->mountSolo.livingMountSoloCooldown)
#define s_livingMountSoloHold (s_cur->mountSolo.livingMountSoloHold)
#define s_livingMountSoloRate (s_cur->mountSolo.livingMountSoloRate)
#define s_livingMountSoloFrequency (s_cur->mountSolo.livingMountSoloFrequency)
#define s_livingMountSoloLength (s_cur->mountSolo.livingMountSoloLength)
#define s_livingMountSoloStruck (s_cur->mountSolo.livingMountSoloStruck)
#define s_livingMountKickKeyDown (s_cur->mountSolo.livingMountKickKeyDown)
#define s_livingMountAirSeconds (s_cur->livingMountAirSeconds)
#define s_livingMountLandTimer (s_cur->mountJump.livingMountLandTimer)
#define s_livingMountSlotEmptySeconds (s_cur->mountAnimation.livingMountSlotEmptySeconds)
#define s_livingMountSinceOverlay (s_cur->mountSolo.livingMountSinceOverlay)
#define s_livingMountLastOverlay (s_cur->mountSolo.livingMountLastOverlay)
#define s_livingMountActionWasLocked (s_cur->mountSolo.livingMountActionWasLocked)
#define s_livingMountCarryPending (s_cur->mountAnimation.livingMountCarryPending)
#define s_livingMountCarryPhase (s_cur->mountAnimation.livingMountCarryPhase)
#define s_livingMountCarryClock (s_cur->mountAnimation.livingMountCarryClock)
#define s_livingMountJumpKeyDown (s_cur->mountJump.livingMountJumpKeyDown)
#define s_livingMountJumping (s_cur->mountJump.livingMountJumping)
#define s_livingMountSawAirborne (s_cur->mountJump.livingMountSawAirborne)
#define s_livingMountPairedAir (s_cur->mountJump.livingMountPairedAir)
#define s_livingMountCellSeen (s_cur->mountSeat.livingMountCellSeen)
#define s_livingMountRehomeCooldown (s_cur->mountSeat.livingMountRehomeCooldown)
#define s_livingMountSoundAirborne (s_cur->livingMountSoundAirborne)
#define s_livingMountJumpTime (s_cur->mountJump.livingMountJumpTime)
#define s_livingMountGait (s_cur->mountGaitInput.livingMountGait)
#define s_livingMountBoostDown (s_cur->mountGaitInput.livingMountBoostDown)
#define s_livingMountBackDown (s_cur->mountGaitInput.livingMountBackDown)
#define s_livingMountBoostHeld (s_cur->mountGaitInput.livingMountBoostHeld)
#define s_livingMountBackHeld (s_cur->mountGaitInput.livingMountBackHeld)
#define s_livingMountStamina (s_cur->livingMountStamina)
#define s_driving (s_cur->driving)
#define s_dynamics (s_cur->dynamics)
#define s_engStartTimer (s_cur->engineDemand.startTimer)
#define s_engineOn (s_cur->engineDemand.running)
#define s_fAddPitchF (s_cur->chassisAttitude.fAddPitchF)
#define s_fAddPitchR (s_cur->chassisAttitude.fAddPitchR)
#define s_fAddRollL (s_cur->chassisAttitude.fAddRollL)
#define s_fAddRollR (s_cur->chassisAttitude.fAddRollR)
#define s_fAlpha (s_cur->planarMotion.fAlpha)
#define s_fBodyZ (s_cur->fBodyZ)
#define s_fBodyZVel (s_cur->fBodyZVel)
#define s_fCollEnergyKJ (s_cur->fCollEnergyKJ)
#define s_fCollTimer (s_cur->fCollTimer)
#define s_fCollTumble (s_cur->fCollTumble)
#define s_fCollVel (s_cur->fCollVel)
#define s_fFired (s_cur->chassisAttitude.fFired)
#define s_fFiringAngle (s_cur->chassisAttitude.fFiringAngle)
#define s_fFrontGnd (s_cur->fFrontGnd)
#define s_fFrontGrace (s_cur->fFrontGrace)
#define s_fLastX (s_cur->fLastX)
#define s_fLastY (s_cur->fLastY)
#define s_fLastZ (s_cur->fLastZ)
#define s_fPhHit (s_cur->contacts.fPhHit)
#define s_fPitchApply (s_cur->chassisAttitude.fPitchApply)
#define s_fPitchSLERP (s_cur->fPitchSLERP)
#define s_fPitchVel (s_cur->chassisAttitude.fPitchVel)
#define s_fRearGnd (s_cur->fRearGnd)
#define s_fRearGrace (s_cur->fRearGrace)
#define s_fRollApply (s_cur->chassisAttitude.fRollApply)
#define s_fRollSLERP (s_cur->fRollSLERP)
#define s_fRollVel (s_cur->chassisAttitude.fRollVel)
#define s_fSpeedAlpha (s_cur->planarMotion.fSpeedAlpha)
#define s_fSteerDeg (s_cur->steering.fSteerDeg)
#define s_fStuckFrames (s_cur->fStuckFrames)
#define s_fVertAcc (s_cur->bodyHeave.fVertAcc)
#define s_fVertTimer (s_cur->chassisAttitude.fVertTimer)
#define s_fVertVel (s_cur->chassisAttitude.fVertVel)
#define s_fVertVel2 (s_cur->bodyHeave.fVertVel2)
#define s_fWallNear (s_cur->wallResponse.fWallNear)
#define s_fZBias (s_cur->fZBias)
#define s_fZeroed (s_cur->fZeroed)
#define s_fuelWarned (s_cur->fuelWarned)
#define s_glassAssert (s_cur->glassAssert)
#define s_gndAvgPrev (s_cur->gndAvgPrev)
#define s_gndGrace (s_cur->gndGrace)
#define s_gndVz (s_cur->gndVz)
#define s_handbrake (s_cur->handbrake)
#define s_heading (s_cur->heading)
#define s_hkBaseRest (s_cur->chassisPresentation.hkBaseRest)
#define s_hkBaseRestValid (s_cur->chassisPresentation.hkBaseRestValid)
#define s_hkDYawAccum (s_cur->hkDYawAccum)
#define s_hkDrainAccum (s_cur->hkDrainAccum)
#define s_hkDrainLatAccum (s_cur->hkDrainLatAccum)
#define s_hkDrainYawAccum (s_cur->hkDrainYawAccum)
#define s_hkDuSmooth (s_cur->hkDuSmooth)
#define s_hkBumpDepthPrev (s_cur->hkBumpDepthPrev)
#define s_hkBumpDepthValid (s_cur->hkBumpDepthValid)
#define s_hkBumpFrame (s_cur->hkBumpFrame)
#define s_hkBumpRate (s_cur->hkBumpRate)
#define s_hkDvAccum (s_cur->hkDvAccum)
#define s_hkDvLatAccum (s_cur->hkDvLatAccum)
#define s_hkFrame (s_cur->hkFrame)
#define s_hkFrameDt (s_cur->hkFrameDt)
#define s_hkFreeFrames (s_cur->hkFreeFrames)
#define s_hkImpulsedThisFrame (s_cur->hkImpulsedThisFrame)
#define s_hkLastContactAge (s_cur->hkLastContactAge)
#define s_hkLastTouchAge (s_cur->hkLastTouchAge)
#define s_hkLeanTrim (s_cur->chassisPresentation.hkLeanTrim)
#define s_hkLenPark (s_cur->chassisPresentation.hkLenPark)
#define s_hkLenRest (s_cur->hkLenRest)
#define s_hkLive (s_cur->hkLive)
#define s_hkMassGrace (s_cur->hkMassGrace)
#define s_hkMountAlignValid (s_cur->chassisPresentation.hkMountAlignValid)
#define s_hkMountChassisZ (s_cur->chassisPresentation.hkMountChassisZ)
#define s_hkMountCompression (s_cur->chassisPresentation.hkMountCompression)
#define s_hkMountRightPending (s_cur->hkMountRightPending)
#define s_hkMountRightWait (s_cur->hkMountRightWait)
#define s_hkMountStableTime (s_cur->chassisPresentation.hkMountStableTime)
#define s_hkMountTime (s_cur->chassisPresentation.hkMountTime)
#define s_hkMountVisualActive (s_cur->chassisPresentation.hkMountVisualActive)
#define s_hkMountVisualTime (s_cur->chassisPresentation.hkMountVisualTime)
#define s_hkMountWheelZ (s_cur->chassisPresentation.hkMountWheelZ)
#define s_hkNoise (s_cur->chassisPresentation.hkNoise)
#define s_hkWheelBaselinePending (s_cur->chassisPresentation.hkWheelBaselinePending)
#define s_hkPinnedCooldown (s_cur->hkPinnedCooldown)
#define s_hkPinnedFloor (s_cur->hkPinnedFloor)
#define s_hkPinnedTime (s_cur->hkPinnedTime)
#define s_hkPoseHandoff (s_cur->hkPoseHandoff)
#define s_hkPosePending (s_cur->hkPosePending)
#define s_hkPresPrevVz (s_cur->chassisPresentation.hkPresPrevVz)
#define s_hkPrevCmdValid (s_cur->hkPrevCmdValid)
#define s_hkPrevCmdWX (s_cur->hkPrevCmdWX)
#define s_hkPrevCmdWY (s_cur->hkPrevCmdWY)
#define s_hkPrevCmdYaw (s_cur->hkPrevCmdYaw)
#define s_hkPrevVzRaw (s_cur->hkPrevVzRaw)
#define s_hkPrevVzValid (s_cur->hkPrevVzValid)
#define s_hkFollowID (s_cur->hkFollowID)
#define s_hkFollowLive (s_cur->hkFollowLive)
#define s_hkFollowCd (s_cur->hkFollowCd)
#define s_hkFollowPrev (s_cur->hkFollowPrev)
#define s_hkFollowBodyStart (s_cur->hkFollowBodyStart)
#define s_hkFollowFramePrev (s_cur->hkFollowFramePrev)
#define s_hkFollowPrevYaw (s_cur->hkFollowPrevYaw)
#define s_hkFollowSync (s_cur->hkFollowSync)
#define s_hkFollowPrevValid (s_cur->hkFollowPrevValid)
#define s_hkProxyID (s_cur->hkProxyID)
#define s_hkContactSlot (s_cur->hkContactSlot)
#define s_hkRef (s_cur->hkRef)
#define s_hkRespawnCd (s_cur->hkRespawnCd)
#define s_hkRollover (s_cur->hkRollover)
#define s_hkRoot (s_cur->hkRoot)
#define s_hkSunkTime (s_cur->hkSunkTime)
#define s_hkSuspN (s_cur->hkSuspN)
#define s_hkTelem (s_cur->hkTelem)
#define s_hkWheelParkValid (s_cur->chassisPresentation.hkWheelParkValid)
#define s_hkWorldObj (s_cur->hkWorldObj)
#define s_hopperBounce (s_cur->hopper.bounce)
#define s_hopperLaunchMS (s_cur->controllerSupport.launchMS)
#define s_hopperContact (s_cur->hopper.contact)
#define s_hoverMotion (s_cur->hoverMotion)
#define s_iStuck (s_cur->bodyHeave.iStuck)
#define s_impactBailoutPending (s_cur->impactBailoutPending)
#define s_jumpGrace (s_cur->controllerSupport.jumpGrace)
#define s_landCandidateImpact (s_cur->landing.landCandidateImpact)
#define s_landCaptureHk (s_cur->landing.landCaptureHk)
#define s_landCaptureTime (s_cur->landing.landCaptureTime)
#define s_landImpact (s_cur->landing.landImpact)
#define s_landReboundHk (s_cur->landing.landReboundHk)
#define s_landReboundPending (s_cur->landing.landReboundPending)
#define s_landReboundTime (s_cur->landing.landReboundTime)
#define s_landResponse (s_cur->landing.landResponse)
#define s_landingGate (s_cur->landing.landingGate)
#define s_lastTireFx (s_cur->planarMotion.lastTireFx)
#define s_lastTireFy (s_cur->planarMotion.lastTireFy)
#define s_leanPrevHeading (s_cur->leanPrevHeading)
#define s_leanPrevSpeed (s_cur->leanPrevSpeed)
#define s_headlightPoints (s_cur->headlights.headlightPoints)
#define s_headlightAutoTimer (s_cur->headlights.headlightAutoTimer)
#define s_headlightManualOverride (s_cur->headlights.headlightManualOverride)
#define s_lightsOn (s_cur->headlights.lightsOn)
#define s_misfireCut (s_cur->engineDemand.misfireCut)
#define s_misfireTimer (s_cur->engineDemand.misfireTimer)
#define s_motorcycleControl (s_cur->steering.motorcycleControl)
#define s_motorcycleIntent (s_cur->steering.motorcycleIntent)
#define s_mountActed (s_cur->transition.acted)
#define s_mountDoorMask (s_cur->transition.doorMask)
#define s_mountTimer (s_cur->transition.timer)
#define s_mountVehID (s_cur->transition.vehicleID)
#define s_moveWX (s_cur->moveWX)
#define s_moveWY (s_cur->moveWY)
#define s_pendingStopRefID (s_cur->pendingStopRefID)
#define s_planePitchPrev (s_cur->contacts.planePitchPrev)
#define s_planeRollPrev (s_cur->contacts.planeRollPrev)
#define s_prevPos (s_cur->prevPos)
#define s_prevTrueVel (s_cur->prevTrueVel)
#define s_prevVehZ (s_cur->prevVehZ)
#define s_pushUX (s_cur->controllerSupport.pushUX)
#define s_pushUY (s_cur->controllerSupport.pushUY)
#define s_railBlend (s_cur->chassisPresentation.railBlend)
#define s_railDistance (s_cur->chassisPresentation.railDistance)
#define s_railWasActive (s_cur->contacts.railWasActive)
#define s_realityFrames (s_cur->realityFrames)
#define s_rearWheelAng (s_cur->wheelPose.rearWheelAng)
#define s_recoveryCooldown (s_cur->recoveryCooldown)
#define s_recoveryCooldownNotice (s_cur->recoveryCooldownNotice)
#define s_roadFollowHk (s_cur->controllerSupport.roadFollowHk)
#define s_rollWash (s_cur->chassisAttitude.rollWash)
#define s_rollWashInit (s_cur->chassisAttitude.rollWashInit)
#define s_rollover (s_cur->rolloverPose.rollover)
#define s_rolloverPitch (s_cur->rolloverPose.rolloverPitch)
#define s_rolloverPitchVel (s_cur->rolloverPose.rolloverPitchVel)
#define s_rolloverRecovering (s_cur->rolloverPose.rolloverRecovering)
#define s_rolloverRecoveryArmed (s_cur->rolloverPose.rolloverRecoveryArmed)
#define s_rolloverRecoveryDraw (s_cur->rolloverPose.rolloverRecoveryDraw)
#define s_rolloverRoll (s_cur->rolloverPose.rolloverRoll)
#define s_rolloverTarget (s_cur->rolloverPose.rolloverTarget)
#define s_rolloverTimer (s_cur->rolloverPose.rolloverTimer)
#define s_rolloverVel (s_cur->rolloverPose.rolloverVel)
#define s_wheelAirTelem (s_cur->wheelAirTelem)
#define s_rolloverWheel (s_cur->rolloverPose.rolloverWheel)
#define s_skidCredit (s_cur->skidCredit)
#define s_skidNextTrack (s_cur->skidNextTrack)
#define s_skidTracks (s_cur->skidTracks)
#define s_skidVariantRun (s_cur->skidVariantRun)
#define s_slowmoGroundT (s_cur->jumpSlowMotion.slowmoGroundT)
#define s_slowmoLinger (s_cur->jumpSlowMotion.slowmoLinger)
#define s_slowmoOn (s_cur->jumpSlowMotion.slowmoOn)
#define s_slowmoSpent (s_cur->jumpSlowMotion.slowmoSpent)
#define s_slowmoTime (s_cur->jumpSlowMotion.slowmoTime)
#define s_snag (s_cur->snag)
#define s_snagAssistCount (s_cur->snagAssistCount)
#define s_snagRampNear (s_cur->wallResponse.snagRampNear)
#define s_sprungNodOut (s_cur->chassisPresentation.sprungNodOut)
#define s_sprungSwayOut (s_cur->chassisPresentation.sprungSwayOut)
#define s_sprungVisZOut (s_cur->chassisPresentation.sprungVisZOut)
#define s_stability (s_cur->steering.stability)
#define s_steerBaseCap (s_cur->steering.steerBaseCap)
#define s_steerCapDeg (s_cur->steering.steerCapDeg)
#define s_steerVis (s_cur->wheelPose.steerVis)
#define s_tandemGndZ (s_cur->contacts.tandemGndZ)
#define s_tandemPhHit (s_cur->contacts.tandemPhHit)
#define s_terrainPitch (s_cur->terrainPitch)
#define s_terrainRoll (s_cur->terrainRoll)
#define s_tireDustScale (s_cur->wheelSurfacePresentation.tireDustScale)
#define s_tireDustWheel (s_cur->wheelSurfacePresentation.tireDustWheel)
#define s_tireFxPulse (s_cur->wheelSurfacePresentation.tireFxPulse)
#define s_tireSmoke (s_cur->wheelSurfacePresentation.tireSmoke)
#define s_tireSmokeScale (s_cur->wheelSurfacePresentation.tireSmokeScale)
#define s_tireSmokeWheel (s_cur->wheelSurfacePresentation.tireSmokeWheel)
#define s_tpPrev (s_cur->contacts.tpPrev)
#define s_trPrev (s_cur->contacts.trPrev)
#define s_tripCooldown (s_cur->rolloverPose.tripCooldown)
#define s_trueHorizMS (s_cur->trueHorizMS)
#define s_trueVzMS (s_cur->trueVzMS)
#define s_trueWX (s_cur->trueWX)
#define s_trueWY (s_cur->trueWY)
#define s_tumble (s_cur->rolloverPose.tumble)
#define s_tumbleDamage (s_cur->tumbleDamage)
#define s_tumbleGrounded (s_cur->rolloverPose.tumbleGrounded)
#define s_tumbleRest (s_cur->rolloverPose.tumbleRest)
#define s_vehRefID (s_cur->vehRefID)
#define s_visualGroundLift (s_cur->wheelClearance.visualGroundLift)
#define s_vz (s_cur->vz)
#define s_wallContact (s_cur->wallResponse.wallContact)
#define s_wallProbeDirection (s_cur->wallResponse.wallProbeDirection)
#define s_hoverGlide (s_cur->hoverGlide)
#define s_hoverAscend (s_cur->hoverAscend)
#define s_hoverVertCmd (s_cur->hoverVertCmd)
#define s_wheelAir (s_cur->wheelAir)
#define s_wheelAng (s_cur->wheelPose.wheelAng)
#define s_wheelProbeBody (s_cur->contacts.wheelProbeBody)
#define s_wheelProbeCount (s_cur->contacts.wheelProbeCount)
#define s_wheelProbeHit (s_cur->contacts.wheelProbeHit)
#define s_wheelProbeOwner (s_cur->contacts.wheelProbeOwner)
#define s_wheelProbeZ (s_cur->contacts.wheelProbeZ)
#define s_wheelTravel (s_cur->wheelTravel)
#define s_wheelspin (s_cur->wheelspin)
#define s_cfg (s_cur->cfg)
#define s_hkBody (s_cur->hkBody)
#define s_hkComX (s_cur->hkComX)
#define s_hkComY (s_cur->hkComY)
#define s_hkPresVel (s_cur->chassisPresentation.hkPresVel)
#define s_hkPresZ (s_cur->chassisPresentation.hkPresZ)
//dev diagnostic, per-frame suspension impulse sums
namespace Drivables {
	extern float s_dbgSuspImpZ, s_dbgSuspTx, s_dbgSuspTy;
}
#define s_hkWheelPark (s_cur->chassisPresentation.hkWheelPark)
#define s_mountPhase (s_cur->transition.phase)
#define s_steerAlignAngle (s_cur->steering.steerAlignAngle)
#define s_steerEnvelopeG (s_cur->steering.steerEnvelopeG)
#define s_tumbleBounceHk (s_cur->controllerSupport.tumbleBounceHk)
#define s_tyreDeflate (s_cur->tyreDeflate)
#define s_tyrePopped (s_cur->tyrePopped)
#define s_tyreLeak (s_cur->tyreLeak)
#define s_uncullFrames (s_cur->uncullFrames)
#define s_bicycleAudio (s_cur->bicycleAudio)
#define s_bicycleLean (s_cur->bicycleLean)
#define s_bicyclePitchTimer (s_cur->bicyclePitchTimer)
#define s_seatedRiderActive (s_cur->seatedRiderActive)
#define s_carAnim (s_cur->carAnim)
#define s_cycleAnim (s_cur->cycleAnim)
#define s_deckAnim (s_cur->deckAnim)
#define s_seatedRiderAxisCorrection (s_cur->seatedRiderAxisCorrection)
#define s_seatedRiderBaseLow (s_cur->seatedRiderBaseLow)
#define s_seatedRiderIdleActive (s_cur->seatedRiderIdleActive)
#define s_seatedRiderIdleEverActive (s_cur->seatedRiderIdleEverActive)
#define s_seatedRiderIdleFormID (s_cur->seatedRiderIdleFormID)
#define s_seatedRiderIdleRequests (s_cur->seatedRiderIdleRequests)
#define s_seatedRiderIdleRetry (s_cur->seatedRiderIdleRetry)
#define s_seatedRiderRotation (s_cur->seatedRiderRotation)
#define s_seatedRiderSavedWantsWeaponOut (s_cur->seatedRiderSavedWantsWeaponOut)
#define s_seatedRiderSavedWeaponOut (s_cur->seatedRiderSavedWeaponOut)
#define s_seatedRiderSceneRoot (s_cur->seatedRiderSceneRoot)
#define s_seatedRiderSeatLocal (s_cur->seatedRiderSeatLocal)
#define s_seatedRiderVisualActive (s_cur->seatedRiderVisualActive)
#define s_seatedRiderVisualMissingLogged (s_cur->seatedRiderVisualMissingLogged)
#define s_seatedRiderRootRef (s_cur->seatedRiderRootRef)
#define s_seatedRiderRootRefRotation (s_cur->seatedRiderRootRefRotation)
#define s_seatedRiderRootRefValid (s_cur->seatedRiderRootRefValid)
#define s_seatedRiderVisualPivot (s_cur->seatedRiderVisualPivot)
#define s_seatedRiderWeaponStateSaved (s_cur->seatedRiderWeaponStateSaved)
#define s_seatedRiderWorld (s_cur->seatedRiderWorld)
#define s_seatedRiderWorldValid (s_cur->seatedRiderWorldValid)
#define s_seatedRiderVehicleFrame (s_cur->seatedRiderVehicleFrame)
#define s_seatedRiderVehicleFrameMissingLogged (s_cur->seatedRiderVehicleFrameMissingLogged)
#define s_seatedRiderVehicleSceneRoot (s_cur->seatedRiderVehicleSceneRoot)
#define s_riderBalance (s_cur->riderBalance)

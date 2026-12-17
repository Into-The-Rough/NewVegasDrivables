#pragma once
#include "IdleQueue.h"
#include "DriverTransitionApi.h"
#include "SceneApi.h"
#include "RiderPositionApi.h"
#include "DriverSeatApi.h"

#include "drivables/BicycleHandGrip.h"
#include "dynamics/PaddleReverse.h"
#include "dynamics/BicycleLife.h"
#include "dynamics/CarveLean.h"
#include "dynamics/DeckFootPlant.h"

//rider animation module surface, include after the engine headers and CoreState.h

namespace CycleAnim { struct Rider; }
namespace DeckAnim { struct Rider; }

namespace Drivables
{
	struct BicycleRiderNodes {
		NiAVObject* spine;
		NiAVObject* spine1;
		NiAVObject* spine2;
		NiAVObject* clavicleL;
		NiAVObject* clavicleR;
		NiAVObject* upperArmL;
		NiAVObject* upperArmR;
		NiAVObject* forearmL;
		NiAVObject* forearmR;
		NiAVObject* handL;
		NiAVObject* handR;
		NiAVObject* neck;
		NiAVObject* head;
		NiAVObject* foreTwistL;
		NiAVObject* foreTwistR;
		NiAVObject* upArmTwistL;
		NiAVObject* upArmTwistR;
	};
	struct BicycleLegNodes {
		NiAVObject* pelvis;
		NiAVObject* thighL;
		NiAVObject* thighR;
		NiAVObject* calfL;
		NiAVObject* calfR;
		NiAVObject* footL;
		NiAVObject* footR;
		NiAVObject* toeL;
		NiAVObject* toeR;
	};
	constexpr UInt32 kRiderUpperNodes = sizeof(BicycleRiderNodes) / sizeof(NiAVObject*);
	constexpr UInt32 kRiderLedgerBones = kRiderUpperNodes + sizeof(BicycleLegNodes) / sizeof(NiAVObject*);
	static_assert(kRiderLedgerBones <= 32, "ledger masks are 32 bits");
	//the pose each procedural bone write started from, ids index the rider and leg node tables
	struct RiderBoneLedger {
		NiMatrix33 base[kRiderLedgerBones];
		NiMatrix33 written[kRiderLedgerBones];
		float foreign[kRiderLedgerBones] = {};
		UInt32 claimed = 0;
		UInt32 committed = 0;
		UInt32 previous = 0;
		UInt32 restored = 0;
		UInt32 frame = 0;
	};
	struct DriverTraceNode
	{
		NiAVObject* object = nullptr;
		NiVector3 local = {};
		NiVector3 world = {};
		UInt32 flags = 0;
	};
	struct SeatedRiderTrace
	{
		DriverTraceNode root;
		DriverTraceNode pivot;
		DriverTraceNode nonAccum;
		DriverTraceNode pelvis;
		DriverTraceNode spine;
		NiVector3 targetWorld = {};
		NiVector3 rootReference = {};
		UInt32 idleFormID = 0;
		UInt32 carFormID = 0;
		UInt32 sequenceState = 0xFFFFFFFF;
		UInt32 movementState = 0xFFFFFFFF;
		float sequenceTime = -1;
		float movementTime = -1;
		float transitionTime = 0;
		float transitionStageTime = 0;
		UInt8 carState = 0;
		UInt8 transition = 0;
		UInt8 transitionStage = 0;
		float alignmentWeight = 0;
		bool exitBlendActive = false;
		bool targetValid = false;
		bool visualActive = false;
		bool idleActive = false;
		bool rootReferenceValid = false;
	};
	constexpr UInt32 kMotorcycleArmBones = 4;

	//one procedural rider per seat, the player and an npc bicycle rider run the same one
	struct BicycleRider
	{
		bool motorcycle = false;
		NiAVObject* motorcycleNonAccum = nullptr;
		UInt32 poseDiagFrame = 0;
		IdleQueue::Request handlebarIdle, bodyIdle;

		UInt32 idleFormID = 0;
		UInt32 idleRequests = 0;
		float idleRetry = 0;
		bool idleActive = false;
		bool idleEverActive = false;
		bool idleSuspended = false;
		bool idleBlocked = false;
		UInt32 bodyIdleFormID = 0;
		UInt32 bodyIdleRequests = 0;
		float bodyIdleRetry = 0;
		bool bodyIdleActive = false;
		bool bodyIdleEverActive = false;
		bool useBodyArms = false;
		NiVector3 world = {};
		NiMatrix33 rotation = { 1,0,0, 0,1,0, 0,0,1 };
		NiMatrix33 axisCorrection = { 1,0,0, 0,1,0, 0,0,1 };
		bool worldValid = false;
		NiNode* vehicleSceneRoot = nullptr;
		NiAVObject* vehicleFrame = nullptr;
		bool vehicleFrameLive = false;
		bool vehicleFrameMissingLogged = false;
		UInt32 vehicleRefID = 0;
		UInt32 vehicleEpoch = 0;
		float pitch = 0;
		float roll = 0;
		NiNode* sceneRoot = nullptr;
		NiNode* visualPivot = nullptr;
		bool visualActive = false;
		bool visualMissingLogged = false;
		UInt32 pivotEpoch = 0;
		BicycleRiderNodes nodes = {};
		NiNode* nodesRoot = nullptr;
		bool nodesResolved = false;
		UInt32 nodesEpoch = 0;
		NiAVObject* gripL = nullptr;
		NiAVObject* gripR = nullptr;
		bool gripNodesResolved = false;
		bool gripPoseLogged = false;
		UInt32 shoulderProbePass = 0;
		BicycleHandGrip handGrip;
		UInt32 gripArmCount = 0;
		float stuntPitch = 0;
		bool stuntSpineOwned = false;
		NiMatrix33 stuntSpineBase, stuntSpineWritten;
		NiMatrix33 gripBase[2*kMotorcycleArmBones], gripWritten[2*kMotorcycleArmBones];
		BicycleLegNodes legNodes = {};
		NiNode* legSceneRoot = nullptr;
		bool legNodesResolved = false;
		UInt32 legEpoch = 0;
		NiAVObject* pedalL = nullptr;
		NiAVObject* pedalR = nullptr;
		bool pedalPoseLogged = false;
		bool deckStance = false;
		float deckKickPhase = -1.0f;	//negative means idle
		float deckKickWeight = 0;
		float deckStanceWeight = 0;
		bool deckStanceLogged = false;
		bool deckKickGateLogged = false;
		float ollieTime = -1.0f;
		bool prevActionKey = false;
		float deckAirTuck = 0;
		NiMatrix33 flipHoldRot = {};
		bool flipHoldValid = false;
		float deckPrevSockZ = 0;
		bool deckPrevSockValid = false;
		float ambientPhase = 0;
		CarveLean::State carve;
		BicycleLife::State life;
		bool breathLogged = false;
		int dabSide = 0;		//-1 left foot down, 1 right, the inside of a slow lean
		float dabWeight = 0;
		//NiVector3 has an empty constructor, braces leave it unset, so these are built explicitly
		NiVector3 dabSlide = NiVector3(0, 0, 0);	//world offset the rider slides off the saddle to reach the ground
		NiVector3 dabApplied = NiVector3(0, 0, 0);	//the slide the pivot actually took this frame
		bool dabLogged = false;
		bool dabRefusedLogged = false;
		float dabLean = 0, dabHeld = 0, dabGroundLoss = 0; //the dab model's filtered lean, dwell clock and probe dropout clock
		float dabFloor = 0; //last floor a planted foot stood on, held through a probe dropout
		bool dabFloorValid = false;
		bool kickActive = false;
		//last frame's dab inputs, the diagnostics name whatever lets the planted leg go in one frame
		NiVector3 dabDiagPlant = NiVector3(0, 0, 0);
		float dabDiagFloor = 0, dabDiagWeight = 0;
		int dabDiagSide = 0;
		bool dabDiagGrounded = false, dabDiagValid = false;
		float kickWeight = 0; //0..1, the kicking leg blends from the pose it found to the solved stroke and back
		float paddleWeight = 0;
		bool paddleLogged = false;
		PaddleReverse::Foot paddleFoot[2];
		NiVector3 dabPeg[2] = {NiVector3(0, 0, 0), NiVector3(0, 0, 0)}; //authored feet in the rider frame, left then right
		NiNode* dabPegRoot = nullptr;
		float dabLegOut = 0; //0..1, the planted foot thrown out and skimming at speed
		NiVector3 dabToe[2] = {NiVector3(0, 0, 0), NiVector3(0, 0, 0)}; //authored ankle to toe directions in the rider frame
		NiVector3 dabSole[2] = {NiVector3(0, 0, 0), NiVector3(0, 0, 0)}; //authored sole-down directions in the rider frame
		RiderBoneLedger ledger;
		//the rider's own pack machines, null answers through the player wrappers
		const CycleAnim::Rider* cyclePack = nullptr;
		const DeckAnim::Rider* deckPack = nullptr;
	};

	BicycleRider& PlayerRider();
	//npc riders, one per ai bank, active while the bank seats a bicycle-class ride
	BicycleRider& AiRider(UInt32 bank);
	bool AiRiderActive(UInt32 bank);
	void SetAiRiderActive(UInt32 bank, bool active);
	//the player's full post-animation chain on an npc rider, call under the bank's scope
	void ApplyAiRiderVisual(UInt32 bank, Actor* driver);
#define s_bicycleUseBodyArms (PlayerRider().useBodyArms)
#define s_bicycleRiderWorld (PlayerRider().world)
#define s_bicycleRiderWorldValid (PlayerRider().worldValid)
#define s_bicycleVehicleFrameLive (PlayerRider().vehicleFrameLive)
#define s_bicycleRiderVisualPivot (PlayerRider().visualPivot)
#define s_bicycleRiderVisualActive (PlayerRider().visualActive)
#define s_bicycleRiderPitch (PlayerRider().pitch)
#define s_bicycleRiderRoll (PlayerRider().roll)
	extern bool s_bicycleWeaponHolsterIssued;
	extern RootMotionFn s_originalRootMotion;
	extern CallDetour s_rootMotionDetour;
	extern RootMotionFn s_originalPlayerRootMotionRotated;
	extern RootMotionFn s_originalPlayerRootMotionZeroZ;
	extern CallDetour s_playerRootMotionRotatedDetour;
	extern CallDetour s_playerRootMotionZeroZDetour;
	namespace MountedMovement { void InitHooks(); }
	namespace MountedPhysics { void InitHooks(); }
	namespace MotorcycleFootIK {
		void InitHooks();
		void PublishAiRiders();
	}

	bool NeutralizeBicycleRiderVisual(BicycleRider& r, Actor* actor);
	bool ApplyBicycleRiderVisual(BicycleRider& r, Actor* actor);
	bool ApplyBicycleGripPose(BicycleRider& r, Actor* actor);
	bool ApplyBicyclePedalPose(BicycleRider& r, Actor* actor);
	void ApplyRiderAmbientMotion(BicycleRider& r, Actor* actor);
	void NotifyDeckJump(BicycleRider& r);
	void StartBicycleRider(BicycleRider& r, Actor* actor, TESObjectREFR* veh);
	void MaintainBicycleBodyIdle(BicycleRider& r, Actor* actor, float dt);
	void StopBicycleRider(BicycleRider& r, Actor* actor, bool stopIdles = true);
	void SyncBicycleRiderNode(BicycleRider& r, Actor* actor, TESObjectREFR* veh);

	//the player's own rider
	bool NeutralizeBicycleRiderVisual(PlayerCharacter* pc);
	void BeginRiderPoseFrame();
	UInt32 RiderPoseFrame();
	NiAVObject* RiderLedgerNode(const BicycleRider& r, UInt32 id);
	void BeginRiderBonePass(BicycleRider& r);
	void ClaimRiderBone(BicycleRider& r, NiAVObject* node);
	void CommitRiderBone(BicycleRider& r, NiAVObject* node);
	void ReleaseRiderBones(BicycleRider& r);
	bool ApplyBicycleRiderVisual(PlayerCharacter* pc);
	bool ApplySeatedRiderVisual(Actor* pc);
	void ApplySeatedRiderExitBlend(Actor* pc);
	void CaptureSeatedRiderTrace(Actor* pc, SeatedRiderTrace& out);
	bool ApplyBicycleGripPose(PlayerCharacter* pc);
	bool ApplyBicyclePedalPose(PlayerCharacter* pc);
	//0..1, the player's planted foot scaled by the profile's pivot share
	float MotorcycleDabWeight();
	//the camera side skipped the dab this frame, logged when a leg was planted
	void NoteMotorcycleDabSkipped(const char* reason);
	//0..1, the player's leg out at speed, the steering envelope's grip bonus reads it
	float MotorcycleLegOutWeight();
	void ApplyRiderAmbientMotion(PlayerCharacter* pc);
	bool ApplyDriverFootrestPose(Actor* driver);
	void CullBicycleViewModel(PlayerCharacter* pc);
	void SetBicycleFirstPersonVisible(PlayerCharacter* pc, bool visible);
	void SetSeatedRiderVisible(PlayerCharacter* pc);
	bool SeatedRiderPoseReady();
	bool SeatedRiderVisualReady();
	void StartBicycleLoops();
	void HolsterBicycleWeapon(PlayerCharacter* pc, bool initial);
	void SetSeatedRiderIdleForm(Actor* actor, UInt32 formID);
	int SteerIdleSide(UInt32 vehicleRefID);
	void NotifySeatedRiderGear();
	void NotifySeatedRiderRadio();
	void NotifySeatedRiderHorn();
	void ClearAiRootMotionDrivers();
	void SetLivingMountRootMotionRef(unsigned slot, UInt32 refID);
	void NotifyDeckJump();
	void StartSeatedRider(Actor* pc, TESObjectREFR* veh, bool animateMount = true);
	void MaintainSeatedRider(Actor* pc, float dt);
	void RestoreDriverSway();
	void StopSeatedRider(Actor* pc, bool restoreWeapon = true);
	//the seat's scene-graph hold on a body that must not receive animation, a dying one
	void StopSeatedRiderBody(Actor* body);
	void StartBicycleRider(PlayerCharacter* pc, TESObjectREFR* veh);
	void MaintainBicycleBodyIdle(PlayerCharacter* pc, float dt);
	void MaintainBicycleRider(PlayerCharacter* pc, float dt);
	void SuspendBicycleRiderIdle(PlayerCharacter* pc);
	void ResumeBicycleRiderIdle();
	void StopBicycleRider(PlayerCharacter* pc);
	void SyncBicycleRiderNode(PlayerCharacter* pc, TESObjectREFR* veh);
	void SyncSeatedRiderNode(TESObjectREFR* veh);
	UInt32 PlayerRideLoop();
	bool __fastcall RootMotionHook(UInt8* animData, void*, NiVector3* delta,
		Actor* actor, UInt32 rotate, UInt32 zeroZ);
	bool __fastcall PlayerRootMotionRotatedHook(UInt8* animData, void*,
		NiVector3* delta, Actor* actor, UInt32 rotate, UInt32 zeroZ);
	bool __fastcall PlayerRootMotionZeroZHook(UInt8* animData, void*,
		NiVector3* delta, Actor* actor, UInt32 rotate, UInt32 zeroZ);
	void UpdateBicycleAudio(float dt, float throttle, float brake);
	void UpdateBicycleLife(float dt, float throttle);
}

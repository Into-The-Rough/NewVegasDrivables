#include "nvse/GameAPI.h"
#include "drivables/PlayerPov.h"
#include "nvse/GameForms.h"
#include "nvse/GameData.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/HorseHitDirection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "camera/RiderFirstPerson.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include "drivables/CoreState.h"
#include "drivables/RideContinuation.h"
#include "drivables/IdleCleanup.h"
#include "drivables/IdleQueue.h"
#include "drivables/IdleHandover.h"
#include "drivables/DriveCamera.h"
#include "drivables/HorseAction.h"
#include "drivables/HorseGunPose.h"
#include "drivables/HorseHitLayer.h"
#include "drivables/HorseRearJump.h"
#include "drivables/HorseRearJumpAssets.h"
#include "drivables/HorseTravel.h"
#include "drivables/HorsePivotTrace.h"
#include "drivables/HorsePivotNative.h"
#include "drivables/HorseAppearance.h"
#include "drivables/HorseIdlePolicy.h"
#include "drivables/HorseCamp.h"
#include "drivables/HorseStandingGround.h"
#include "drivables/HorseCommandRuntime.h"
#include "drivables/HorseSocial.h"
#include "drivables/HorseCrap.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseExitLeanTrace.h"
#include "drivables/HorseBoarding.h"
#include "drivables/MountEntryAnchor.h"
#include "drivables/MountStandPolicy.h"
#include "drivables/Hints.h"
#include "drivables/SeatNodeEpoch.h"
#include "drivables/RiderOverlayNodes.h"
#include "drivables/HorseAnimClock.h"
#include "drivables/HorseMotion.h"
#include "HorseLife.h"
#include "HorseReactionAnimation.h"
#include "HorseReactions.h"
#include "HorseMovingCare.h"
#include "HorseDroppings.h"
#include "HorseVoice.h"
#include "drivables/HorseInertia.h"
#include "drivables/HorseHoofContact.h"
#include "drivables/HorseRiderTrace.h"
#include "drivables/HorseStaminaRuntime.h"
#include "drivables/HorseReins.h"
#include "drivables/HorseReinHold.h"
#include "drivables/HorseSaddleGun.h"
#include "drivables/MountAbility.h"
#include "drivables/HorseAnimTrace.h"
#include "HorseResumeTrace.h"
#include "drivables/HorseFalls.h"
#include "drivables/HorseSlope.h"
#include "drivables/HavokPhysics.h"
#include "drivables/HorseOwnership.h"
#include "drivables/LivingMount.h"
#include "drivables/Log.h"
#include "drivables/RiderAnim.h"
#include "drivables/VehicleCombat.h"
#include <Windows.h>
#include <atomic>
#include "drivables/OrphanHorses.h"
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables { bool HorsePettingActive(UInt32 refID); }

namespace HorseMount
{
	enum Clip : UInt8
	{
		kIdle,
		kWalk,
		kWalkBack,
		kTrot,
		kWalkLeft,
		kWalkRight,
		kTrotLeft,
		kTrotRight,
		kSprint,
		kSprintLeft,
		kSprintRight,
		kCanter,
		kCanterLeft,
		kCanterRight,
		kJumpForward,
		kSwordRightForward,
		kSwordRightBackward,
		kSwordLeftForward,
		kSwordLeftBackward,
		kMountLeft,
		kMountRight,
		kDismountLeft,
		kDismountRight,
		kGallop,
		kGallopLeft,
		kGallopRight,
		kPat,
		kSwimIdle,
		kSwimForward,
		kShoulderLeft,
		kShoulderRight,
		kRunningLeft,
		kRunningRight,
		kJogLeft,
		kJogRight,
		kWalkMountLeft,
		kWalkMountRight,
		kHopMountLeft,
		kHopMountRight,
		kQuickDismountLeft,
		kQuickDismountRight,
		kClipCount,
		kNoClip = 0xFF
	};

	struct Entry
	{
		const char* name;
		const char* file;
		bool loop;
	};

	enum Action : UInt8
	{
		kRear,
		kJumpCanter,
		kJumpGallop,
		kJumpSprint,
		kRearTurnLeft,
		kRearTurnRight,
		kPivotLeft,
		kPivotRight,
		kRearJumpReady,
		kRearJump,
		kActionCount
	};

	struct ActionEntry
	{
		const char* name;
		const char* riderFile;
		const char* horseFile;
		HorseAction::Spec spec;
		float riderFrequency;
		float launchTime;
	};

	enum DeathClip : UInt8
	{
		kDeath01,
		kDeath01Opp,
		kDeath02,
		kDeath02Opp,
		kDeathGallop,
		kDeathClipCount,
		kNoDeathClip = 0xFF
	};

	struct DeathEntry
	{
		const char* name;
		const char* riderFile;
		const char* horseFile;
		float seconds;
	};

	enum HitClip : UInt8
	{
		kHitFrontLeft,
		kHitFrontRight,
		kHitLeft,
		kHitRight,
		kHitBackLeft,
		kHitBackRight,
		kHitClipCount,
		kNoHitClip = 0xFF
	};

	struct HitEntry
	{
		const char* name;
		const char* riderFile;
		const char* horseFile;
		float seconds;
	};

	enum TetherClip : UInt8
	{
		kTetherHeadShake,
		kTetherLook,
		kTetherLookOpp,
		kTetherStep,
		kTetherEat,
		kTetherDrink,
		kTetherHop,
		kTetherSleep,
		kTetherClipCount
	};

	static const Entry kEntries[kClipCount] = {
		{"idle", "SpecialIdle_DrvHorse_Rider_Idle.kf", true},
		{"walk", "SpecialIdle_DrvHorse_Rider_Walk.kf", true},
		{"walk back", "SpecialIdle_DrvHorse_Rider_WalkBack.kf", true},
		{"trot", "SpecialIdle_DrvHorse_Rider_Trot.kf", true},
		{"walk left", "SpecialIdle_DrvHorse_Rider_WalkLeft.kf", true},
		{"walk right", "SpecialIdle_DrvHorse_Rider_WalkRight.kf", true},
		{"trot left", "SpecialIdle_DrvHorse_Rider_TrotLeft.kf", true},
		{"trot right", "SpecialIdle_DrvHorse_Rider_TrotRight.kf", true},
		{"sprint", "SpecialIdle_DrvHorse_Rider_Sprint.kf", true},
		{"sprint left", "SpecialIdle_DrvHorse_Rider_SprintLeft.kf", true},
		{"sprint right", "SpecialIdle_DrvHorse_Rider_SprintRight.kf", true},
		{"canter", "SpecialIdle_DrvHorse_Rider_Canter.kf", true},
		{"canter left", "SpecialIdle_DrvHorse_Rider_CanterLeft.kf", true},
		{"canter right", "SpecialIdle_DrvHorse_Rider_CanterRight.kf", true},
		{"jump", "SpecialIdle_DrvHorse_Rider_JumpForward.kf", false},
		{"sword right forward", "SpecialIdle_DrvHorse_Rider_SwordRightForward.kf", false},
		{"sword right backward", "SpecialIdle_DrvHorse_Rider_SwordRightBackward.kf", false},
		{"sword left forward", "SpecialIdle_DrvHorse_Rider_SwordLeftForward.kf", false},
		{"sword left backward", "SpecialIdle_DrvHorse_Rider_SwordLeftBackward.kf", false},
		//the pack's left side mount, root motion carried in the pelvis keys from the
		//ground beside the horse up to the seat, 50 frames
		{"mount left", "SpecialIdle_DrvHorse_Rider_MountLeft.kf", false},
		{"mount right", "SpecialIdle_DrvHorse_Rider_MountRight.kf", false},
		{"dismount left", "SpecialIdle_DrvHorse_Rider_DismountLeft.kf", false},
		{"dismount right", "SpecialIdle_DrvHorse_Rider_DismountRight.kf", false},
		{"gallop", "SpecialIdle_DrvHorse_Rider_Gallop.kf", true},
		{"gallop left", "SpecialIdle_DrvHorse_Rider_GallopLeft.kf", true},
		{"gallop right", "SpecialIdle_DrvHorse_Rider_GallopRight.kf", true},
		{"mounted pat", "SpecialIdle_DrvHorse_Rider_Pat.kf", false},
		{"swim idle", HorseRearJumpAssets::riderSwimIdleFile, true},
		{"swim forward", HorseRearJumpAssets::riderSwimForwardFile, true},
		{"shoulder mount left", "SpecialIdle_DrvHorse_Rider_ShoulderMountLeft.kf", false},
		{"shoulder mount right", "SpecialIdle_DrvHorse_Rider_ShoulderMountRight.kf", false},
		{"running mount left", "SpecialIdle_DrvHorse_Rider_RunningMountLeft.kf", false},
		{"running mount right", "SpecialIdle_DrvHorse_Rider_RunningMountRight.kf", false},
		{"jog dismount left", "SpecialIdle_DrvHorse_Rider_JogDismountLeft.kf", false},
		{"jog dismount right", "SpecialIdle_DrvHorse_Rider_JogDismountRight.kf", false},
		{"walking mount left", "SpecialIdle_DrvHorse_Rider_WalkMountLeft.kf", false},
		{"walking mount right", "SpecialIdle_DrvHorse_Rider_WalkMountRight.kf", false},
		{"saddle hop left", "SpecialIdle_DrvHorse_Rider_HopMountLeft.kf", false},
		{"saddle hop right", "SpecialIdle_DrvHorse_Rider_HopMountRight.kf", false},
		{"quick dismount left", "SpecialIdle_DrvHorse_Rider_QuickDismountLeft.kf", false},
		{"quick dismount right", "SpecialIdle_DrvHorse_Rider_QuickDismountRight.kf", false},
	};

	static bool IsBoardingClip(UInt8 clip)
	{
		return (clip >= kMountLeft && clip <= kDismountRight) || (clip >= kShoulderLeft && clip <= kQuickDismountRight);
	}

	static bool s_mountFromRight = false;
	constexpr float kMountSeconds = 1.666667f;
	//the seat idle is asked for this long before the climb runs out, so the engine
	//swaps idles while the climb still plays and the bare skeleton never shows
	constexpr float kMountHandover = 0.1f;
	constexpr float kDismountSeconds = 1.733333f;
	constexpr float kReloadSeatReleaseMax = 1.5f;
	constexpr float kPatSeconds = 3.0f;
	//the hap sword swings are 26 frames at 30 fps
	//paired jumps use matching complete takes at 30 fps; physics launch and
	//landing gates stay on their existing horse frames
	static const ActionEntry kActions[kActionCount] = {
		{"rear", "SpecialIdle_DrvHorse_Rider_Neigh.kf", "neigh.kf",
			{20, 1.733333f, 1.0f, false, false, true, false, 0, false}, 1.0f, 0},
		{"jump canter", "SpecialIdle_DrvHorse_Rider_JumpCanter.kf", "jump_canter.kf",
			{30, 2.5f, 1.0f, false, false, false, true, 1.15f, true},
			1.0f, 0.24f},
		{"jump gallop", "SpecialIdle_DrvHorse_Rider_JumpGallop.kf", "jump_gallop.kf",
			{30, 2.5f, 1.0f, false, false, false, true, 1.15f, true},
			1.0f, 0.18f},
		{"jump sprint", "SpecialIdle_DrvHorse_Rider_JumpSprint.kf", "jump_sprint.kf",
			{30, 2.4f, 1.0f, false, false, false, true, 0.95f, true},
			1.0f, 0.18f},
		//the rear turns spin through a half circle in 42 frames, the rider holds the
		//rear pose while the reducer sweeps the heading under the pair
		{"rear turn left", "SpecialIdle_DrvHorse_Rider_Neigh.kf", "turn_neigh_left.kf",
			{20, 1.4f, 1.0f, false, false, true, false, 0, false}, 1.733333f / 1.4f, 0},
		{"rear turn right", "SpecialIdle_DrvHorse_Rider_Neigh.kf", "turn_neigh_right.kf",
			{20, 1.4f, 1.0f, false, false, true, false, 0, false}, 1.733333f / 1.4f, 0},
		//the pivots loop while the steer is held, coast keeps the steer input so the
		//reducer turns the heading under them
		{"pivot left", "SpecialIdle_DrvHorse_Rider_TurnLeft.kf", "turn_left.kf",
			{10, 0, 1.0f, true, true, true, false, 0, true}, 1.0f, 0},
		{"pivot right", "SpecialIdle_DrvHorse_Rider_TurnRight.kf", "turn_right.kf",
			{10, 0, 1.0f, true, true, true, false, 0, true}, 1.0f, 0},
		{"rear jump ready", HorseRearJumpAssets::riderReadyFile, HorseRearJumpAssets::horseReadyFile,
			{20, HorseRearJumpAssets::readyDuration, 1.0f, false, false, true, false, 0, false}, 1.0f, 0},
		{"rear jump", HorseRearJumpAssets::riderJumpFile, HorseRearJumpAssets::horseJumpFile,
			{30, HorseRearJumpAssets::duration, 1.0f, false, false, false, true,
				HorseRearJumpAssets::minimumLanding, false},
			1.0f, HorseRearJumpAssets::launchTime}};
	static const Entry kTetherEntries[kTetherClipCount] = {
		{ "head shake", "head_shake.kf", false },
		{ "look", "look.kf", false },
		{ "look opposite", "look_opp.kf", false },
		{ "step", "step.kf", false },
		{ "eat", "eat.kf", false },
		{ "drink", "drink.kf", false },
		{ "hop", "idle_hop.kf", false },
		{ "sleep", "sleep.kf", false }
	};
	static const DeathEntry kDeathEntries[kDeathClipCount] = {
		{ "death 01", "SpecialIdle_DrvHorse_Rider_Death01.kf", "death01.kf", 1.9f },
		{ "death 01 opposite", "SpecialIdle_DrvHorse_Rider_Death01_Opp.kf", "death01_opp.kf", 1.9f },
		{ "death 02", "SpecialIdle_DrvHorse_Rider_Death02.kf", "death02.kf", 2.7f },
		{ "death 02 opposite", "SpecialIdle_DrvHorse_Rider_Death02_Opp.kf", "death02_opp.kf", 2.7f },
		{ "gallop death", "SpecialIdle_DrvHorse_Rider_Death_Gallop.kf", "death_gallop.kf", 2.4f }
	};
	static const HitEntry kHitEntries[kHitClipCount] = {
		{ "front left hit", "SpecialIdle_DrvHorse_Rider_HitFrontLeft.kf", "hit_front_left.kf", 1.733333f },
		{ "front right hit", "SpecialIdle_DrvHorse_Rider_HitFrontRight.kf", "hit_front_right.kf", 1.733333f },
		{ "left hit", "SpecialIdle_DrvHorse_Rider_HitLeft.kf", "hit_left.kf", 2.166667f },
		{ "right hit", "SpecialIdle_DrvHorse_Rider_HitRight.kf", "hit_right.kf", 2.166667f },
		{ "back left hit", "SpecialIdle_DrvHorse_Rider_HitBackLeft.kf", "hit_back_left.kf", 1.433333f },
		{ "back right hit", "SpecialIdle_DrvHorse_Rider_HitBackRight.kf", "hit_back_right.kf", 1.433333f }
	};
	struct SoloEntry
	{
		const char* name;
		const char* file;
		float seconds;
		float sweepDegrees;
	};
	//the turn clips had their root yaw stripped in the bake, the sweep puts it back
	static const SoloEntry kSoloEntries[kSoloClipCount] = {
		{"walk start", "walk_start.kf", 1.333333f, 0},
		{"walk end left", "walk_end_left.kf", 1.066667f, 0},
		{"walk end right", "walk_end_right.kf", 1.066667f, 0},
		{"walk left 135", "walk_left_135.kf", 1.066667f, -135.0f},
		{"walk right 135", "walk_right_135.kf", 1.066667f, 135.0f},
		{"walk left 180", "walk_left_180.kf", 2.133333f, -180.0f},
		{"walk right 180", "walk_right_180.kf", 2.133333f, 180.0f},
		{"trot left 135", "trot_left_135.kf", 0.8f, -135.0f},
		{"trot right 135", "trot_right_135.kf", 0.8f, 135.0f},
		{"canter left 135", "canter_left_135.kf", 0.666667f, -135.0f},
		{"canter right 135", "canter_right_135.kf", 0.666667f, 135.0f},
		{"front strike", "attack_front_legs.kf", 2.000000f, 0},
		{"back kick", "attack_back_leg.kf", 1.033333f, 0},
		{"double kick", "attack_back_legs.kf", 1.200000f, 0},
		{"right kick", "attack_back_leg_right.kf", 1.033333f, 0},
		{"swim idle", "swim_idle.kf", 1.0f, 0},
		{"swim forward", "swim_forward.kf", 1.0f, 0},
		{"swim back", "swim_back.kf", 1.0f, 0},
		{"swim left", "swim_left.kf", 1.0f, 0},
		{"swim right", "swim_right.kf", 1.0f, 0},
		{"splash", "fall_enter_water.kf", 1.833333f, 0},
		{"mount horn", nullptr, 0, 0},
		{"mount horn run", nullptr, 0, 0}};
	//clip lengths, the parked horse holds each idle this long before it is released
	static const float kTetherSeconds[kTetherClipCount] = {
		2.666667f, 3.333333f, 3.333333f, 5.166667f, 4.833333f, 3.8f, 2.2f, 11.366667f
	};
	static const char* kPackRoot =
		"characters\\_male\\idleanims\\drivables\\horse_pack\\";
	static const char* kHorseActionRoot = "Drivables\\HAP_Horse\\actions\\";
	static const char* kHorseLibraryRoot = "Drivables\\HAP_Horse\\library\\";
	//the swim loops live in the library folder, every other solo clip is an action
	static const char* SoloRoot(unsigned clip) { return clip >= kSoloSwimIdle ? kHorseLibraryRoot : kHorseActionRoot; }
	static const char* kHorseTetherRoot = "Drivables\\HAP_Horse\\tether\\";
	constexpr UInt32 kChairDynamicIdle = 0x00003BCB;

	static TESIdleForm* s_forms[kClipCount] = {};
	static std::atomic<bool> s_seatLoopsReady{false};
	static TESIdleForm* s_actionRiderForms[kActionCount] = {};
	static TESIdleForm* s_actionHorseForms[kActionCount] = {};
	static TESIdleForm* s_tetherForms[kTetherClipCount] = {};
	static TESIdleForm* s_soloForms[kSoloClipCount] = {};
	//profile horn clips by path, built on first use and never freed
	struct HornForm {
		char path[128];
		TESIdleForm* form;
	};
	constexpr UInt32 kHornFormCapacity = 8;
	static HornForm s_hornForms[kHornFormCapacity] = {};
	static UInt32 s_hornFormCount = 0;
	static TESIdleForm* s_deathRiderForms[kDeathClipCount] = {};
	static TESIdleForm* s_deathHorseForms[kDeathClipCount] = {};
	static TESIdleForm* s_hitRiderForms[kHitClipCount] = {};
	static TESIdleForm* s_hitHorseForms[kHitClipCount] = {};
	static bool s_soloBuildAttempted = false;
	static const char* s_lastActionName = "none";
	static bool s_soloBuildOk = false;
	static bool s_buildAttempted = false;
	static bool s_buildOk = false;
	static bool s_tetherBuildAttempted = false;
	static bool s_tetherBuildOk = false;
	static bool s_deathBuildAttempted = false;
	static bool s_deathBuildOk = false;
	static bool s_hitBuildAttempted = false;
	static bool s_hitBuildOk = false;
	constexpr UInt32 kDeathSlots = 16;
	static volatile LONG s_deathQueue[kDeathSlots] = {};
	static volatile LONG s_deathHolds[kDeathSlots] = {};
	constexpr UInt32 kHitSlots = 16;
	constexpr LONG kHitQueueClaimed = -1;
	struct HitRequest
	{
		volatile LONG refID = 0;
		volatile LONG sourceRefID = 0;
	};
	static HitRequest s_hitQueue[kHitSlots];
	//player only, read off the main thread by the root motion filter and the drive-by swings
	static volatile LONG s_activeSnapshot = 0;

	struct MountedPat
	{
		Drivables::HorseAffinity::Token affinityToken = 0;
		bool active = false;
		bool holstering = false;
		bool requested = false;
		bool seen = false;
		bool sounded = false;
		float elapsed = 0;
		float settled = 0;
		float progress = 0;
	};

	struct Rider
	{
		unsigned slot = 0;	//0 = player, 1 + bank index for ai
		bool player = false;
		bool fromRight = false;	//the side the climb and step off use
		char tag[24] = "horsemount";
		bool active = false;
		UInt32 riderRefID = 0;
		UInt32 horseRefID = 0;
		UInt8 desiredClip = kIdle;
		IdleQueue::Request gait;
		UInt8 currentClip = kNoClip;
		TESIdleForm* current = nullptr;
		UInt32 requests = 0;
		float retry = 0;
		float slotLog = 0;
		bool seenActive = false;
		bool weaponTransition = false;
		bool reloadHold = false;
		float reloadSeatTime = 0;
		BSAnimGroupSequence* reloadSeat = nullptr;
		float reloadRelease = 0;
		float swingHold = 0;
		UInt32 swingSerial = 0;
		bool swingReleasing = false, swingReleased = false, swingObserved = false;
		MountedPat pat;
		float mountHold = 0;	//seconds left of the mount clip climbing into the seat
		bool mountArmed = false;
		float mountArmSeconds = 0;
		bool mountClipRunning = false;	//the climb has been seen animating
		float mountStall = 0; //seconds the climb has been asked for without animating
		UInt8 mountClip = kNoClip;
		float dismountHold = 0;
		UInt8 dismountClip = kNoClip;
		bool poseEverActive = false;
		bool reinsInHand = false;
		bool suspended = false;
		bool animDataMissingLogged = false;
		bool sceneRootMissingLogged = false;
		NiNode* horseSceneRoot = nullptr;
		NiAVObject* saddle = nullptr;
		UInt32 saddleEpoch = 0;
		char mountNode[32] = {};
		bool saddleMissingLogged = false;
		NiNode* riderSceneRoot = nullptr;
		NiNode* visualPivot = nullptr;
		UInt32 pivotEpoch = 0;
		bool visualMissingLogged = false;
		bool visualActive = false;
		UInt32 visualTraceFrame = 0;
		UInt8 standLoggedClip = kNoClip;
		SInt32 lastPOV = -1;
		HorseAction::State action;
		UInt32 actionSerial = 0;
		HorsePivotTrace::State pivotTrace;
		bool rearKeyDown = false;
		bool rearKeySampled = false;
		HorseRearJump::State rearJump;
		UInt32 rearJumpGeneration = 0;
		bool rearJumpSafe = false;
		HorseAction::PairStart actionPair;
		bool actionStopping = false;
		const char* actionStopReason = nullptr;
		float actionStopElapsed = 0;
		float actionStopRetry = 0;
		UInt32 actionClearFrames = 0;
		UInt8 pendingAction = kActionCount;
		bool pendingGrounded = false;
		bool actionLaunched = false;
		bool jumpLaunchDue = false;
		float idleSeconds = 0;
		float pivotRate = 1.0f;
		bool saddleBiasKnown = false;
		bool foreignPivotLogged = false;
		bool lastTargetValid = false;
		NiVector3 lastTarget = {};
		NiMatrix33 lastTargetRotation = {};
		UInt32 driftFrames = 0;
		bool saddleFollow = false;
		float saddleBias = 0;
		bool saddleBindKnown = false;
		NiMatrix33 saddleBind = {};
		HorseSlope::State slope;
		float slopeRoll = 0;
		HorseSlope::Grounding ground;
		HorseSlope::Travel slopeTravel;
		UInt32 slopeRoot = 0;
		UInt32 slopeCell = 0;
		float brakePose = 0;
		bool slopeWritten = false;
		bool slopeAttempted = false;
		bool slopeUnavailable = false;
		unsigned slopeLogCount = 0;
		unsigned groundLogCount = 0;
		unsigned slopeLogReason = HorseSlope::kReleased;
		unsigned slopeLogGroup = ~0u;
		float slopeLogWait = 0;
		float slopeLogPitch = 0;
		float slopeLogHeight = 0;
		UInt32 anomalyFrames = 0;
		bool carryVerify = false;
		bool carryPending = false;
		bool deathActive = false;
		UInt8 deathClip = kNoDeathClip;
		float deathElapsed = 0;
		float deathRetry = 0;
		bool deathHorseSeen = false;
		bool deathRiderSeen = false;
		bool hitActive = false;
		UInt8 hitClip = kNoHitClip;
		float hitElapsed = 0;
		float hitRetry = 0;
		bool hitHorseSeen = false;
		bool hitRiderSeen = false;
		bool hitBody = false;
		bool reinsFittedVisible = false;
		unsigned reinMask = 0;
		float reinSag = 0;
		float reinDt = 0;
	};

	struct HorseDeath
	{
		UInt32 refID = 0;
		UInt8 clip = kNoDeathClip;
		float elapsed = 0;
		float retry = 0;
		bool seen = false;
	};

	struct HorseHit
	{
		UInt32 refID = 0;
		UInt8 clip = kNoHitClip;
		float elapsed = 0;
		float retry = 0;
		bool seen = false;
		bool body = false;
	};

	struct AutonomousHorse
	{
		UInt32 refID = 0;
		NiVector3 lastPosition = {};
		float lastYaw = 0;
		float stillSeconds = 0;
		float delay = 0;
		float elapsed = 0;
		float retry = 0;
		UInt32 cycle = 0;
		UInt8 clip = HorseIdlePolicy::kNoClip;
		UInt8 previousClip = HorseIdlePolicy::kNoClip;
		bool haveTransform = false;
		bool requested = false;
		bool seen = false;
	};

	static HorseDeath s_horseDeaths[kDeathSlots];
	static HorseHit s_horseHits[kHitSlots];
	constexpr UInt32 kAutonomousHorseSlots = 64;
	static AutonomousHorse s_autonomousHorses[kAutonomousHorseSlots];
	static bool s_autonomousFullLogged = false;
	static bool s_autonomousUpdating = false;

	static Rider s_player;
	static Drivables::MountEntryAnchor s_entryAnchor;
	static Rider s_ai[Drivables::kMaxAiSessions];

	static bool InitRiders()
	{
		s_player.player = true;
		for (unsigned i = 0; i < Drivables::kMaxAiSessions; ++i) {
			s_ai[i].slot = 1 + i;
			snprintf(s_ai[i].tag, sizeof(s_ai[i].tag), "horsemount[ai %u]", i);
		}
		return true;
	}
	static bool s_ridersInit = InitRiders();

	static bool EndRider(Rider& r, Actor* rider);

	static AnimData* StableActorAnimData(Actor* actor, const char** failure = nullptr)
	{
		auto fail = [&](const char* reason) -> AnimData* {
			if (failure) *failure = reason;
			return nullptr;
		};
		if (!actor) return fail("missing-actor");
		if (actor->IsDeleted()) return fail("deleted");
		if (actor->GetDisabled()) return fail("disabled");
		if (!actor->parentCell) return fail("no-cell");
		if (!actor->parentCell->IsAttached()) return fail("cell-not-attached");
		if (!actor->baseProcess) return fail("no-process");
		if (actor->baseProcess->processLevel != 0) return fail("process-not-high");
		NiNode* root = actor->GetRefNiNode();
		if (!root) return fail("no-3d");
		AnimData* data = actor->baseProcess->GetAnimData();
		if (!data) return fail("no-animation-data");
		if (data->actor != actor) return fail("animation-actor-mismatch");
		if (data->nSceneRoot != root) return fail("animation-root-mismatch");
		if (failure) *failure = "ready";
		return data;
	}

	static bool StableAiPair(Actor* rider, TESObjectREFR* horse)
	{
		if (!rider || !horse || !horse->IsActor()
			|| !rider->parentCell || !horse->parentCell)
			return false;
		//xnvse's GetInSameCellOrWorld lives in an unlinked unit and allows a
		//persistent-cell fallback. this scene gate requires live parent cells.
		TESObjectCELL* riderCell = rider->parentCell;
		TESObjectCELL* horseCell = horse->parentCell;
		if (riderCell != horseCell && (riderCell->IsInterior() || horseCell->IsInterior()
			|| !riderCell->worldSpace || riderCell->worldSpace != horseCell->worldSpace))
			return false;
		return StableActorAnimData(rider) && StableActorAnimData((Actor*)horse);
	}

	static AnimData* BodyAnimData(const Rider& r, Actor* rider)
	{
		if (!r.player) return StableActorAnimData(rider);
		if (!rider || !rider->baseProcess) return nullptr;
		AnimData* animData = rider->baseProcess->GetAnimData();
		if (!animData || (r.player
			&& animData == ((PlayerCharacter*)rider)->animData1stPerson)) return nullptr;
		return animData;
	}

	static AnimData* HorseAnimData(TESObjectREFR* horse)
	{
		if (!horse || !horse->IsActor()) return nullptr;
		Actor* actor = (Actor*)horse;
		return actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
	}

	static AnimData* AmbientHorseAnimData(TESObjectREFR* horse)
	{
		if (!horse || !horse->IsActor() || horse->IsDeleted()
			|| !horse->parentCell || !horse->parentCell->IsAttached()) return nullptr;
		Actor* actor = (Actor*)horse;
		//retained 3d and middle-high processing can outlive the attached cell.
		if (!actor->baseProcess || actor->baseProcess->processLevel != 0
			|| horse->GetDisabled() || !horse->GetRefNiNode()) return nullptr;
		AnimData* data = actor->baseProcess->GetAnimData();
		return data && data->actor == actor && data->nSceneRoot ? data : nullptr;
	}

	static bool IsOurs(TESIdleForm* form)
	{
		if (!form) return false;
		for (UInt32 i = 0; i < kClipCount; ++i)
			if (form == s_forms[i]) return true;
		for (UInt32 i = 0; i < kActionCount; ++i)
			if (form == s_actionRiderForms[i]) return true;
		for (UInt32 i = 0; i < kDeathClipCount; ++i)
			if (form == s_deathRiderForms[i]) return true;
		for (UInt32 i = 0; i < kHitClipCount; ++i)
			if (form == s_hitRiderForms[i]) return true;
		return false;
	}

	bool IsSeatLoop(TESIdleForm* form)
	{
		if (!form || !s_seatLoopsReady.load(std::memory_order_acquire)) return false;
		for (unsigned i = 0; i < kClipCount; ++i)
			if (kEntries[i].loop && form == s_forms[i]) return true;
		return false;
	}

	static bool IsHorseAction(TESIdleForm* form)
	{
		if (!form) return false;
		for (UInt32 i = 0; i < kActionCount; ++i)
			if (form == s_actionHorseForms[i]) return true;
		for (UInt32 i = 0; i < kDeathClipCount; ++i)
			if (form == s_deathHorseForms[i]) return true;
		for (UInt32 i = 0; i < kHitClipCount; ++i)
			if (form == s_hitHorseForms[i]) return true;
		for (UInt32 i = 0; i < kTetherClipCount; ++i)
			if (form == s_tetherForms[i]) return true;
		return false;
	}

	static bool IsJumpAction(unsigned id)
	{
		return id == kJumpCanter || id == kJumpGallop || id == kJumpSprint || id == kRearJump;
	}

	static bool IsRearAction(unsigned id)
	{
		return id == kRear || id == kRearTurnLeft || id == kRearTurnRight || id == kRearJumpReady;
	}

	static UInt8 RearActionForSide(float side)
	{
		UInt8 action = side < -0.5f ? kRearTurnLeft : side > 0.5f ? kRearTurnRight : kRear;
		return s_actionHorseForms[action] && s_actionRiderForms[action] ? action : kRear;
	}

	//the leap matches the gait, a gait without its own pair falls back to the canter leap
	static UInt8 JumpActionForGroup(UInt32 animationGroup)
	{
		UInt8 action = LivingMount::IsSprintGroup(animationGroup) ? kJumpSprint
			: LivingMount::IsGallopGroup(animationGroup) ? kJumpGallop : kJumpCanter;
		return s_actionHorseForms[action] && s_actionRiderForms[action] ? action : kJumpCanter;
	}

	static UInt8 ClipForGroup(UInt32 animationGroup)
	{
		if (animationGroup == LivingMount::kJumpLoopForwardGroup)
			return s_forms[kGallop] ? kGallop : kSprint;
		if (animationGroup == LivingMount::kJumpLoopBackwardGroup)
			return s_forms[kGallopLeft] ? kGallopLeft : kSprintLeft;
		if (animationGroup == LivingMount::kDodgeBackGroup)
			return s_forms[kGallopRight] ? kGallopRight : kSprintRight;
		if (animationGroup == LivingMount::kFastForwardGroup) return kTrot;
		if (animationGroup == LivingMount::kLeftGroup) return kWalkLeft;
		if (animationGroup == LivingMount::kRightGroup) return kWalkRight;
		if (animationGroup == LivingMount::kFastLeftGroup) return kTrotLeft;
		if (animationGroup == LivingMount::kFastRightGroup) return kTrotRight;
		if (animationGroup == LivingMount::kFastBackwardGroup) return kSprint;
		if (animationGroup == LivingMount::kDodgeLeftGroup) return kSprintLeft;
		if (animationGroup == LivingMount::kDodgeRightGroup) return kSprintRight;
		if (animationGroup == LivingMount::kDodgeForwardGroup) return kCanter;
		if (animationGroup == LivingMount::kJumpLoopLeftGroup) return kCanterLeft;
		if (animationGroup == LivingMount::kJumpLoopRightGroup) return kCanterRight;
		if (animationGroup == LivingMount::kJumpStartGroup) return kJumpForward;
		if (animationGroup == LivingMount::kJumpLoopGroup) return kJumpForward;
		if (animationGroup == LivingMount::kJumpLandGroup) return kWalk;
		if (animationGroup == LivingMount::kBackwardGroup) return kWalkBack;
		if (animationGroup == LivingMount::kForwardGroup) return kWalk;
		return kIdle;
	}

	static BSAnimGroupSequence* RiderSequence(const Rider& r, AnimData* animData)
	{
		return animData && animData->idleAnim
			&& animData->idleAnim->idleForm == r.current
			? animData->idleAnim->agSequence : nullptr;
	}

	static BSAnimGroupSequence* FormSequence(AnimData* animData, TESIdleForm* form)
	{
		return animData && form && animData->idleAnim
			&& animData->idleAnim->idleForm == form
			? animData->idleAnim->agSequence : nullptr;
	}

	//the saddle socket's third local axis is horse-left at bind, a left vector of
	//(-cos, sin) is the fnv heading turned anticlockwise, so its planar heading
	//carries the spine bend and the rider turns with the saddle the way the
	//pack's mount point does
	static float SaddleHeading(const NiMatrix33& rotate, float fallback)
	{
		float lx = rotate.cr[0][2];
		float ly = rotate.cr[1][2];
		if (!std::isfinite(lx) || !std::isfinite(ly) || lx * lx + ly * ly < 0.25f)
			return fallback;
		return std::atan2(ly, -lx);
	}

	//NiObjectNET keeps its interned name at +0x08
	static const char* NodeName(NiAVObject* node)
	{
		const char* name = node ? *(const char**)((UInt8*)node + 0x8) : nullptr;
		return name ? name : "?";
	}

	static float PlanarYaw(const NiMatrix33& rotate)
	{
		return std::atan2(rotate.cr[1][0], rotate.cr[0][0]);
	}

	static bool NativeReloadAction(SInt16 action)
	{
		return action == kAnimAction_Reload || action == kAnimAction_ReloadLoopStart
			|| action == kAnimAction_ReloadLoopEnd || action == kAnimAction_ReloadLoop;
	}

	static UInt32 s_reloadSeatLogFrame = 0;

	//the engine drops the eased-out seat idle mid reload, the hold keeps its own reference
	static void EndReloadHold(Rider& r)
	{
		r.reloadHold = false;
		if (r.reloadSeat) NiReleaseObject(r.reloadSeat);
		r.reloadSeat = nullptr;
	}

	static float AdvanceSeatTime(const NiControllerSequence* seat, float time, float dt)
	{
		float span = seat->endKeyTime - seat->beginKeyTime;
		time += dt * seat->frequency;
		if (!std::isfinite(time) || !(span > 0.0001f) || time < seat->beginKeyTime) return seat->beginKeyTime;
		if (seat->cycleType != NiControllerSequence::kCycle_Loop) return time < seat->endKeyTime ? time : seat->endKeyTime;
		return seat->beginKeyTime + std::fmod(time - seat->beginKeyTime, span);
	}

	static bool SequenceActive(BSAnimGroupSequence* sequence)
	{
		return sequence && (sequence->state == NiControllerSequence::kState_Animating
			|| sequence->state == NiControllerSequence::kState_EaseIn
			|| sequence->state == NiControllerSequence::kState_TransDest);
	}

	static TESIdleForm* BuildForm(TESIdleForm* source, const char* path, bool loop)
	{
		TESIdleForm* form = (TESIdleForm*)TESForm::CreateFormByType(
			kFormType_TESIdleForm);
		if (!form) return nullptr;
		form->CopyFrom(source);
		DataHandler::GetSingleton()->DoAddForm(form);
		form->anim.SetModelPath(path);
		form->data.groupFlags = TESIdleForm::eIFgf_groupIdle;
		form->data.loopMin = loop ? 255 : 1;
		form->data.loopMax = loop ? 255 : 1;
		form->data.flags = 0;
		form->parent = nullptr;
		form->previous = nullptr;
		form->children = nullptr;
		return form;
	}

	static bool BuildDeathForms()
	{
		s_deathBuildAttempted = true;
		TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
		if (!source || source->typeID != kFormType_TESIdleForm) {
			Log("horsemount: death idle template missing");
			return false;
		}
		UInt32 horseCount = 0;
		UInt32 pairCount = 0;
		char disk[512];
		char path[512];
		for (UInt32 i = 0; i < kDeathClipCount; ++i) {
			snprintf(disk, sizeof(disk), "Data\\meshes\\%s%s", kHorseActionRoot,
				kDeathEntries[i].horseFile);
			if (GetFileAttributesA(disk) != INVALID_FILE_ATTRIBUTES) {
				snprintf(path, sizeof(path), "%s%s", kHorseActionRoot,
					kDeathEntries[i].horseFile);
				s_deathHorseForms[i] = BuildForm((TESIdleForm*)source, path, false);
				if (s_deathHorseForms[i]) horseCount++;
			}
			snprintf(disk, sizeof(disk), "Data\\meshes\\%s%s", kPackRoot,
				kDeathEntries[i].riderFile);
			if (GetFileAttributesA(disk) != INVALID_FILE_ATTRIBUTES) {
				snprintf(path, sizeof(path), "%s%s", kPackRoot,
					kDeathEntries[i].riderFile);
				s_deathRiderForms[i] = BuildForm((TESIdleForm*)source, path, false);
			}
			if (s_deathHorseForms[i] && s_deathRiderForms[i]) pairCount++;
			if (!s_deathHorseForms[i] || !s_deathRiderForms[i])
				Log("horsemount: death %s incomplete (%s, %s)", kDeathEntries[i].name,
					s_deathHorseForms[i] ? "horse" : "no horse",
					s_deathRiderForms[i] ? "rider" : "no rider");
		}
		Log("horsemount: built %u horse deaths and %u rider pairs", horseCount,
			pairCount);
		return horseCount != 0;
	}

	static bool BuildHitForms()
	{
		s_hitBuildAttempted = true;
		TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
		if (!source || source->typeID != kFormType_TESIdleForm) {
			Log("horsemount: hit idle template missing");
			return false;
		}
		UInt32 horseCount = 0;
		UInt32 pairCount = 0;
		char disk[512];
		char path[512];
		for (UInt32 i = 0; i < kHitClipCount; ++i) {
			snprintf(disk, sizeof(disk), "Data\\meshes\\%s%s", kHorseActionRoot,
				kHitEntries[i].horseFile);
			if (GetFileAttributesA(disk) != INVALID_FILE_ATTRIBUTES) {
				snprintf(path, sizeof(path), "%s%s", kHorseActionRoot,
					kHitEntries[i].horseFile);
				s_hitHorseForms[i] = BuildForm((TESIdleForm*)source, path, false);
				if (s_hitHorseForms[i]) horseCount++;
			}
			snprintf(disk, sizeof(disk), "Data\\meshes\\%s%s", kPackRoot,
				kHitEntries[i].riderFile);
			if (GetFileAttributesA(disk) != INVALID_FILE_ATTRIBUTES) {
				snprintf(path, sizeof(path), "%s%s", kPackRoot,
					kHitEntries[i].riderFile);
				s_hitRiderForms[i] = BuildForm((TESIdleForm*)source, path, false);
			}
			if (s_hitHorseForms[i] && s_hitRiderForms[i]) pairCount++;
			if (!s_hitHorseForms[i] || !s_hitRiderForms[i])
				Log("horsemount: %s incomplete (%s, %s)", kHitEntries[i].name,
					s_hitHorseForms[i] ? "horse" : "no horse",
					s_hitRiderForms[i] ? "rider" : "no rider");
		}
		Log("horsemount: built %u horse hits and %u rider pairs", horseCount,
			pairCount);
		return horseCount != 0;
	}

	static bool BuildTetherForms()
	{
		s_tetherBuildAttempted = true;
		TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
		if (!source || source->typeID != kFormType_TESIdleForm) {
			Log("horsemount: tether idle template missing");
			return false;
		}
		char path[512];
		for (UInt32 i = 0; i < kTetherClipCount; ++i) {
			snprintf(path, sizeof(path), "Data\\meshes\\%s%s", kHorseTetherRoot,
				kTetherEntries[i].file);
			if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
				Log("horsemount: missing %s", path);
				return false;
			}
		}
		for (UInt32 i = 0; i < kTetherClipCount; ++i) {
			snprintf(path, sizeof(path), "%s%s", kHorseTetherRoot,
				kTetherEntries[i].file);
			s_tetherForms[i] = BuildForm((TESIdleForm*)source, path, false);
			if (!s_tetherForms[i]) {
				Log("horsemount: could not create tether %s form",
					kTetherEntries[i].name);
				return false;
			}
		}
		Log("horsemount: built %u tether idle forms", (UInt32)kTetherClipCount);
		return true;
	}

	static bool BuildForms()
	{
		s_buildAttempted = true;
		TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
		if (!source || source->typeID != kFormType_TESIdleForm) {
			Log("horsemount: ChairDynamicIdle template missing");
			return false;
		}
		char path[512];
		//a seat clip missing from the pack only loses itself, the ride keeps the rest
		for (UInt32 i = 0; i < kClipCount; ++i) {
			snprintf(path, sizeof(path), "Data\\meshes\\%s%s", kPackRoot, kEntries[i].file);
			if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
				Log("horsemount: %s unavailable, missing %s", kEntries[i].name, path);
				continue;
			}
			snprintf(path, sizeof(path), "%s%s", kPackRoot, kEntries[i].file);
			TESIdleForm* form = BuildForm((TESIdleForm*)source, path,
				kEntries[i].loop);
			if (!form) {
				Log("horsemount: could not create %s idle form", kEntries[i].name);
				continue;
			}
			s_forms[i] = form;
		}
		if (!s_forms[kIdle] || !s_forms[kWalk]) return false;
		UInt32 actionCount = 0;
		for (UInt32 i = 0; i < kActionCount; ++i) {
			char riderDisk[512];
			char horseDisk[512];
			snprintf(riderDisk, sizeof(riderDisk), "Data\\meshes\\%s%s",
				kPackRoot, kActions[i].riderFile);
			snprintf(horseDisk, sizeof(horseDisk), "Data\\meshes\\%s%s",
				kHorseActionRoot, kActions[i].horseFile);
			if (GetFileAttributesA(riderDisk) == INVALID_FILE_ATTRIBUTES
				|| GetFileAttributesA(horseDisk) == INVALID_FILE_ATTRIBUTES) {
				Log("horsemount: paired %s unavailable (%s, %s)", kActions[i].name,
					riderDisk, horseDisk);
				continue;
			}
			snprintf(path, sizeof(path), "%s%s", kPackRoot, kActions[i].riderFile);
			s_actionRiderForms[i] = BuildForm((TESIdleForm*)source, path,
				kActions[i].spec.loop);
			snprintf(path, sizeof(path), "%s%s", kHorseActionRoot,
				kActions[i].horseFile);
			s_actionHorseForms[i] = BuildForm((TESIdleForm*)source, path,
				kActions[i].spec.loop);
			if (!s_actionRiderForms[i] || !s_actionHorseForms[i]) {
				s_actionRiderForms[i] = nullptr;
				s_actionHorseForms[i] = nullptr;
				Log("horsemount: could not create paired %s forms", kActions[i].name);
				continue;
			}
			actionCount++;
		}
		Log("horsemount: built %u rider forms and %u paired actions",
			(UInt32)kClipCount, actionCount);
		s_seatLoopsReady.store(true, std::memory_order_release);
		return true;
	}

	//the sdk matrix implementations are not linked by this target.
	static NiVector3 SlopeVector(const NiMatrix33& rotation, const NiVector3& vector)
	{
		NiVector3 result;
		((NiVector3*(__thiscall*)(const NiMatrix33*, NiVector3*, const NiVector3*))
			0x4B4500)(&rotation, &result, &vector);
		return result;
	}

	static NiMatrix33 SlopeProduct(const NiMatrix33& left, const NiMatrix33& right)
	{
		NiMatrix33 result;
		((NiMatrix33*(__thiscall*)(const NiMatrix33*, NiMatrix33*, const NiMatrix33*))
			Drivables::kAddr_MatrixMultiply)(&left, &result, &right);
		return NiMatrix33(result);
	}

	static NiMatrix33 Transposed(const NiMatrix33& m)
	{
		NiMatrix33 t;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col)
				t.cr[row][col] = m.cr[col][row];
		return NiMatrix33(t);
	}

	//the part of a rotation about one axis, at a fraction of the angle, capped
	static NiMatrix33 AxisComponent(const NiMatrix33& m, const NiVector3& axis,
		float scale, float limit)
	{
		NiMatrix33 out;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col)
				out.cr[row][col] = row == col ? 1.0f : 0.0f;
		float cosAngle = (m.cr[0][0] + m.cr[1][1] + m.cr[2][2] - 1.0f) * 0.5f;
		float ax = m.cr[2][1] - m.cr[1][2];
		float ay = m.cr[0][2] - m.cr[2][0];
		float az = m.cr[1][0] - m.cr[0][1];
		float length = std::sqrt(ax * ax + ay * ay + az * az);
		//blended bone matrices are not orthonormal, so the angle comes from the same skew part as the axis
		float angle = std::atan2(length * 0.5f, cosAngle);
		float axisLength = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
		if (!std::isfinite(angle) || angle < 1e-4f || length < 1e-6f
			|| axisLength < 1e-6f) return NiMatrix33(out);
		angle *= (ax * axis.x + ay * axis.y + az * axis.z) / (length * axisLength);
		angle = LivingMount::Clamp(angle * scale, -limit, limit);
		ax = axis.x / axisLength; ay = axis.y / axisLength; az = axis.z / axisLength;
		float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
		out.cr[0][0] = t * ax * ax + c;
		out.cr[0][1] = t * ax * ay - s * az;
		out.cr[0][2] = t * ax * az + s * ay;
		out.cr[1][0] = t * ax * ay + s * az;
		out.cr[1][1] = t * ay * ay + c;
		out.cr[1][2] = t * ay * az - s * ax;
		out.cr[2][0] = t * ax * az - s * ay;
		out.cr[2][1] = t * ay * az + s * ax;
		out.cr[2][2] = t * az * az + c;
		return NiMatrix33(out);
	}

	static NiAVObject* SlopeNode(NiNode* root, const char* name)
	{
		if (!root) return nullptr;
		NiFixedString fixed = NiFixedString::Intern(name);
		return root->GetObjectByName(&fixed);
	}

	static void ForgetHorseSlope(Rider& r)
	{
		r.slope = HorseSlope::State();
		r.slopeRoll = 0;
		r.ground = HorseSlope::Grounding();
		r.slopeWritten = false;
		r.slopeAttempted = false;
		r.slopeUnavailable = false;
		r.slopeRoot = r.slopeCell = 0;
		r.slopeTravel = {};
	}

	static void ResetHorseSlope(Rider& r)
	{
		if (r.slopeWritten) {
			TESForm* form = Drivables::LookupForm(r.horseRefID);
			NiNode* root = form && form->IsActor() ? ((Actor*)form)->GetRefNiNode() : nullptr;
			NiAVObject* pivot = SlopeNode(root, "##DrvHorseSlope");
			if (pivot && pivot->GetNiNode()) {
				pivot->m_transformLocal.translate = { 0, 0, 0 };
				ThisCall(Drivables::kAddr_MakeZRotation, &pivot->m_transformLocal.rotate, 0.0f);
				Drivables::UpdateSceneObject((UInt8*)pivot);
			}
		}
		ForgetHorseSlope(r);
	}

	static void BindHorseSlope(Rider& r, Actor* horse, NiNode* root)
	{
		auto* parent = horse ? horse->parentCell : nullptr;
		UInt32 cell = parent ? parent->refID : 0;
		HorseSlope::Travel travel;
		if (parent && parent->worldSpace) {
			travel.world = parent->worldSpace->refID;
			travel.x = horse->position.x;
			travel.y = horse->position.y;
			travel.z = horse->position.z;
		}
		if ((UInt32)root != r.slopeRoot || cell != r.slopeCell) {
			if (r.player && root && (UInt32)root == r.slopeRoot && cell && r.slopeCell && !r.slopeUnavailable
				&& r.slopeTravel.Nearby(travel))
				HorseSlope::CrossCell(r.slope, r.ground);
			else ResetHorseSlope(r);
			r.slopeRoot = (UInt32)root;
			r.slopeCell = cell;
		}
		r.slopeTravel = travel;
	}

	static HorseSlope::Reason SlopeContextReason(const Rider& r, Actor* horse,
		Actor* rider, NiNode* root, bool soloBusy)
	{
		using namespace Drivables;
		if (!root || !rider || r.slopeUnavailable || !std::isfinite(root->m_transformWorld.scale)
			|| root->m_transformWorld.scale < 0.1f || root->m_transformWorld.scale > 10.0f
			|| !std::isfinite(horse->rotation.z) || !std::isfinite(horse->position.x)
			|| !std::isfinite(horse->position.y) || !std::isfinite(horse->position.z))
			return HorseSlope::kUnavailable;
		if (!s_cur->cfg.mountSlopeAlignment || !s_cur->cfg.horseAppearance) return HorseSlope::kDisabled;
		if (!r.poseEverActive && r.mountHold <= 0 && r.dismountHold <= 0)
			return HorseSlope::kMounting;
		if (s_livingMountSwimming) return HorseSlope::kSwimming;
		if (s_livingMountJumping) return HorseSlope::kJumping;
		bool pivoting = r.action.id == kPivotLeft || r.action.id == kPivotRight;
		if (r.hitActive || (HorseAction::Active(r.action) && !pivoting)) return HorseSlope::kAction;
		//the first solo entries are grounded starts, stops and turns; kicks follow them.
		if (soloBusy && s_livingMountSolo > kSoloCanterRight135) return HorseSlope::kSolo;
		return HorseSlope::kSupported;
	}

	static HorseSlope::Solution SampleHorseGround(Rider& r, Actor* horse, Actor* rider, NiNode* root)
	{
		using namespace Drivables;
		HorseSlope::Grounding& ground = r.ground;
		ground.scale = root->m_transformWorld.scale;
		ground.x = horse->position.x;
		ground.y = horse->position.y;
		ground.age = 0;
		float forwardX = std::sin(horse->rotation.z), forwardY = std::cos(horse->rotation.z);
		UInt32 filter = Drivables::VehicleFilterInfo(horse, LAYER_CAMERAPICK);
		for (unsigned i = 0; i < 3; ++i) {
			float distance = (1.0f - i) * HorseSlope::kProbeHalfSpan * ground.scale;
			NiVector3 normal = {};
			HorseSlope::Contact& point = ground.points[i];
			point = HorseSlope::Contact();
			point.hit = Drivables::ProbeGround(horse->position.x + forwardX * distance,
				horse->position.y + forwardY * distance, horse->position.z, filter,
				&point.height, nullptr, nullptr, horse, rider, nullptr, nullptr, &normal);
			point.forwardNormal = normal.x * forwardX + normal.y * forwardY;
			point.upNormal = normal.z;
			if (i == 1) {
				ground.gradientX = normal.z >= 0.5f ? -normal.x / normal.z : 0;
				ground.gradientY = normal.z >= 0.5f ? -normal.y / normal.z : 0;
			}
		}
		ground.sample = HorseSlope::Solve(ground.points[0], ground.points[1], ground.points[2],
			horse->position.z, ground.scale);
		return ground.sample;
	}

	static bool UpdateGroundContactFor(Rider& r, bool grounded, bool airborne, bool jumping, float dt)
	{
		using namespace Drivables;
		if (!r.active || r.deathActive || r.suspended) return false;
		TESForm* form = Drivables::LookupForm(r.horseRefID);
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		TESForm* riderForm = Drivables::LookupForm(r.riderRefID);
		Actor* rider = riderForm && riderForm->IsActor() ? (Actor*)riderForm : nullptr;
		NiNode* root = horse ? horse->GetRefNiNode() : nullptr;
		BindHorseSlope(r, horse, root);
		bool allowed = !jumping && !s_mountPhase && r.mountHold <= 0 && r.dismountHold <= 0
			&& SlopeContextReason(r, horse, rider, root,
			s_livingMountSolo != 0xFF) == HorseSlope::kSupported;
		if (r.player && r.ground.lastAir && grounded && !airborne && r.ground.airSeconds > 0
			&& r.groundLogCount < 24) {
			++r.groundLogCount;
			Log("%s terrain separation: %.3fs, near %u frames, clearance %.1f peak %.1f, %s",
				r.tag, r.ground.airSeconds, r.ground.nearFrames, r.ground.clearance,
				r.ground.largestGap, HorseSlope::ReasonName(r.ground.rejected));
		}
		HorseSlope::AdvanceGrounding(r.ground, grounded, airborne, allowed, dt);
		if (!r.ground.lastAir || r.ground.blocked) return false;
		if (r.ground.age >= HorseSlope::kNearGroundInterval - 0.00001f) {
			SampleHorseGround(r, horse, rider, root);
			r.slope.probeWait = HorseSlope::kProbeInterval;
		}
		HorseSlope::Solution support = HorseSlope::GroundAt(r.ground, horse->position.x,
			horse->position.y, horse->position.z, horse->rotation.z, root->m_transformWorld.scale);
		return HorseSlope::ConfirmNearGround(r.ground, support, root->m_transformWorld.scale, s_cur->planarMotion.speed);
	}

	static void TraceSlope(Rider& r, unsigned reason, const Signals& signals,
		const HorseSlope::Contact* points)
	{
		if (!r.player || r.slopeLogCount >= 40 || r.slopeLogWait > 0) return;
		if (r.slopeLogCount && r.slopeLogReason == reason && r.slopeLogGroup == signals.animationGroup
			&& std::fabs(r.slope.target - r.slopeLogPitch) < 0.17453293f
			&& std::fabs(r.slope.targetHeight - r.slopeLogHeight) < 12.0f) return;
		r.slopeLogCount++;
		r.slopeLogWait = 2.0f;
		r.slopeLogReason = reason;
		r.slopeLogGroup = signals.animationGroup;
		r.slopeLogPitch = r.slope.target;
		r.slopeLogHeight = r.slope.targetHeight;
		Log("%s terrain: %s pitch %.1f -> %.1f height %.1f -> %.1f gait %u solo %u action %u ground/air/ctrl %u/%u/%u contacts %u/%u/%u z %.1f/%.1f/%.1f separation %.3fs",
			r.tag, HorseSlope::ReasonName(reason), r.slope.pitch * 57.2957795f,
			r.slope.target * 57.2957795f, r.slope.height, r.slope.targetHeight,
			signals.animationGroup, Drivables::s_cur->mountSolo.livingMountSolo, r.action.id,
			signals.grounded, signals.airborne, signals.controllerValid,
			points ? points[0].hit : false, points ? points[1].hit : false,
			points ? points[2].hit : false, points ? points[0].height : 0,
			points ? points[1].height : 0, points ? points[2].height : 0, r.ground.airSeconds);
	}

	static void UpdateSlope(Rider& r, const Signals& signals, float dt)
	{
		using namespace Drivables;
		if (!r.active || r.deathActive || r.suspended) return;
		TESForm* form = Drivables::LookupForm(r.horseRefID);
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		TESForm* riderForm = Drivables::LookupForm(r.riderRefID);
		Actor* rider = riderForm && riderForm->IsActor() ? (Actor*)riderForm : nullptr;
		NiNode* root = horse ? horse->GetRefNiNode() : nullptr;
		BindHorseSlope(r, horse, root);
		bool nearGround = r.ground.assisted && signals.airborne && !signals.grounded;
		r.ground.assisted = false;
		HorseSlope::Reason reason = SlopeContextReason(r, horse, rider, root, signals.soloBusy);
		if (reason == HorseSlope::kSupported) {
			if (!signals.controllerValid) reason = HorseSlope::kController;
			else if (signals.jumpTakeoff) reason = HorseSlope::kJumping;
			else if ((!signals.grounded || signals.airborne) && !nearGround) reason = HorseSlope::kAirborne;
			else if (!HorseSlope::Locomotion(signals.animationGroup)) reason = HorseSlope::kGait;
		}
		bool eligible = reason == HorseSlope::kSupported;
		if (eligible && nearGround) {
			HorseSlope::Solution support = HorseSlope::GroundAt(r.ground, horse->position.x,
				horse->position.y, horse->position.z, horse->rotation.z, root->m_transformWorld.scale);
			if (HorseSlope::NearGroundAllowed(r.ground, support, root->m_transformWorld.scale, s_cur->planarMotion.speed))
				r.ground.nearSample = support;
			else {
				eligible = false;
				r.ground.blocked = true;
				reason = HorseSlope::kAirborne;
			}
		}
		r.slopeLogWait -= HorseSlope::FrameTime(dt);
		if (eligible && nearGround) {
			r.slope.target = r.ground.nearSample.pitch;
			r.slope.targetHeight = r.ground.nearSample.height;
			TraceSlope(r, HorseSlope::kNearGround, signals, r.ground.points);
		}
		else if (HorseSlope::ProbeDue(r.slope, eligible, dt)) {
			HorseSlope::Solution support = SampleHorseGround(r, horse, rider, root);
			r.slope.target = support.pitch;
			r.slope.targetHeight = support.height;
			TraceSlope(r, support.reason, signals, r.ground.points);
		}
		else if (!eligible) TraceSlope(r, reason, signals, nullptr);
		if (eligible && signals.grounded && !signals.airborne) {
			HorseSlope::Solution support = HorseSlope::GroundAt(r.ground, horse->position.x,
				horse->position.y, horse->position.z, horse->rotation.z, root->m_transformWorld.scale);
			HorseSlope::RememberGround(r.ground, support, root->m_transformWorld.scale);
		}
		HorseSlope::Step(r.slope, eligible, dt);
		float roll = 0;
		if (eligible && r.ground.sample.reason == HorseSlope::kSupported
			&& std::atan(std::sqrt(r.ground.gradientX * r.ground.gradientX
				   + r.ground.gradientY * r.ground.gradientY))
				<= HorseSlope::kMaxPitch) {
			float side = r.ground.gradientX * std::cos(horse->rotation.z)
				- r.ground.gradientY * std::sin(horse->rotation.z);
			roll = HorseSlope::SideRoll(side, r.slope.pitch);
		}
		if (eligible && r.player && !s_mountPhase && r.mountHold <= 0 && r.dismountHold <= 0
			&& signals.grounded && !signals.airborne && !signals.footwork && !HorseAction::Active(r.action)) {
			roll = LivingMount::Clamp(roll + HorseSlope::TurnBank(s_cur->planarMotion.speed, signals.yawRate),
				-HorseSlope::kCombinedRollLimit, HorseSlope::kCombinedRollLimit);
		}
		r.slopeRoll += (roll - r.slopeRoll) * (1 - std::exp(-HorseSlope::kResponse * HorseSlope::FrameTime(dt)));
		if (roll == 0 && std::fabs(r.slopeRoll) < .0001f) r.slopeRoll = 0;
	}

	static bool ApplyHorseSlope(Rider& r, TESObjectREFR* horse, NiNode* root,
		NiMatrix33& worldTilt, NiMatrix33& inverseTilt)
	{
		if ((UInt32)root != r.slopeRoot) {
			ResetHorseSlope(r);
			r.slopeRoot = (UInt32)root;
			return false;
		}
		float pitchAngle = r.slope.pitch + r.brakePose * .08726646f;
		float height = r.slope.height - r.brakePose * 2.f;
		bool needsTilt = pitchAngle != 0 || r.slopeRoll != 0 || height != 0;
		if (!root || (!needsTilt && !r.slopeWritten)) return false;
		NiAVObject* bone = SlopeNode(root, "Bip01 NonAccum");
		NiAVObject* pivot = SlopeNode(root, "##DrvHorseSlope");
		if (!pivot && bone && !r.slopeAttempted) {
			r.slopeAttempted = true;
			pivot = (NiAVObject*)Drivables::SpliceNodeAbove(bone, "##DrvHorseSlope");
			Log("%s: terrain alignment %s, maximum %.0f degrees", r.tag,
				pivot ? "ready" : "unavailable", HorseSlope::kMaxPitch * 57.2957795f);
		}
		if (!pivot || !bone || bone->m_parent != pivot || !pivot->m_parent) {
			UInt32 cell = r.slopeCell;
			ResetHorseSlope(r);
			r.slopeRoot = (UInt32)root;
			r.slopeCell = cell;
			r.slopeUnavailable = true;
			return false;
		}
		if (!needsTilt) {
			pivot->m_transformLocal.translate = { 0, 0, 0 };
			ThisCall(Drivables::kAddr_MakeZRotation, &pivot->m_transformLocal.rotate, 0.0f);
			Drivables::UpdateSceneObject((UInt8*)pivot);
			r.slopeWritten = false;
			return false;
		}
		NiAVObject* parent = pivot->m_parent;
		if (!std::isfinite(parent->m_transformWorld.scale)
			|| parent->m_transformWorld.scale < 0.001f) return false;
		NiMatrix33 yaw, inverseYaw, pitch;
		ThisCall(Drivables::kAddr_MakeZRotation, &yaw, horse->rotation.z);
		ThisCall(Drivables::kAddr_MakeZRotation, &inverseYaw, -horse->rotation.z);
		//fnv's positive x rotation lowers local +y; an uphill grade raises it.
		ThisCall(Drivables::kAddr_MatrixFromEuler, &pitch, -pitchAngle, r.slopeRoll, 0.0f);
		worldTilt = SlopeProduct(SlopeProduct(yaw, pitch), inverseYaw);
		inverseTilt = Transposed(worldTilt);
		NiTransform inverseParent;
		ThisCall(0x4B4880, &parent->m_transformWorld, &inverseParent);
		NiMatrix33 desired = SlopeProduct(worldTilt, parent->m_transformWorld.rotate);
		pivot->m_transformLocal.rotate = SlopeProduct(inverseParent.rotate, desired);
		NiVector3 delta = { parent->m_transformWorld.translate.x - horse->position.x,
			parent->m_transformWorld.translate.y - horse->position.y,
			parent->m_transformWorld.translate.z - horse->position.z };
		NiVector3 tilted = SlopeVector(worldTilt, delta);
		delta = {tilted.x - delta.x, tilted.y - delta.y, tilted.z - delta.z + height};
		pivot->m_transformLocal.translate = Drivables::WorldDeltaToLocal(parent, delta);
		Drivables::UpdateSceneObject((UInt8*)pivot);
		r.slopeWritten = true;
		return true;
	}

	static void ForgetVisual(Rider& r)
	{
		ForgetHorseSlope(r);
		r.horseSceneRoot = nullptr;
		r.saddle = nullptr;
		r.mountNode[0] = '\0';
		r.saddleMissingLogged = false;
		r.riderSceneRoot = nullptr;
		r.visualPivot = nullptr;
		r.visualMissingLogged = false;
		r.visualActive = false;
		r.visualTraceFrame = 0;
	}

	//a 3d rebuild can free cached nodes under a root at the same address, they are found again each engine callback
	static void RefreshVisualNodes(Rider& r)
	{
		auto find = [](UInt8* root, const char* name) {
			return (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				Drivables::kAddr_GetObjectByName)(root, name);
		};
		if (r.saddle && Drivables::SeatNodeEpoch::Stale(r.saddleEpoch)) {
			TESForm* form = Drivables::LookupForm(r.horseRefID);
			TESObjectREFR* horse = form && (form->IsActor()
				|| form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
			UInt8* root = horse ? Drivables::GetVehicleNode(horse) : nullptr;
			r.saddle = root && (NiNode*)root == r.horseSceneRoot ? find(root, r.mountNode) : nullptr;
		}
		if (r.visualPivot && Drivables::SeatNodeEpoch::Stale(r.pivotEpoch)) {
			TESForm* form = Drivables::LookupForm(r.riderRefID);
			NiNode* root = form && form->IsActor() ? ((Actor*)form)->GetRefNiNode() : nullptr;
			r.visualPivot = root && root == r.riderSceneRoot
				? (NiNode*)find((UInt8*)root, Drivables::kRiderPivotName) : nullptr;
		}
	}

	static void ResetVisual(Rider& r, Actor* rider)
	{
		Drivables::SeatNodeEpoch::Begin();
		RefreshVisualNodes(r);
		ResetHorseSlope(r);
		if (r.visualActive && rider && rider->GetRefNiNode() == r.riderSceneRoot
			&& r.visualPivot) {
			r.visualPivot->m_transformLocal.translate = { 0, 0, 0 };
			((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
				&r.visualPivot->m_transformLocal.rotate, 0);
			Drivables::UpdateSceneObject((UInt8*)r.visualPivot);
		}
		ForgetVisual(r);
	}

	using Drivables::RiderFirstPerson::FirstPersonBone;
	using Drivables::RiderFirstPerson::SetFirstPersonBone;
	static FirstPersonBone s_firstPersonHead, s_firstPersonLeftArm, s_firstPersonRightArm;
	enum RiderView {
		kNativeArmsView,
		kThirdPersonView,
		kMountedBodyView,
		kMountedWeaponView,
		kMountingView,
		kEntryBodyView,
		kHiddenThirdPersonView
	};

	static void ResetFirstPersonBones()
	{
		SetFirstPersonBone(s_firstPersonHead, nullptr, false);
		SetFirstPersonBone(s_firstPersonLeftArm, nullptr, false);
		SetFirstPersonBone(s_firstPersonRightArm, nullptr, false);
	}

	static void SetVisibility(Rider& r, Actor* rider, bool mountedPose, bool entryPose = false)
	{
		if (!rider) return;
		bool thirdPerson = !r.player || ((PlayerCharacter*)rider)->IsThirdPerson();
		bool mountingView = r.player && r.active && !thirdPerson
			&& (r.mountArmed || r.mountHold > 0
				|| (Drivables::s_cameraTransition.active && Drivables::s_cameraTransition.mode == 1));
		bool mountedBody = r.player && r.active && !thirdPerson && mountedPose
			&& (Drivables::s_cur->cfg.riderViewModel || mountingView);
		bool weaponArms = false;
		NiNode* body = rider->GetRefNiNode();
		if (r.player) {
			auto pc = (PlayerCharacter*)rider;
			BaseProcess* process = pc->baseProcess;
			AnimData* anim = BodyAnimData(r, rider);
			mountedBody = mountedBody && body && anim && anim->nHead;
			//focusonactor clears the animation pov even when dialogue requests third person
			bool externalDialogue = mountedBody && pc->byte64C && DialogMenu::Get();
			weaponArms = mountedBody && !externalDialogue && !mountingView && pc->node1stPerson && process
				&& (process->IsWeaponOut() || process->GetWantsWeaponOut());
			if (NiNode* firstPerson = pc->node1stPerson)
				firstPerson->SetHidden(thirdPerson || mountingView || (mountedBody && !weaponArms));
			if (mountedBody && pc->bipedAnims)
				for (auto& part : pc->bipedAnims->slotData)
					if (part.object) part.object->SetHidden(false);
			bool externalMount = Drivables::s_cameraTransition.active && Drivables::s_cameraTransition.mode == 1;
			SetFirstPersonBone(s_firstPersonHead, anim ? anim->nHead : nullptr, mountedBody && !externalMount && !externalDialogue);
			//skinned armor follows bone transforms
			static NiFixedString leftName = NiFixedString::Intern("Bip01 L Clavicle");
			static NiFixedString rightName = NiFixedString::Intern("Bip01 R Clavicle");
			NiAVObject* left = body && (weaponArms || s_firstPersonLeftArm.node)
				? body->GetObjectByName(&leftName) : nullptr;
			NiAVObject* right = body && (weaponArms || s_firstPersonRightArm.node)
				? body->GetObjectByName(&rightName) : nullptr;
			SetFirstPersonBone(s_firstPersonLeftArm, left, weaponArms);
			SetFirstPersonBone(s_firstPersonRightArm, right, weaponArms);
		}
		bool showEntry = r.player && thirdPerson && entryPose;
		bool showBody = showEntry || ((thirdPerson || mountedBody) && mountedPose);
		if (body) body->SetHidden(!showBody);
		//the mount clip starts the moment the seated body is first shown
		if (r.player && r.mountArmed && thirdPerson && mountedPose) {
			r.mountArmed = false;
			r.mountHold = kMountSeconds;
			r.mountStall = 0;
			Log("%s: %s climbs into the seat over %.2fs", r.tag, kEntries[r.mountClip].name,
				kMountSeconds);
		}
		RiderView pov = kNativeArmsView;
		if (thirdPerson) {
			pov = showEntry && !mountedPose ? kEntryBodyView : kThirdPersonView;
			if (!body || !showBody) pov = kHiddenThirdPersonView;
		} else if (mountedBody) {
			pov = mountingView ? kMountingView : weaponArms ? kMountedWeaponView
															: kMountedBodyView;
		}
		if (r.active && pov != r.lastPOV) {
			static constexpr const char* views[] = {
				"native arms", "mounted body visible", "mounted body and riding hands visible",
				"mounted body and weapon arms visible", "complete mounting body visible", "approach body visible", "body hidden"};
			r.lastPOV = pov;
			Log("%s: pov %s, %s", r.tag, thirdPerson ? "3rd" : "1st", views[pov]);
		}
	}

	static bool CanRequest(Rider& r, AnimData* animData)
	{
		if (!animData) {
			if (!r.animDataMissingLogged) Log("%s: body anim data missing", r.tag);
			r.animDataMissingLogged = true;
			return false;
		}
		r.animDataMissingLogged = false;
		if (!animData->nSceneRoot) {
			if (!r.sceneRootMissingLogged) Log("%s: waiting for rider scene root", r.tag);
			r.sceneRootMissingLogged = true;
			return false;
		}
		r.sceneRootMissingLogged = false;
		return true;
	}

	static bool Request(Rider& r, AnimData* animData, UInt8 clip)
	{
		if (clip >= kClipCount || !CanRequest(r, animData) || !r.gait.Ready(animData, animData->actor)) return false;
		TESIdleForm* form = s_forms[clip];
		if (!form) return false;
		Log("%s: %s -> %s", r.tag, r.currentClip < kClipCount
			? kEntries[r.currentClip].name : "none", kEntries[clip].name);
		r.currentClip = clip;
		r.current = form;
		r.requests = 1;
		r.retry = 0.25f;
		r.slotLog = 0;
		r.seenActive = false;
		r.carryPending = r.carryVerify = false;
		UInt32 horseID = r.horseRefID;
		TESForm* horseForm = Drivables::LookupForm(horseID);
		Actor* horse = horseForm && horseForm->IsActor() ? static_cast<Actor*>(horseForm) : nullptr;
		if (horse && IsBoardingClip(clip)) {
			const Drivables::Config& config = Drivables::s_cur->cfg;
			NiAVObject* saddle = SlopeNode(horse->GetRefNiNode(), config.mountNode[0] ? config.mountNode : "Saddle");
			Log("%s: %s stand, saddle %.1f above the mount, side %.1f down %.1f", r.tag, kEntries[clip].name,
				saddle ? saddle->m_transformWorld.translate.z - horse->position.z : 0.f, config.mountStandSide,
				config.mountStandDown);
		}
		auto requestToken = Drivables::RideContinuation::Capture(animData->actor, animData);
		auto horseToken = Drivables::RideContinuation::Capture(horse);
		auto rideToken = Drivables::RideContinuation::CapturePlayer(horse);
		if (!r.gait.Submit(animData, form)) return false;
		if (!Drivables::RideContinuation::Current(requestToken)
			|| !Drivables::RideContinuation::Current(horseToken)
			|| (r.player && !Drivables::RideContinuation::CurrentPlayer(rideToken))
			|| !r.active || r.horseRefID != horseID || r.current != form) return false;
		//dev diagnostic: where the horse's stride stands when the rider clip is asked for
		AnimData* horseData = HorseAnimData(horseForm && horseForm->IsActor()
			? (TESObjectREFR*)horseForm : nullptr);
		BSAnimGroupSequence* horseSeq = horseData
			? horseData->animSequence[AnimData::kSequence_Movement] : nullptr;
		BSAnimGroupSequence* riderSeq = RiderSequence(r, animData);
		Log("%s: request %s, horse slot %s t %.3f/%.3f, rider seq %s t %.3f state %u", r.tag,
			kEntries[clip].name,
			horseSeq && horseSeq->sequenceName ? horseSeq->sequenceName : "none",
			horseSeq ? horseSeq->lastScaledTime : 0,
			horseSeq ? horseSeq->endKeyTime - horseSeq->beginKeyTime : 0,
			riderSeq && riderSeq->sequenceName ? riderSeq->sequenceName : "none",
			riderSeq ? riderSeq->lastScaledTime : 0, riderSeq ? riderSeq->state : 0xFFFFFFFFu);
		return true;
	}

	static void SetSequenceFrequency(const Rider& r, AnimData* animData,
		float animFrequency)
	{
		BSAnimGroupSequence* sequence = RiderSequence(r, animData);
		if (!sequence) return;
		float frequency = r.currentClip == kIdle ? 1.0f : animFrequency;
		if (!std::isfinite(frequency)) frequency = 1.0f;
		if (frequency < 0.001f) frequency = 0.001f;
		else if (frequency > 3.0f) frequency = 3.0f;
		Drivables::SetSequenceFrequency(sequence, frequency);
	}

	static void UpdateGaitPhase(Rider& r, BSAnimGroupSequence* sequence, BSAnimGroupSequence* horseSeq)
	{
		if (r.carryVerify) {
			r.carryVerify = false;
			Log("%s: carry next update, rider %.3f accumulated %.3f horse %.3f", r.tag,
				sequence->lastScaledTime, sequence->weightedLastTime,
				horseSeq ? horseSeq->lastScaledTime : -1.0f);
		}
		if (!r.carryPending || !horseSeq
			|| (horseSeq->state != NiControllerSequence::kState_Animating
				&& horseSeq->state != NiControllerSequence::kState_EaseIn)) return;
		float horseDur = horseSeq->endKeyTime - horseSeq->beginKeyTime;
		float riderDur = sequence->endKeyTime - sequence->beginKeyTime;
		if (!std::isfinite(horseDur) || !std::isfinite(riderDur)
			|| horseDur <= 0.01f || riderDur <= 0.01f || !std::isfinite(horseSeq->lastScaledTime)
			|| horseSeq->lastScaledTime < horseSeq->beginKeyTime
			|| horseSeq->lastScaledTime > horseSeq->endKeyTime) return;
		float phase = std::fmod((horseSeq->lastScaledTime - horseSeq->beginKeyTime) / horseDur, 1.0f);
		if (phase < 0) phase += 1.0f;
		float target = sequence->beginKeyTime + phase * riderDur;
		if (HorseAnimClock::BlendPhase(sequence, target)) return;
		if (horseSeq->state != NiControllerSequence::kState_Animating) return;
		float before = sequence->lastScaledTime;
		if (!HorseAnimClock::CarryPhase(sequence, target)) return;
		if (r.player) HorseAnimTrace::Carry(before, sequence->lastScaledTime);
		r.carryPending = false;
		r.carryVerify = true;
		Log("%s: %s phase carry, horse %.3f/%.3f, rider %.3f -> %.3f/%.3f", r.tag,
			kEntries[r.currentClip].name, horseSeq->lastScaledTime, horseDur, before, target, riderDur);
	}

	static void ClearCurrentActionState(Rider& r)
	{
		HorseAction::Clear(r.action);
		++r.actionSerial;
		r.pivotTrace = {};
		r.actionPair = HorseAction::PairStart();
		r.actionStopping = false;
		r.actionStopReason = nullptr;
		r.actionStopElapsed = 0;
		r.actionStopRetry = 0;
		r.actionClearFrames = 0;
		r.actionLaunched = false;
		r.jumpLaunchDue = false;
	}

	static void ResetActionState(Rider& r)
	{
		ClearCurrentActionState(r);
		r.pendingAction = kActionCount;
		r.pendingGrounded = false;
		r.rearJump = {};
		r.rearJumpGeneration = 0;
		r.rearJumpSafe = false;
	}

	static bool FormOwned(AnimData* animData, TESIdleForm* form)
	{
		return animData && form
			&& ((animData->idleAnim && animData->idleAnim->idleForm == form)
				|| (animData->queuedIdleAnim
					&& animData->queuedIdleAnim->idleForm == form));
	}

	static void ReleasePatIdle(AnimData* data, bool seat)
	{
		if (!data) return;
		auto owned = [seat](TESIdleForm* form) {
			return form && (seat ? IsOurs(form) : form == s_forms[kPat]);
		};
		IdleCleanup::Release(data, owned);
	}

	static void StopPat(Rider& r, Actor* rider, bool completed, const char* reason)
	{
		if (!r.pat.active) return;
		UInt32 horseRefID = r.horseRefID;
		float progress = r.pat.progress;
		auto affinityToken = r.pat.affinityToken;
		r.pat = MountedPat();
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.seenActive = false;
		r.retry = 0;
		ReleasePatIdle(BodyAnimData(r, rider), false);
		Log("horse pat: %08X %s at %.2fs", horseRefID, reason, progress);
		bool gained = Drivables::HorseAffinity::CompleteCare(horseRefID, affinityToken, completed);
		if (completed) {
			char message[80];
			Drivables::CornerMessage(Drivables::MountNoun::Expand(gained ? "Your {mount} trusts you a little more."
																		 : "Your {mount} enjoys the attention.",
				Drivables::s_cur ? Drivables::s_cur->cfg.mountNoun : nullptr, message));
		}
	}

	bool PatActive()
	{
		return s_player.active && s_player.pat.active;
	}

	void CancelPat(const char* reason)
	{
		StopPat(s_player, PlayerCharacter::GetSingleton(), false, reason);
	}

	bool RequestPat(PlayerCharacter* pc)
	{
		Rider& r = s_player;
		if (!Drivables::MountAbility::Care(Drivables::s_cur->cfg)) return false;
		if (!r.active || !pc || pc->refID != r.riderRefID || r.pat.active
			|| r.mountArmed || r.mountHold > 0 || r.dismountHold > 0
			|| r.deathActive || r.hitActive || r.swingHold > 0
			|| HorseAction::Active(r.action) || !s_forms[kPat]) return false;
		if (!ReactionState(r.horseRefID).still)
			return Drivables::HorseReactions::MovingPat(r.horseRefID, r.riderRefID);
		if (!pc->IsThirdPerson() && IdleHandover::Busy(pc->animData1stPerson)) return false;
		AnimData* data = BodyAnimData(r, pc);
		if (!data || !data->nSceneRoot
			|| (data->idleAnim && !IsOurs(data->idleAnim->idleForm))
			|| (data->queuedIdleAnim && !IsOurs(data->queuedIdleAnim->idleForm))) return false;
		r.pat = MountedPat();
		r.pat.active = true;
		r.pat.affinityToken = Drivables::HorseAffinity::BeginCare(r.horseRefID, Drivables::HorseAffinity::Care::Pat);
		Drivables::ResetDriveByFire();
		if (!pc->IsThirdPerson()) Drivables::RequestThirdPerson(pc);
		Log("horse pat: %08X requested, settling", r.horseRefID);
		return r.pat.active;
	}

	static bool UpdatePat(Rider& r, Actor* rider, TESObjectREFR* horse,
		const Signals& signals, float dt)
	{
		if (!r.pat.active) return false;
		AnimData* data = BodyAnimData(r, rider);
		BaseProcess* process = rider->baseProcess;
		if (!data || !data->nSceneRoot || !process || r.hitActive || r.deathActive
			|| r.mountHold > 0 || r.dismountHold > 0 || !signals.controllerValid
			|| !signals.grounded || signals.airborne || !((PlayerCharacter*)rider)->IsThirdPerson()
			|| (data->idleAnim && !IsOurs(data->idleAnim->idleForm))
			|| (data->queuedIdleAnim && !IsOurs(data->queuedIdleAnim->idleForm))) {
			StopPat(r, rider, false, "interrupted");
			return false;
		}
		r.pat.elapsed += dt;
		if (r.pat.elapsed > (r.pat.requested ? 5.0f : 10.0f)) {
			StopPat(r, rider, false, "timeout");
			char message[80];
			Drivables::CornerMessage(Drivables::MountNoun::Expand("Couldn't finish petting. Try again when the {mount} is settled.",
				Drivables::s_cur->cfg.mountNoun, message));
			return false;
		}
		if (!r.pat.holstering) {
			if (signals.canRear && !signals.soloBusy) r.pat.settled += dt;
			else r.pat.settled = 0;
			if (r.pat.settled < 0.25f) return false;
			r.pat.holstering = true;
			if (process->IsWeaponOut() || process->GetWantsWeaponOut()) {
				ReleasePatIdle(data, true);
				rider->SetWantsWeaponOut(false);
				Log("horse pat: %08X native holster requested", r.horseRefID);
				return true;
			}
		}
		if (!r.pat.requested) {
			if (process->IsWeaponOut() || process->GetWantsWeaponOut()) {
				ReleasePatIdle(data, true);
				return true;
			}
			switch (process->GetCurrentAction()) {
			case kAnimAction_Equip_Weapon:
			case kAnimAction_Unequip_Weapon:
			case kAnimAction_Reload:
			case kAnimAction_ReloadLoopStart:
			case kAnimAction_ReloadLoopEnd:
			case kAnimAction_ReloadLoop:
				return true;
			default: break;
			}
			r.pat.requested = true;
			r.pat.elapsed = 0;
			if (!Request(r, data, kPat)) StopPat(r, rider, false, "request-failed");
			return true;
		}
		if (process->IsWeaponOut() || process->GetWantsWeaponOut()) {
			StopPat(r, rider, false, "weapon-drawn");
			return false;
		}
		BSAnimGroupSequence* sequence = FormSequence(data, s_forms[kPat]);
		if (SequenceActive(sequence)) {
			if (!r.pat.seen) {
				r.pat.seen = true;
				Log("horse pat: %08X stroke active", r.horseRefID);
			}
			Drivables::SetSequenceFrequency(sequence, 1.0f);
			float progress = sequence->lastScaledTime - sequence->beginKeyTime;
			if (std::isfinite(progress) && progress > r.pat.progress) r.pat.progress = progress;
			if (!r.pat.sounded && r.pat.progress >= 1.0f) {
				r.pat.sounded = true;
				Drivables::HorseReactions::Touch(r.horseRefID);
			}
			if (r.pat.progress >= kPatSeconds - 0.03f) {
				StopPat(r, rider, true, "completed");
				return false;
			}
			return true;
		}
		if (r.pat.seen) {
			StopPat(r, rider, r.pat.progress >= kPatSeconds - 0.3f, "finished");
			return false;
		}
		if (r.pat.elapsed > 1.5f) {
			StopPat(r, rider, false, "start-timeout");
			return false;
		}
		return true;
	}

	struct PairContinuation
	{
		Drivables::RideContinuation::Token rider;
		Drivables::RideContinuation::Token horse;
		Drivables::RideContinuation::PlayerToken ride;
		const void* riderRoot = nullptr;
		const void* riderManager = nullptr;
		const void* horseRoot = nullptr;
		const void* horseManager = nullptr;

		bool Current() const
		{
			return Drivables::RideContinuation::Current(rider)
				&& Drivables::RideContinuation::Current(horse)
				&& (!ride.selected || Drivables::RideContinuation::CurrentPlayer(ride))
				&& (!riderRoot || (rider.animation->nSceneRoot == riderRoot && rider.animation->controllerMngr == riderManager && !rider.animation->byte0CD && rider.animation->actor == rider.actor))
				&& (!horseRoot || (horse.animation->nSceneRoot == horseRoot && horse.animation->controllerMngr == horseManager && !horse.animation->byte0CD && horse.animation->actor == horse.actor));
		}
	};

	static PairContinuation CapturePair(AnimData* riderData, AnimData* horseData)
	{
		auto ride = Drivables::RideContinuation::CapturePlayer(horseData ? horseData->actor : nullptr);
		ride.selected = ride.selected && riderData && riderData->actor == PlayerCharacter::GetSingleton()
			&& horseData && horseData->actor && ride.vehicleID == horseData->actor->refID;
		return {
			Drivables::RideContinuation::Capture(riderData ? riderData->actor : nullptr, riderData),
			Drivables::RideContinuation::Capture(horseData ? horseData->actor : nullptr, horseData),
			ride,
			riderData ? riderData->nSceneRoot : nullptr, riderData ? riderData->controllerMngr : nullptr,
			horseData ? horseData->nSceneRoot : nullptr, horseData ? horseData->controllerMngr : nullptr};
	}

	static PairContinuation CapturePair(Actor* rider, TESObjectREFR* horse,
		AnimData* riderData = nullptr, AnimData* horseData = nullptr)
	{
		auto ride = Drivables::RideContinuation::CapturePlayer(horse);
		ride.selected = ride.selected && rider == PlayerCharacter::GetSingleton()
			&& horse && ride.vehicleID == horse->refID;
		return {
			Drivables::RideContinuation::Capture(rider, riderData),
			Drivables::RideContinuation::Capture(horse && horse->IsActor() ? (Actor*)horse : nullptr, horseData),
			ride,
			riderData ? riderData->nSceneRoot : nullptr, riderData ? riderData->controllerMngr : nullptr,
			horseData ? horseData->nSceneRoot : nullptr, horseData ? horseData->controllerMngr : nullptr};
	}

	static bool StopActionForms(AnimData* riderData, AnimData* horseData,
		UInt32 action, TESIdleForm* returnTo = nullptr)
	{
		if (action >= kActionCount) return true;
		auto continuation = CapturePair(riderData, horseData);
		//knvse's 0x4994f6 stop event can invalidate either member of the pair.
		if (FormOwned(riderData, s_actionRiderForms[action])
			|| (returnTo && riderData && !riderData->idleAnim && !riderData->queuedIdleAnim)) {
			if (action == kPivotLeft || action == kPivotRight) {
				if (!HorsePivotNative::Stop(riderData, s_actionRiderForms[action], returnTo)) return false;
			}
			else IdleCleanup::StopForm(riderData, s_actionRiderForms[action]);
			if (!continuation.Current()) return false;
		}
		if (FormOwned(horseData, s_actionHorseForms[action])) {
			if (action == kPivotLeft || action == kPivotRight) {
				if (!HorsePivotNative::Stop(horseData, s_actionHorseForms[action])) return false;
			}
			else IdleCleanup::StopForm(horseData, s_actionHorseForms[action]);
			if (!continuation.Current()) return false;
		}
		return true;
	}

	static void ClearHitState(Rider& r)
	{
		r.hitActive = false;
		r.hitClip = kNoHitClip;
		r.hitElapsed = 0;
		r.hitRetry = 0;
		r.hitHorseSeen = false;
		r.hitRiderSeen = false;
		r.hitBody = false;
	}

	static void SuspendRider(Rider& r)
	{
		EndReloadHold(r);
		auto continuation = Drivables::RideContinuation::Capture();
		HorseHoofContact::Clear(r.slot);
		HorseInertia::Clear(r.slot);
		if (!Drivables::RideContinuation::Current(continuation)) return;
		HorseMotion::Clear(r.slot);
		if (!Drivables::RideContinuation::Current(continuation)) return;
		HorseLife::Clear(r.slot);
		if (!Drivables::RideContinuation::Current(continuation)) return;
		HorseReins::Clear(r.slot);
		HorseReinHold::Clear(r.horseRefID);
		HorseSaddleGun::Clear(r.slot);
		r.reinsInHand = false;
		r.reinsFittedVisible = false;
		r.reinMask = 0;
		if (!Drivables::RideContinuation::Current(continuation)) return;
		r.suspended = true;
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.requests = 0;
		r.retry = 0;
		r.seenActive = false;
		r.poseEverActive = false;
		r.weaponTransition = false;
		r.swingHold = 0;
		r.pat = MountedPat();
		r.mountHold = 0;
		r.mountArmed = false;
		r.mountClipRunning = false;
		r.mountStall = 0;
		r.dismountHold = 0;
		r.lastTargetValid = false;
		r.carryVerify = false;
		r.carryPending = false;
		ClearHitState(r);
		ResetActionState(r);
		ForgetVisual(r);
	}

	static bool AiSceneReady(Rider& r, Actor* rider, TESObjectREFR* horse)
	{
		if (!StableAiPair(rider, horse)) {
			if (!r.suspended) {
				const char* riderFailure = nullptr;
				const char* horseFailure = "not-an-actor";
				StableActorAnimData(rider, &riderFailure);
				Actor* animal = horse && horse->IsActor() ? (Actor*)horse : nullptr;
				if (animal) StableActorAnimData(animal, &horseFailure);
				Log("%s: suspended rider %08X %s cell %08X stage %u process %u world %08X interior %u; horse %08X %s cell %08X stage %u process %u world %08X interior %u; same-cell %u",
					r.tag, rider ? rider->refID : r.riderRefID, riderFailure,
					rider && rider->parentCell ? rider->parentCell->refID : 0,
					rider && rider->parentCell ? rider->parentCell->loadingStage : 0xFFu,
					rider && rider->baseProcess ? rider->baseProcess->processLevel : 0xFFu,
					rider && rider->parentCell && rider->parentCell->worldSpace
						? rider->parentCell->worldSpace->refID : 0,
					rider && rider->parentCell && rider->parentCell->IsInterior() ? 1u : 0u,
					horse ? horse->refID : r.horseRefID, horseFailure,
					horse && horse->parentCell ? horse->parentCell->refID : 0,
					horse && horse->parentCell ? horse->parentCell->loadingStage : 0xFFu,
					animal && animal->baseProcess ? animal->baseProcess->processLevel : 0xFFu,
					horse && horse->parentCell && horse->parentCell->worldSpace
						? horse->parentCell->worldSpace->refID : 0,
					horse && horse->parentCell && horse->parentCell->IsInterior() ? 1u : 0u,
					rider && horse && rider->parentCell == horse->parentCell ? 1u : 0u);
			}
			SuspendRider(r);
			return false;
		}
		if (r.suspended) {
			AnimData* riderData = StableActorAnimData(rider);
			AnimData* horseData = StableActorAnimData((Actor*)horse);
			if (!riderData || !horseData) return false;
			auto continuation = CapturePair(riderData, horseData);
			if (IdleCleanup::Owns(riderData, IsOurs)) {
				IdleCleanup::Release(riderData, IsOurs);
				if (!continuation.Current()) return false;
			}
			if (IdleCleanup::Owns(horseData, IsHorseAction)) {
				IdleCleanup::Release(horseData, IsHorseAction);
				if (!continuation.Current()) return false;
			}
			r.slopeWritten = true;
			ResetHorseSlope(r);
			r.suspended = false;
			r.currentClip = kNoClip;
			r.current = nullptr;
			r.requests = 0;
			r.retry = 0;
			r.seenActive = false;
			Log("%s: resumed on stable rider and horse 3d", r.tag);
		}
		return true;
	}

	static bool StopHitForms(AnimData* riderData, AnimData* horseData,
		UInt32 clip)
	{
		if (clip >= kHitClipCount) return true;
		auto continuation = CapturePair(riderData, horseData);
		if (FormOwned(riderData, s_hitRiderForms[clip])) {
			IdleCleanup::StopForm(riderData, s_hitRiderForms[clip]);
			if (!continuation.Current()) return false;
		}
		if (FormOwned(horseData, s_hitHorseForms[clip])) {
			IdleCleanup::StopForm(horseData, s_hitHorseForms[clip]);
			if (!continuation.Current()) return false;
		}
		if (horseData && horseData->actor) {
			Drivables::HorseHitLayer::Stop(horseData->actor->refID, clip);
			if (!continuation.Current()) return false;
		}
		return true;
	}

	static Rider* MountedRider(UInt32 horseRefID)
	{
		if (!horseRefID) return nullptr;
		if (s_player.active && s_player.horseRefID == horseRefID) return &s_player;
		for (UInt32 i = 0; i < Drivables::kMaxAiSessions; ++i)
			if (s_ai[i].active && s_ai[i].horseRefID == horseRefID) return &s_ai[i];
		return nullptr;
	}

	static UInt8 SelectHitClip(Actor* horse, UInt32 sourceRefID)
	{
		static_assert(kHitClipCount == HorseHitDirection::kDirectionCount,
			"horse hit order differs from direction policy");
		TESForm* sourceForm = sourceRefID ? Drivables::LookupForm(sourceRefID) : nullptr;
		TESObjectREFR* source = sourceForm && sourceForm->GetIsReference()
			? (TESObjectREFR*)sourceForm : nullptr;
		bool fallbackRight = ((horse->refID ^ (GetTickCount() >> 5)) & 1) != 0;
		if (!source || source == horse)
			return (UInt8)(fallbackRight ? HorseHitDirection::kFrontRight
				: HorseHitDirection::kFrontLeft);
		return (UInt8)HorseHitDirection::Select(horse->rotation.z,
			source->position.x - horse->position.x,
			source->position.y - horse->position.y, fallbackRight);
	}

	static bool HitAvailable(UInt8 clip, bool pair)
	{
		return clip < kHitClipCount && s_hitHorseForms[clip]
			&& (!pair || s_hitRiderForms[clip]);
	}

	static void RequestHitPair(const Rider& r, AnimData* riderData,
		AnimData* horseData, UInt8 clip)
	{
		auto pair = CapturePair(riderData, horseData);
		UInt32 serial = r.actionSerial;
		auto* riderForm = s_hitRiderForms[clip];
		auto* horseForm = s_hitHorseForms[clip];
		if (!FormOwned(riderData, riderForm) && IdleQueue::Available(riderData, riderData->actor))
			riderData->PlayIdle(riderForm);
		if (!pair.Current() || r.actionSerial != serial || !r.hitActive || r.hitClip != clip) return;
		if (!r.hitBody && !FormOwned(horseData, horseForm) && IdleQueue::Available(horseData, horseData->actor))
			horseData->PlayIdle(horseForm);
		if (!pair.Current() || r.actionSerial != serial || !r.hitActive || r.hitClip != clip) return;
		Log("%s: paired %s requested, horse on the %s", r.tag, kHitEntries[clip].name,
			Drivables::HorseHitLayer::Name(r.hitBody));
	}

	static bool HorseWasMoving(Actor* horse);

	static bool BeginHitRider(Rider& r, Actor* rider, TESObjectREFR* horse,
		UInt8 clip)
	{
		if (r.hitActive || r.deathActive || r.mountHold > 0 || r.dismountHold > 0
			|| clip >= kHitClipCount || !HitAvailable(clip, true)) return false;
		AnimData* riderData = BodyAnimData(r, rider);
		AnimData* horseData = HorseAnimData(horse);
		if (!CanRequest(r, riderData) || !horseData || !horseData->nSceneRoot)
			return false;
		auto continuation = CapturePair(rider, horse, riderData, horseData);
		if (r.action.id < kActionCount
			&& (!StopActionForms(riderData, horseData, r.action.id) || !continuation.Current())) return false;
		if (IdleCleanup::Owns(riderData, IsOurs)) {
			IdleCleanup::Release(riderData, IsOurs);
			if (!continuation.Current()) return false;
		}
		if (IdleCleanup::Owns(horseData, IsHorseAction)) {
			IdleCleanup::Release(horseData, IsHorseAction);
			if (!continuation.Current()) return false;
		}
		ResetActionState(r);
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.seenActive = false;
		r.swingHold = 0;
		r.pat = MountedPat();
		r.hitActive = true;
		r.hitClip = clip;
		r.hitElapsed = 0;
		r.hitRetry = 0.1f;
		r.hitHorseSeen = false;
		r.hitRiderSeen = false;
		UInt32 serial = r.actionSerial;
		bool body = HorseWasMoving((Actor*)horse) && Drivables::HorseHitLayer::Begin(horse->refID, clip, 0);
		if (!continuation.Current() || r.actionSerial != serial || !r.hitActive || r.hitClip != clip) return true;
		r.hitBody = body;
		RequestHitPair(r, riderData, horseData, clip);
		return true;
	}

	static bool UpdateHitRider(Rider& r, Actor* rider, TESObjectREFR* horse,
		float dt)
	{
		if (!r.hitActive || r.hitClip >= kHitClipCount) return false;
		if (!rider || !horse || rider->refID != r.riderRefID
			|| horse->refID != r.horseRefID) {
			ClearHitState(r);
			return false;
		}
		r.hitElapsed += dt;
		AnimData* riderData = BodyAnimData(r, rider);
		AnimData* horseData = HorseAnimData(horse);
		TESIdleForm* riderForm = s_hitRiderForms[r.hitClip];
		TESIdleForm* horseForm = s_hitHorseForms[r.hitClip];
		BSAnimGroupSequence* riderSeq = FormSequence(riderData, riderForm);
		BSAnimGroupSequence* horseSeq = FormSequence(horseData, horseForm);
		if (SequenceActive(riderSeq)) r.hitRiderSeen = true;
		if (r.hitBody ? Drivables::HorseHitLayer::Playing(r.horseRefID) : SequenceActive(horseSeq))
			r.hitHorseSeen = true;
		//a full clip whose legs start moving hands the rest of the hit to the body layer
		if (!r.hitBody && r.hitHorseSeen && horseData && HorseWasMoving((Actor*)horse)) {
			float phase = SequenceActive(horseSeq) && std::isfinite(horseSeq->lastScaledTime)
				? horseSeq->lastScaledTime
				: r.hitElapsed;
			auto continuation = CapturePair(rider, horse, riderData, horseData);
			UInt32 serial = r.actionSerial;
			UInt8 clip = r.hitClip;
			bool body = Drivables::HorseHitLayer::Begin(r.horseRefID, clip, phase);
			if (!continuation.Current() || serial != r.actionSerial || !r.hitActive || r.hitClip != clip) return false;
			r.hitBody = body;
			if (r.hitBody) {
				IdleCleanup::StopForm(horseData, horseForm);
				if (!continuation.Current()) return false;
				Log("%s: paired %s legs moving, horse handed to the body layer at %.2fs", r.tag,
					kHitEntries[r.hitClip].name, phase);
			}
		}
		if (r.hitHorseSeen && r.hitRiderSeen
			&& r.hitElapsed < kHitEntries[r.hitClip].seconds) return true;
		if (r.hitElapsed <= 0.45f) {
			r.hitRetry -= dt;
			if (r.hitRetry <= 0 && riderData && horseData) {
				r.hitRetry = 0.1f;
				auto pair = CapturePair(riderData, horseData);
				UInt32 serial = r.actionSerial;
				RequestHitPair(r, riderData, horseData, r.hitClip);
				if (pair.Current() && r.actionSerial == serial && r.hitActive && r.hitBody)
					Drivables::HorseHitLayer::Begin(r.horseRefID, r.hitClip, r.hitElapsed);
			}
			return true;
		}
		bool failed = !r.hitHorseSeen || !r.hitRiderSeen;
		if (!failed && r.hitElapsed < kHitEntries[r.hitClip].seconds) return true;
		UInt8 clip = r.hitClip;
		bool body = r.hitBody;
		auto continuation = CapturePair(rider, horse, riderData, horseData);
		if (!StopHitForms(riderData, horseData, clip) || !continuation.Current()) return false;
		Log("%s: paired %s %s on the %s after %.2fs", r.tag, kHitEntries[clip].name,
			failed ? "failed" : "completed", Drivables::HorseHitLayer::Name(body), r.hitElapsed);
		ClearHitState(r);
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.seenActive = false;
		r.retry = 0;
		return false;
	}

	static bool BeginHorseHit(Actor* horse, UInt8 clip)
	{
		if (!horse || horse->GetDead() || clip >= kHitClipCount
			|| !HitAvailable(clip, false)) return false;
		for (UInt32 i = 0; i < kHitSlots; ++i)
			if (s_horseHits[i].refID == horse->refID) return false;
		AnimData* animData = HorseAnimData(horse);
		if (!animData || !animData->nSceneRoot) return false;
		bool moving = HorseWasMoving(horse);
		auto token = Drivables::RideContinuation::Capture(horse, animData);
		IdleCleanup::Release(animData, IsHorseAction);
		if (!Drivables::RideContinuation::Current(token) || !IdleQueue::Live(animData, horse)) return false;
		UInt32 slot = kHitSlots;
		for (UInt32 i = 0; i < kHitSlots; ++i)
			if (!s_horseHits[i].refID) { slot = i; break; }
		if (slot == kHitSlots) return false;
		s_horseHits[slot].refID = horse->refID;
		s_horseHits[slot].clip = clip;
		s_horseHits[slot].elapsed = 0;
		s_horseHits[slot].retry = 0.1f;
		s_horseHits[slot].seen = false;
		UInt32 refID = horse->refID;
		bool body = moving && Drivables::HorseHitLayer::Begin(refID, clip, 0);
		if (!Drivables::RideContinuation::Current(token) || s_horseHits[slot].refID != refID || s_horseHits[slot].clip != clip) return true;
		s_horseHits[slot].body = body;
		Log("horsemount: horse %08X begins %s on the %s", refID,
			kHitEntries[clip].name, Drivables::HorseHitLayer::Name(body));
		if (!body && IdleQueue::Available(animData, horse)) animData->PlayIdle(s_hitHorseForms[clip]);
		return true;
	}

	static void UpdateHorseHit(HorseHit& state, float dt)
	{
		if (!state.refID || state.clip >= kHitClipCount) return;
		TESForm* form = Drivables::LookupForm(state.refID);
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!horse || horse->IsDeleted() || !horse->parentCell || horse->GetDead()) {
			state = HorseHit();
			return;
		}
		state.elapsed += dt;
		AnimData* animData = HorseAnimData(horse);
		TESIdleForm* hitForm = s_hitHorseForms[state.clip];
		BSAnimGroupSequence* sequence = FormSequence(animData, hitForm);
		if (state.body ? Drivables::HorseHitLayer::Playing(state.refID) : SequenceActive(sequence))
			state.seen = true;
		if (!state.body && state.seen && animData && HorseWasMoving(horse)) {
			float phase = SequenceActive(sequence) && std::isfinite(sequence->lastScaledTime)
				? sequence->lastScaledTime
				: state.elapsed;
			UInt32 refID = state.refID;
			UInt8 clip = state.clip;
			auto token = Drivables::RideContinuation::Capture(horse, animData);
			bool body = Drivables::HorseHitLayer::Begin(refID, clip, phase);
			if (!Drivables::RideContinuation::Current(token) || state.refID != refID || state.clip != clip) return;
			state.body = body;
			if (body) {
				IdleCleanup::StopForm(animData, hitForm);
				if (!Drivables::RideContinuation::Current(token) || state.refID != refID || state.clip != clip) return;
				Log("horsemount: horse %08X %s legs moving, handed to the body layer at %.2fs",
					refID, kHitEntries[state.clip].name, phase);
			}
		}
		if (!state.seen && state.elapsed <= 0.45f) {
			state.retry -= dt;
			if (state.retry <= 0 && animData && state.body) {
				state.retry = 0.1f;
				Drivables::HorseHitLayer::Begin(state.refID, state.clip, state.elapsed);
			} else if (state.retry <= 0 && animData && !FormOwned(animData, hitForm)) {
				state.retry = 0.1f;
				if (IdleQueue::Available(animData, horse)) animData->PlayIdle(hitForm);
			}
			return;
		}
		bool failed = !state.seen;
		if (!failed && state.elapsed < kHitEntries[state.clip].seconds) return;
		Log("horsemount: horse %08X %s %s on the %s after %.2fs", state.refID,
			kHitEntries[state.clip].name, failed ? "failed" : "completed",
			Drivables::HorseHitLayer::Name(state.body), state.elapsed);
		auto finished = state;
		state = HorseHit();
		if (finished.body) Drivables::HorseHitLayer::Stop(finished.refID, finished.clip);
		else IdleCleanup::StopForm(animData, hitForm);
	}

	static bool SetDeathHold(UInt32 refID, bool held)
	{
		if (!refID) return false;
		if (!held) {
			for (UInt32 i = 0; i < kDeathSlots; ++i)
				InterlockedCompareExchange(&s_deathHolds[i], 0, (LONG)refID);
			return true;
		}
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if ((UInt32)InterlockedCompareExchange(&s_deathHolds[i], 0, 0) == refID)
				return true;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if (InterlockedCompareExchange(&s_deathHolds[i], (LONG)refID, 0) == 0)
				return true;
		return false;
	}

	static bool DeathAvailable(UInt8 clip, bool pair)
	{
		return clip < kDeathClipCount && s_deathHorseForms[clip]
			&& (!pair || s_deathRiderForms[clip]);
	}

	static UInt8 SelectDeathClip(UInt32 refID, bool moving, bool pair)
	{
		if (moving && DeathAvailable(kDeathGallop, pair)) return kDeathGallop;
		UInt32 start = (refID ^ (GetTickCount() >> 5)) & 3;
		for (UInt32 offset = 0; offset < 4; ++offset) {
			UInt8 clip = (UInt8)((start + offset) & 3);
			if (DeathAvailable(clip, pair)) return clip;
		}
		return DeathAvailable(kDeathGallop, pair) ? kDeathGallop : kNoDeathClip;
	}

	static bool IsMountedHorseRef(UInt32 refID)
	{
		if (!refID) return false;
		if (s_player.horseRefID == refID) return true;
		for (UInt32 i = 0; i < Drivables::kMaxAiSessions; ++i)
			if (s_ai[i].horseRefID == refID) return true;
		return false;
	}

	static bool AutonomousPriorityBusy(UInt32 refID)
	{
		if (Drivables::HorseFalls::Holds(refID)) return true;
		if (IsMountedHorseRef(refID)) return true;
		for (UInt32 i = 0; i < kHitSlots; ++i)
			if (s_horseHits[i].refID == refID) return true;
		for (UInt32 i = 0; i < kDeathSlots; ++i) {
			if (s_horseDeaths[i].refID == refID) return true;
			if ((UInt32)InterlockedCompareExchange(&s_deathHolds[i], 0, 0) == refID)
				return true;
		}
		return false;
	}

	static void RequestDeathPair(const Rider& r, AnimData* riderData,
		AnimData* horseData, UInt8 clip)
	{
		auto pair = CapturePair(riderData, horseData);
		UInt32 serial = r.actionSerial;
		auto* riderForm = s_deathRiderForms[clip];
		auto* horseForm = s_deathHorseForms[clip];
		if (!FormOwned(riderData, riderForm) && IdleQueue::Available(riderData, riderData->actor))
			riderData->PlayIdle(riderForm);
		if (!pair.Current() || r.actionSerial != serial || !r.deathActive || r.deathClip != clip) return;
		if (!FormOwned(horseData, horseForm) && IdleQueue::Available(horseData, horseData->actor))
			horseData->PlayIdle(horseForm);
		if (!pair.Current() || r.actionSerial != serial || !r.deathActive || r.deathClip != clip) return;
		Log("%s: paired %s requested", r.tag, kDeathEntries[clip].name);
	}

	static bool BeginDeathRider(Rider& r, Actor* rider, TESObjectREFR* horse,
		bool moving)
	{
		if (r.deathActive) return true;
		if (!r.active || !rider || !horse || rider->refID != r.riderRefID
			|| horse->refID != r.horseRefID) return false;
		if (!s_deathBuildAttempted) s_deathBuildOk = BuildDeathForms();
		if (!s_deathBuildOk) return false;
		UInt8 clip = SelectDeathClip(horse->refID, moving, true);
		AnimData* riderData = BodyAnimData(r, rider);
		AnimData* horseData = HorseAnimData(horse);
		if (clip >= kDeathClipCount || !CanRequest(r, riderData)
			|| !horseData || !horseData->nSceneRoot)
			return false;
		ResetHorseSlope(r);
		auto continuation = CapturePair(rider, horse, riderData, horseData);
		if (r.action.id < kActionCount
			&& (!StopActionForms(riderData, horseData, r.action.id) || !continuation.Current())) return false;
		if (r.hitActive) {
			if (!StopHitForms(riderData, horseData, r.hitClip) || !continuation.Current()) return false;
			ClearHitState(r);
		}
		if (IdleCleanup::Owns(riderData, IsOurs)) {
			IdleCleanup::Release(riderData, IsOurs);
			if (!continuation.Current()) return false;
		}
		if (IdleCleanup::Owns(horseData, IsHorseAction)) {
			IdleCleanup::Release(horseData, IsHorseAction);
			if (!continuation.Current()) return false;
		}
		if (!SetDeathHold(horse->refID, true)) return false;
		ResetActionState(r);
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.swingHold = 0;
		r.pat = MountedPat();
		r.deathActive = true;
		r.deathClip = clip;
		r.deathElapsed = 0;
		r.deathRetry = 0.1f;
		r.deathHorseSeen = false;
		r.deathRiderSeen = false;
		UInt32 serial = r.actionSerial;
		RequestDeathPair(r, riderData, horseData, clip);
		if (continuation.Current() && r.actionSerial == serial && r.deathActive && r.deathClip == clip)
			Log("%s: %s begins at %s speed", r.tag, kDeathEntries[clip].name,
				moving ? "moving" : "stationary");
		return true;
	}

	static bool UpdateDeathRider(Rider& r, Actor* rider, TESObjectREFR* horse,
		float dt)
	{
		if (!r.deathActive || r.deathClip >= kDeathClipCount) return false;
		if (!rider || !horse || rider->refID != r.riderRefID
			|| horse->refID != r.horseRefID) {
			SetDeathHold(r.horseRefID, false);
			r.deathActive = false;
			return false;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		r.deathElapsed += dt;
		AnimData* riderData = BodyAnimData(r, rider);
		AnimData* horseData = HorseAnimData(horse);
		TESIdleForm* riderForm = s_deathRiderForms[r.deathClip];
		TESIdleForm* horseForm = s_deathHorseForms[r.deathClip];
		BSAnimGroupSequence* riderSeq = FormSequence(riderData, riderForm);
		BSAnimGroupSequence* horseSeq = FormSequence(horseData, horseForm);
		if (SequenceActive(riderSeq)) r.deathRiderSeen = true;
		if (SequenceActive(horseSeq)) r.deathHorseSeen = true;
		if (r.deathHorseSeen && r.deathRiderSeen
			&& r.deathElapsed < kDeathEntries[r.deathClip].seconds) return true;
		if (r.deathElapsed <= 0.45f) {
			r.deathRetry -= dt;
			if (r.deathRetry <= 0 && riderData && horseData) {
				r.deathRetry = 0.1f;
				RequestDeathPair(r, riderData, horseData, r.deathClip);
			}
			return true;
		}
		float seconds = kDeathEntries[r.deathClip].seconds;
		bool failed = !r.deathHorseSeen || !r.deathRiderSeen;
		if (!failed && r.deathElapsed < seconds) return true;
		Log("%s: paired %s %s after %.2fs", r.tag,
			kDeathEntries[r.deathClip].name, failed ? "failed" : "completed",
			r.deathElapsed);
		SetDeathHold(r.horseRefID, false);
		r.deathActive = false;
		return false;
	}

	static bool HorseWasMoving(Actor* horse)
	{
		AnimData* animData = HorseAnimData(horse);
		BSAnimGroupSequence* movement = animData
			? animData->animSequence[AnimData::kSequence_Movement] : nullptr;
		if (!SequenceActive(movement)) return false;
		UInt32 group = animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF;
		return group != LivingMount::kIdleGroup;
	}

	static bool BeginHorseDeath(Actor* horse)
	{
		if (!horse || !horse->GetDead() || !horse->baseForm
			|| horse->baseForm->typeID != kFormType_TESCreature
			|| !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)
			|| IsMountedHorseRef(horse->refID)) return false;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if (s_horseDeaths[i].refID == horse->refID) return true;
		if (!s_deathBuildAttempted) s_deathBuildOk = BuildDeathForms();
		if (!s_deathBuildOk) return false;
		bool moving = HorseWasMoving(horse);
		UInt8 clip = SelectDeathClip(horse->refID, moving, false);
		AnimData* animData = HorseAnimData(horse);
		if (clip >= kDeathClipCount || !animData || !animData->nSceneRoot)
			return false;
		auto token = Drivables::RideContinuation::Capture(horse, animData);
		IdleCleanup::Release(animData, IsHorseAction);
		if (!Drivables::RideContinuation::Current(token) || !IdleQueue::Live(animData, horse)) return false;
		UInt32 slot = kDeathSlots;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if (!s_horseDeaths[i].refID) { slot = i; break; }
		if (slot == kDeathSlots || !SetDeathHold(horse->refID, true)) return false;
		s_horseDeaths[slot].refID = horse->refID;
		s_horseDeaths[slot].clip = clip;
		s_horseDeaths[slot].elapsed = 0;
		s_horseDeaths[slot].retry = 0.1f;
		s_horseDeaths[slot].seen = false;
		Log("horsemount: horse %08X begins %s at %s speed", horse->refID,
			kDeathEntries[clip].name, moving ? "moving" : "stationary");
		if (IdleQueue::Available(animData, horse)) animData->PlayIdle(s_deathHorseForms[clip]);
		return true;
	}

	static void UpdateHorseDeath(HorseDeath& state, float dt)
	{
		if (!state.refID || state.clip >= kDeathClipCount) return;
		TESForm* form = Drivables::LookupForm(state.refID);
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!horse || horse->IsDeleted() || !horse->parentCell) {
			SetDeathHold(state.refID, false);
			state = HorseDeath();
			return;
		}
		state.elapsed += dt;
		AnimData* animData = HorseAnimData(horse);
		TESIdleForm* deathForm = s_deathHorseForms[state.clip];
		BSAnimGroupSequence* sequence = FormSequence(animData, deathForm);
		if (SequenceActive(sequence)) state.seen = true;
		if (!state.seen && state.elapsed <= 0.45f) {
			state.retry -= dt;
			if (state.retry <= 0 && animData && !FormOwned(animData, deathForm)) {
				state.retry = 0.1f;
				if (IdleQueue::Available(animData, horse)) animData->PlayIdle(deathForm);
			}
			return;
		}
		bool failed = !state.seen;
		if (!failed && state.elapsed < kDeathEntries[state.clip].seconds) return;
		Log("horsemount: horse %08X %s %s after %.2fs", state.refID,
			kDeathEntries[state.clip].name, failed ? "failed" : "completed",
			state.elapsed);
		SetDeathHold(state.refID, false);
		state = HorseDeath();
		IdleCleanup::StopForm(animData, deathForm);
	}

	static bool RequestActionPair(const Rider& r, AnimData* riderData,
		AnimData* horseData, UInt32 action)
	{
		auto continuation = CapturePair(riderData, horseData);
		UInt32 horseID = r.horseRefID;
		UInt32 serial = r.actionSerial;
		if (!IdleQueue::Available(riderData, riderData->actor) || !IdleQueue::Available(horseData, horseData->actor)) return false;
		if (!IdleQueue::Playing(riderData, s_actionRiderForms[action]))
			riderData->PlayIdle(s_actionRiderForms[action]);
		if (!continuation.Current() || r.horseRefID != horseID
			|| r.action.id != action || r.actionSerial != serial) return false;
		if (!IdleQueue::Available(horseData, horseData->actor)) return false;
		if (!IdleQueue::Playing(horseData, s_actionHorseForms[action]))
			horseData->PlayIdle(s_actionHorseForms[action]);
		if (!continuation.Current() || r.horseRefID != horseID
			|| r.action.id != action || r.actionSerial != serial) return false;
		Log("%s: paired %s request %u horse %08X rider %08X", r.tag,
			kActions[action].name, r.actionPair.attempts,
			s_actionHorseForms[action]->refID, s_actionRiderForms[action]->refID);
		return true;
	}

	static void BeginActionStop(Rider& r, const char* reason)
	{
		r.jumpLaunchDue = false;
		if (r.actionStopping) return;
		r.actionStopping = true;
		r.actionStopReason = reason;
		r.actionStopElapsed = 0;
		r.actionStopRetry = 0.05f;
		r.actionClearFrames = 0;
	}

	static HorseRearJump::Window RearJumpWindow()
	{
		return { HorseRearJumpAssets::windowBegin, HorseRearJumpAssets::windowEnd,
			HorseRearJumpAssets::maximumPhaseDifference, HorseRearJumpAssets::maximumReleaseDelay };
	}

	static float OwnedPhase(AnimData* data, TESIdleForm* form)
	{
		auto* sequence = FormSequence(data, form);
		if (!SequenceActive(sequence)) return -1;
		float duration = sequence->endKeyTime - sequence->beginKeyTime;
		float elapsed = sequence->lastScaledTime - sequence->beginKeyTime;
		return std::isfinite(duration) && duration > 0 && std::isfinite(elapsed)
			&& elapsed >= 0 && elapsed <= duration ? elapsed / duration : -1;
	}

	static bool RearJumpSupported(const Rider& r, TESObjectREFR* horse)
	{
		if (!r.player || !r.rearJumpSafe || !HorseRearJumpAssets::assetReady
			|| !Drivables::s_cur->cfg.mountRearJump || !horse || !horse->IsActor()
			|| r.swingHold > 0 || r.mountHold > 0 || r.dismountHold > 0 || r.hitActive || r.deathActive
			|| !Drivables::HorseTravel::CurrentBinding(r.horseRefID, r.rearJumpGeneration)) return false;
		auto* actor = static_cast<Actor*>(horse);
		if (actor->IsDeleted() || actor->GetDisabled() || actor->GetDead()
			|| actor->GetHasKnockedState() || actor->inWater || !actor->baseProcess) return false;
		auto* controller = actor->baseProcess->GetCharacterController();
		return controller && controller->chrContext.hkState == hkpCharacterState::kState_OnGround;
	}

	static bool EmptyIdleSlots(AnimData* data)
	{
		return data && !data->idleAnim && !data->queuedIdleAnim;
	}

	static bool StartAction(Rider& r, Actor* rider, TESObjectREFR* horse,
		UInt8 action, bool grounded)
	{
		if (action >= kActionCount || !s_actionRiderForms[action]
			|| !s_actionHorseForms[action]) return false;
		if (!HorseAction::CanStart(r.action, action, kActions[action].spec,
			grounded))
			return false;
		AnimData* riderData = BodyAnimData(r, rider);
		AnimData* horseData = HorseAnimData(horse);
		if ((action == kPivotLeft || action == kPivotRight) && !HorsePivotNative::Ready(horseData)) return false;
		if (action == kRearJumpReady)
			r.rearJumpGeneration = Drivables::HorseTravel::CurrentGeneration();
		if ((action == kRearJumpReady || action == kRearJump)
			&& (!RearJumpSupported(r, horse) || !grounded)) return false;
		if (action == kRearJumpReady && (!EmptyIdleSlots(horseData) || !riderData
			|| (riderData->idleAnim && !IsSeatLoop(riderData->idleAnim->idleForm))
			|| (riderData->queuedIdleAnim && !IsSeatLoop(riderData->queuedIdleAnim->idleForm)))) return false;
		if (action == kRearJump
			&& (!EmptyIdleSlots(riderData) || !EmptyIdleSlots(horseData))) return false;
		if (!CanRequest(r, riderData) || !horseData || !horseData->nSceneRoot) {
			Log("%s: paired %s could not acquire both animation trees", r.tag,
				kActions[action].name);
			return false;
		}
		if (HorseAction::Active(r.action)) {
			if (r.actionStopping) return false;
			r.pendingAction = action;
			r.pendingGrounded = grounded;
			BeginActionStop(r, "interrupted");
			return true;
		}
		if (!HorseAction::Start(r.action, action, kActions[action].spec, grounded))
			return false;
		++r.actionSerial;
		s_lastActionName = kActions[action].name;
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.seenActive = false;
		bool fastJump = action == kJumpCanter || action == kJumpGallop || action == kJumpSprint;
		HorseAction::BeginPair(r.actionPair, fastJump ? 0.08f : 0.25f);
		if (!IdleQueue::Available(riderData, rider) || !IdleQueue::Available(horseData, (Actor*)horse)) {
			r.actionPair.attempts = 0;
			r.actionPair.retry = 0;
			return true;
		}
		return RequestActionPair(r, riderData, horseData, action);
	}

	static bool UpdateActionStop(Rider& r, Actor* rider, TESObjectREFR* horse,
		AnimData* riderData, AnimData* horseData, float dt)
	{
		UInt32 action = r.action.id;
		if (action >= kActionCount) {
			ResetActionState(r);
			return false;
		}
		TESIdleForm* riderForm = s_actionRiderForms[action];
		TESIdleForm* horseForm = s_actionHorseForms[action];
		bool pivot = action == kPivotLeft || action == kPivotRight;
		TESIdleForm* returnTo = pivot && (r.pendingAction == kActionCount
			|| r.pendingAction == kPivotLeft || r.pendingAction == kPivotRight) ? s_forms[kIdle] : nullptr;
		bool riderOwned = FormOwned(riderData, riderForm);
		bool horseOwned = FormOwned(horseData, horseForm);
		bool needsSeat = returnTo && riderData && !riderData->idleAnim && !riderData->queuedIdleAnim;
		r.actionStopElapsed += dt;
		r.actionStopRetry -= dt;
		if (riderOwned || horseOwned || (needsSeat && r.actionStopElapsed < IdleQueue::kPatience)) {
			r.actionClearFrames = 0;
			if (r.actionStopRetry <= 0) {
				auto continuation = CapturePair(rider, horse, riderData, horseData);
				UInt32 serial = r.actionSerial;
				r.actionStopRetry = 0.1f;
				if (!StopActionForms(riderData, horseData, action, returnTo) || !continuation.Current()
					|| r.action.id != action || r.actionSerial != serial || !r.actionStopping) return false;
				if (returnTo && FormOwned(riderData, returnTo) && r.current != returnTo) {
					r.gait.Bind(riderData);
					if (riderData->queuedIdleAnim && riderData->queuedIdleAnim->idleForm == returnTo)
						r.gait.queued = {riderData->queuedIdleAnim, returnTo};
					r.currentClip = kIdle;
					r.current = returnTo;
					r.requests = 1;
					r.retry = 0.25f;
					r.seenActive = false;
					r.carryPending = r.carryVerify = false;
					Log("%s: pivot release -> seated idle during native fade", r.tag);
				}
			}
			return true;
		}
		if ((action == kPivotLeft || action == kPivotRight)
			&& (HorsePivotNative::Active(horseData, false) || HorsePivotNative::Active(riderData, true))) {
			bool reversingPivot = (action == kPivotLeft && r.pendingAction == kPivotRight)
				|| (action == kPivotRight && r.pendingAction == kPivotLeft);
			if ((!reversingPivot && r.actionStopElapsed < IdleQueue::kPatience) || r.actionStopElapsed < 0.16f) {
				r.actionClearFrames = 0;
				return true;
			}
		}
		if (++r.actionClearFrames < 2) return true;
		Log("%s: paired %s ended (%s) at %.3fs, clear %.3fs", r.tag,
			kActions[action].name,
			r.actionStopReason ? r.actionStopReason : "stopped",
			r.action.elapsed, r.actionStopElapsed);
		UInt8 pending = r.pendingAction;
		bool pendingGrounded = r.pendingGrounded;
		if (pending == kRearJump) {
			pendingGrounded = RearJumpSupported(r, horse);
			if (!HorseRearJump::CanFinish(pendingGrounded,
				EmptyIdleSlots(riderData) && EmptyIdleSlots(horseData),
				r.actionStopElapsed, RearJumpWindow())) pending = kActionCount;
		}
		r.pendingAction = kActionCount;
		r.pendingGrounded = false;
		ClearCurrentActionState(r);
		if (!returnTo || r.current != returnTo || !FormOwned(riderData, returnTo)) {
			r.currentClip = kNoClip;
			r.current = nullptr;
			r.seenActive = false;
		}
		return pending < kActionCount
			&& StartAction(r, rider, horse, pending, pendingGrounded);
	}

	static bool UpdateAction(Rider& r, Actor* rider, TESObjectREFR* horse,
		bool grounded, bool airborne, bool controllerValid, float dt)
	{
		if (!HorseAction::Active(r.action) || r.action.id >= kActionCount)
			return false;
		UInt32 action = r.action.id;
		const ActionEntry& entry = kActions[action];
		AnimData* riderData = BodyAnimData(r, rider);
		AnimData* horseData = HorseAnimData(horse);
		if (r.actionStopping)
			return UpdateActionStop(r, rider, horse, riderData, horseData, dt);
		BSAnimGroupSequence* riderSeq = FormSequence(riderData,
			s_actionRiderForms[action]);
		BSAnimGroupSequence* animal = FormSequence(horseData,
			s_actionHorseForms[action]);
		bool riderPlaying = IdleQueue::Playing(riderData, s_actionRiderForms[action]);
		bool horsePlaying = IdleQueue::Playing(horseData, s_actionHorseForms[action]);
		if (r.player && (action == kPivotLeft || action == kPivotRight)) {
			HorsePivotTrace::Frame frame {
				HorsePivotTrace::Capture(horseData, s_actionHorseForms[action], horsePlaying),
				HorsePivotTrace::Capture(riderData, s_actionRiderForms[action], riderPlaying),
				r.action.elapsed, r.pivotRate
			};
			HorsePivotTrace::Observe(r.pivotTrace, frame, r.action.started);
		}
		if (riderPlaying) {
			r.poseEverActive = true;
		}
		float rate = action == kPivotLeft || action == kPivotRight ? r.pivotRate : 1.0f;
		if (r.player && r.actionLaunched && airborne && !grounded && controllerValid
			&& (action == kJumpCanter || action == kJumpGallop || action == kJumpSprint))
			rate = HorseAnimClock::JumpFlightRate(animal, riderSeq, r.action.elapsed - entry.launchTime);
		if (riderPlaying) Drivables::SetSequenceFrequency(riderSeq, entry.riderFrequency * rate);
		if (horsePlaying) Drivables::SetSequenceFrequency(animal, entry.spec.frequency * rate);
		if (!controllerValid) {
			BeginActionStop(r, "controller missing");
			return true;
		}
		if ((action == kRearJumpReady || (action == kRearJump && !r.actionLaunched))
			&& !RearJumpSupported(r, horse)) {
			BeginActionStop(r, "rear jump support lost");
			return true;
		}
		if (!r.action.started) {
			bool fastJump = action == kJumpCanter || action == kJumpGallop || action == kJumpSprint;
			HorseAction::PairResult pair = HorseAction::StepPair(r.actionPair,
				horsePlaying, riderPlaying, dt, fastJump ? 0.08f : 0.25f, fastJump ? 13u : 4u,
				!IdleQueue::Available(riderData, rider) || !IdleQueue::Available(horseData, (Actor*)horse));
			if (pair == HorseAction::kPairRequest) {
				if (!CanRequest(r, riderData) || !horseData || !horseData->nSceneRoot) {
					BeginActionStop(r, "animation tree lost");
					return true;
				}
				if (!RequestActionPair(r, riderData, horseData, action)) return true;
				Log("%s: paired %s resync from a shared request", r.tag,
					entry.name);
				return true;
			}
			if (pair == HorseAction::kPairTimeout) {
				BeginActionStop(r, "start timeout");
				return true;
			}
			if (pair != HorseAction::kPairReady) return true;
		}
		bool wasStarted = r.action.started;
		HorseAction::Result result = HorseAction::Step(r.action, entry.spec,
			horsePlaying, riderPlaying, grounded, airborne, dt);
		if (!wasStarted && r.action.started) {
			float gatherTrim = action == kJumpCanter ? 0.32f
				: action == kJumpGallop              ? 0.22f
				: action == kJumpSprint              ? 0.25f
													 : 0.0f;
			if (gatherTrim > 0 && horseData && riderData) {
				HorseAnimClock::SeedJump(animal, gatherTrim, horseData->timePassed);
				HorseAnimClock::SeedJump(riderSeq, gatherTrim, riderData->timePassed);
			}
			Log("%s: paired %s active after %.3fs horse %p/%u/%s rider %p/%u/%s", r.tag,
				entry.name, r.actionPair.elapsed, animal, animal ? animal->state : 0xFFFFFFFFu,
				animal && animal->sequenceName ? animal->sequenceName : "none",
				riderSeq, riderSeq ? riderSeq->state : 0xFFFFFFFFu,
				riderSeq && riderSeq->sequenceName ? riderSeq->sequenceName : "none");
		}
		if (!wasStarted && r.action.started && IsRearAction(action))
			Drivables::HorseVoice::Reserve(r.horseRefID, Drivables::HorseVoice::Alarm, 2.5f);
		if (!wasStarted && r.action.started && IsRearAction(action)) {
			auto continuation = CapturePair(rider, horse, riderData, horseData);
			bool voiced = Drivables::PlayCreatureSound(horse,
				Drivables::kCreatureSound_Auxiliary1, !r.player, true);
			if (!continuation.Current()) return true;
			if (!voiced) {
				Drivables::PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\hap_horse\\rear\\");
				if (!continuation.Current()) return true;
			}
		}
		if (result == HorseAction::kComplete || result == HorseAction::kAbort) {
			BeginActionStop(r,
				result == HorseAction::kComplete ? "complete" : "aborted");
			return true;
		}
		bool launch = r.action.elapsed >= entry.launchTime;
		if (action == kRearJump)
			launch = HorseRearJump::Takeoff(horsePlaying && riderPlaying, RearJumpSupported(r, horse),
				OwnedPhase(horseData, s_actionHorseForms[action]) * entry.spec.duration,
				OwnedPhase(riderData, s_actionRiderForms[action]) * entry.spec.duration,
				entry.launchTime, HorseRearJumpAssets::maximumPhaseDifference * HorseRearJumpAssets::readyDuration);
		if (r.action.started && !r.actionLaunched && entry.launchTime > 0 && launch) {
			r.actionLaunched = true;
			r.jumpLaunchDue = true;
			Log("%s: paired %s leaves the ground at %.3fs", r.tag, entry.name,
				r.action.elapsed);
		}
		return true;
	}

	static bool BeginRider(Rider& r, Actor* rider, TESObjectREFR* horse, bool animateMount)
	{
		if ((r.active || r.horseRefID) && !EndRider(r, rider)) return false;
		if (!rider || !horse) return false;
		UInt32 horseID = horse->refID, riderID = rider->refID;
		if (Drivables::LookupForm(horseID) != horse || Drivables::LookupForm(riderID) != rider) return false;
		r.riderRefID = rider->refID;
		r.horseRefID = horse->refID;
		Drivables::SetLivingMountRootMotionRef(r.slot, r.horseRefID);
		if (!Drivables::s_cur->cfg.mountRiderAnim) {
			Drivables::HorseStandingGround::Release(horseID);
			return false;
		}
		if (!s_buildAttempted) s_buildOk = BuildForms();
		if (!s_buildOk) {
			Log("%s: rider animation unavailable, ride continues without it", r.tag);
			Drivables::HorseStandingGround::Release(horseID);
			return false;
		}
		r.gait = {};
		r.desiredClip = kIdle;
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.requests = 0;
		r.retry = 0;
		r.slotLog = 0;
		r.seenActive = false;
		r.poseEverActive = false;
		r.suspended = false;
		r.weaponTransition = false;
		EndReloadHold(r);
		r.swingHold = 0;
		r.pat = MountedPat();
		r.mountHold = 0;
		r.dismountHold = 0;
		r.dismountClip = kNoClip;
		r.mountClip = r.fromRight && s_forms[kMountRight] ? kMountRight : kMountLeft;
		//a restored ride starts seated; a fresh entry's timer runs only while climbing.
		r.mountArmed = false;
		r.mountArmSeconds = 0;
		r.mountClipRunning = false;
		r.mountStall = 0;
		r.mountHold = animateMount && s_forms[r.mountClip] ? kMountSeconds - kMountHandover : 0;
		if (r.mountHold > 0) {
			r.desiredClip = r.mountClip;
			Log("%s: %s climbs into the seat over %.2fs", r.tag, kEntries[r.mountClip].name,
				kMountSeconds);
		}
		else if (!animateMount) Log("%s: restoring seated pose, climb skipped", r.tag);
		r.animDataMissingLogged = false;
		r.sceneRootMissingLogged = false;
		r.lastPOV = -1;
		r.rearKeyDown = false;
		r.rearKeySampled = false;
		r.idleSeconds = 0;
		r.saddleBiasKnown = false;
		r.saddleFollow = false;
		r.saddleBias = 0;
		r.saddleBindKnown = false;
		r.anomalyFrames = 0;
		r.slopeLogCount = 0;
		r.groundLogCount = 0;
		r.slopeLogWait = 0;
		r.foreignPivotLogged = false;
		r.lastTargetValid = false;
		r.driftFrames = 0;
		r.deathActive = false;
		r.deathClip = kNoDeathClip;
		r.deathElapsed = 0;
		r.deathRetry = 0;
		r.deathHorseSeen = false;
		r.deathRiderSeen = false;
		ClearHitState(r);
		ResetActionState(r);
		ResetVisual(r, rider);
		Drivables::HorseStandingGround::Pose standing;
		if (Drivables::HorseStandingGround::Take(horseID, standing)) {
			r.slope.pitch = r.slope.target = standing.pitch;
			r.slope.height = r.slope.targetHeight = standing.height;
			r.slopeRoll = standing.roll;
			r.slopeRoot = (UInt32)standing.root;
			r.slopeCell = horse->parentCell ? horse->parentCell->refID : 0;
			r.slopeWritten = true;
			Log("%s: standing terrain retained for mount pitch %.1f roll %.1f height %.1f",
				r.tag, standing.pitch * 57.2957795f, standing.roll * 57.2957795f, standing.height);
		}
		else Drivables::HorseStandingGround::Release(horseID);
		r.active = true;
		if (r.player) InterlockedExchange(&s_activeSnapshot, 1);
		Log("%s: begin %s %08X horse %08X", r.tag, r.player ? "player" : "rider",
			r.riderRefID, r.horseRefID);
		return true;
	}

	static void UpdateRider(Rider& r, Actor* rider, TESObjectREFR* horse,
		const Signals& signals, float dt)
	{
		if (!r.active) return;
		if (!rider || !horse || rider->refID != r.riderRefID || horse->refID != r.horseRefID) {
			Log("%s: mounted references changed, ending rider animation", r.tag);
			EndRider(r, rider);
			return;
		}
		auto continuation = CapturePair(rider, horse);
		if (!r.player) {
			bool ready = AiSceneReady(r, rider, horse);
			if (!continuation.Current() || !ready) return;
		}
		if (r.deathActive) return;
		if (!Drivables::s_cur->cfg.mountRiderAnim) {
			EndRider(r, rider);
			return;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		if (r.hitActive && r.pat.active) {
			StopPat(r, rider, false, "hit");
			if (!continuation.Current()) return;
		}
		if (r.hitActive) {
			bool active = UpdateHitRider(r, rider, horse, dt);
			if (!continuation.Current() || active) return;
		}
		bool pat = UpdatePat(r, rider, horse, signals, dt);
		if (!continuation.Current() || pat) return;
		r.rearJumpSafe = signals.rearJumpSafe;
		bool rearHandoff = HorseRearJump::Press(r.rearJump, signals.jumpHeld,
			r.action.id == kRearJumpReady && r.action.started && !r.actionStopping,
			RearJumpSupported(r, horse),
			OwnedPhase(HorseAnimData(horse), s_actionHorseForms[kRearJumpReady]),
			OwnedPhase(BodyAnimData(r, rider), s_actionRiderForms[kRearJumpReady]), RearJumpWindow());
		if (rearHandoff) {
			r.pendingAction = kRearJump;
			r.pendingGrounded = true;
			BeginActionStop(r, "rear jump");
			r.actionStopRetry = 0;
		}
		bool rearPressed = false;
		if (!r.rearKeySampled) {
			r.rearKeySampled = true;
			r.rearKeyDown = signals.rear;
		}
		else {
			rearPressed = signals.rear && !r.rearKeyDown;
			r.rearKeyDown = signals.rear;
		}
		if (signals.jumpTakeoff && !signals.soloBusy) {
			if (StartAction(r, rider, horse, JumpActionForGroup(signals.animationGroup), signals.grounded)
				|| !continuation.Current()) return;
		}
		UInt8 rearAction = RearActionForSide(signals.rearSide);
		if (r.player && signals.manualRear && rearAction == kRear
			&& Drivables::s_cur->cfg.mountRearJump && HorseRearJumpAssets::assetReady
			&& s_actionRiderForms[kRearJumpReady] && s_actionHorseForms[kRearJumpReady]
			&& s_actionRiderForms[kRearJump] && s_actionHorseForms[kRearJump])
			rearAction = kRearJumpReady;
		if (rearPressed && signals.canRear && !signals.soloBusy) {
			bool started = StartAction(r, rider, horse, rearAction, signals.grounded);
			if (!continuation.Current()) return;
			if (started) {
				if (r.player) Drivables::Hints::Used("horse.rear");
				return;
			}
		}
		float pivot = std::isfinite(signals.pivot) ? signals.pivot : 0;
		bool pivoting = HorseAction::Active(r.action)
			&& (r.action.id == kPivotLeft || r.action.id == kPivotRight);
		constexpr float kPivotRelease = 0.05f;
		float pivotStart = r.player ? kPivotRelease : 0.1f;
		UInt8 wantedPivot = pivot < -pivotStart ? kPivotLeft
			: pivot > pivotStart                ? kPivotRight
												: kActionCount;
		//a fading pivot needs fresh turn intent before it can be queued again
		if (pivoting && !r.actionStopping
			&& ((r.action.id == kPivotLeft && pivot < -kPivotRelease)
				|| (r.action.id == kPivotRight && pivot > kPivotRelease)))
			wantedPivot = r.action.id;
		if (!signals.controllerValid || signals.locomotionRequested
			|| signals.soloBusy || !signals.grounded || signals.airborne)
			wantedPivot = kActionCount;
		if (pivoting) {
			if (!r.actionStopping && wantedPivot != r.action.id)
				BeginActionStop(r, wantedPivot == kActionCount ? "released" : "reversed");
			if (r.actionStopping && (r.pendingAction == kActionCount
				|| r.pendingAction == kPivotLeft || r.pendingAction == kPivotRight)) {
				r.pendingAction = wantedPivot;
				r.pendingGrounded = signals.grounded;
			}
			if (!r.actionStopping || wantedPivot < kActionCount)
				r.pivotRate = std::fmax(0.35f, std::fmin(1.0f, std::fabs(pivot)));
		}
		else if (wantedPivot != kActionCount && signals.canRear
			&& !HorseAction::Active(r.action)) {
			r.pivotRate = std::fmin(1.0f, std::fabs(pivot));
			StartAction(r, rider, horse, wantedPivot, signals.grounded);
			if (!continuation.Current()) return;
		}
		bool action = UpdateAction(r, rider, horse, signals.grounded, signals.airborne,
			signals.controllerValid, rearHandoff ? 0 : dt);
		if (!continuation.Current()) return;
		if (action) {
			r.idleSeconds = 0;
			return;
		}
		if (signals.animationGroup == LivingMount::kIdleGroup) r.idleSeconds += dt;
		else r.idleSeconds = 0;
		//the mount clip climbs into the seat from the ground beside the horse and
		//ends in the seat pose, so the gait takes over from it without a step
		//the arm outlives a holster or a horse still settling, a climb that never got
		//its reveal is dropped after a few seconds rather than played mid ride
		if (r.mountArmed) {
			r.mountArmSeconds += dt;
			if (r.mountArmSeconds > 4.0f) {
				r.mountArmed = false;
				Log("%s: mount clip dropped, body never shown in time", r.tag);
			}
		}
		//a climb that leaves the special idle or does not animate within its own length has ended
		if (r.mountHold > 0) {
			AnimData* climbData = BodyAnimData(r, rider);
			bool asked = r.currentClip == r.mountClip;
			BSAnimGroupSequence* climb = asked ? RiderSequence(r, climbData) : nullptr;
			if (climb && climb->state == NiControllerSequence::kState_Animating) {
				r.mountClipRunning = true;
				r.mountHold -= dt;
			} else if (r.mountClipRunning) {
				if (!SequenceActive(climb)) r.mountHold = 0;
			} else if (bool left = asked && r.seenActive && !SequenceActive(climb);
				left || (r.mountStall += dt) >= kMountSeconds) {
				TESIdleForm* idle = climbData && climbData->idleAnim ? climbData->idleAnim->idleForm : nullptr;
				Log("%s: %s %s after %.2fs, seq %p state %u weight %.2f blend %.3f-%.3f clock %.3f, idle %08X (%s)",
					r.tag, kEntries[r.mountClip].name,
					left ? "left the special idle before animating" : "never animated",
					r.mountStall, climb, climb ? climb->state : 0xFFFFFFFFu, climb ? climb->weight : 0,
					climb ? climb->startTime : 0, climb ? climb->endTime : 0,
					climbData ? climbData->timePassed : 0, idle ? idle->refID : 0,
					idle && idle->anim.nifPath.m_data ? idle->anim.nifPath.m_data : "none");
				r.mountHold = 0;
			}
		}
		if (r.mountHold > 0) r.desiredClip = r.mountClip;
		else if (r.dismountHold > 0) {
			r.dismountHold -= dt;
			r.desiredClip = r.dismountClip;
		}
		else {
			unsigned group = signals.animationGroup;
			if (Drivables::s_cur->cfg.mountContinuousCanter && Drivables::s_cur->cfg.mountRiderPhaseCarry
				&& HorseMotion::Prepared((Actor*)horse, HorseMotion::GaitForGroup(group))) group = HorseMotion::StraightGroup(group);
			r.desiredClip = ClipForGroup(group);
			if (HorseRearJumpAssets::swimAssetsReady
				&& (signals.swimClip == kSoloSwimIdle || signals.swimClip == kSoloSwimForward)
				&& SequenceActive(FormSequence(HorseAnimData(horse), s_soloForms[signals.swimClip]))) {
				UInt8 swim = signals.swimClip == kSoloSwimForward ? kSwimForward : kSwimIdle;
				if (s_forms[swim]) r.desiredClip = swim;
			}
		}

		AnimData* animData = BodyAnimData(r, rider);
		if (r.gait.Bind(animData)) {
			r.requests = 0;
			r.retry = 0;
			r.seenActive = r.poseEverActive = false;
		}
		if (!IdleQueue::Live(animData, rider) || !r.gait.Observe(animData, dt)) return;
		if (r.currentClip != r.desiredClip && r.currentClip < kClipCount && IsBoardingClip(r.currentClip)
			&& r.gait.queued.Matches(animData->queuedIdleAnim) && r.gait.queued.form == r.current) {
			r.gait.Withdraw(animData);
			return;
		}
		if (r.player && r.swingReleasing && r.swingHold > 0) {
			auto pair = CapturePair(rider, horse, animData, HorseAnimData(horse));
			auto continuation = Drivables::RideContinuation::Capture(rider, animData);
			auto ride = Drivables::RideContinuation::CapturePlayer(horse);
			UInt32 serial = r.swingSerial;
			ReleaseSwing(serial);
			if (!Drivables::RideContinuation::Current(continuation)
				|| !Drivables::RideContinuation::CurrentPlayer(ride)
				|| !pair.Current() || r.swingSerial != serial) return;
			ReadSwing(serial);
		}
		if (r.swingHold > 0) return;
		if ((r.desiredClip == kSwimIdle || r.desiredClip == kSwimForward) && animData
			&& ((animData->idleAnim && !IsOurs(animData->idleAnim->idleForm))
				|| (animData->queuedIdleAnim && !IsOurs(animData->queuedIdleAnim->idleForm)))) return;
		//the mounted gun layer owns the unresolved draw state because the special idle
		//prevents IsWeaponOut from converging; ordinary transitions and swaps still yield
		BaseProcess* process = rider->baseProcess;
		bool mountedGun = r.player && Drivables::DriveByArmed((PlayerCharacter*)rider)
			&& process && !HorseGunPose::WeaponChangeQueued(process);
		bool weaponTransition = (r.player && Drivables::MountedMelee::Active()) || (process && !mountedGun
			&& process->GetWantsWeaponOut() != process->IsWeaponOut());
		if (weaponTransition && !r.player && process) {
			//npc packages can keep draw intent set while the seat idle owns the body
			SInt16 action = process->GetCurrentAction();
			weaponTransition = action == kAnimAction_Equip_Weapon || action == kAnimAction_Unequip_Weapon;
		}
		if (weaponTransition) {
			if (!r.weaponTransition) Log("%s: weapon transition, seat idle yields", r.tag);
			r.weaponTransition = true;
			return;
		}
		if (r.weaponTransition) {
			r.weaponTransition = false;
			r.seenActive = false;
			r.retry = 0;
			Log("%s: weapon transition done, seat idle resumes", r.tag);
		}
		//a loop reload loads no shell until its start clip finishes, a seat idle request cancels it
		if (r.player && process && NativeReloadAction(process->GetCurrentAction())) {
			if (!r.reloadHold && !r.reloadSeat) {
				BSAnimGroupSequence* seat = FormSequence(animData, r.current);
				if (seat) InterlockedIncrement((volatile LONG*)&seat->m_uiRefCount);
				r.reloadSeat = seat;
				r.reloadSeatTime = seat ? AdvanceSeatTime(seat, seat->lastScaledTime, 0) : 0;
				s_reloadSeatLogFrame = 0;
				Log("%s: native reload, seat idle yields, %s held", r.tag, seat ? "seat clip" : "no seat clip");
			} else if (r.reloadSeat) r.reloadSeatTime = AdvanceSeatTime(r.reloadSeat, r.reloadSeatTime, dt);
			r.reloadHold = true;
			return;
		}
		if (r.reloadHold) {
			r.reloadHold = false;
			r.reloadRelease = 0;
			r.seenActive = false;
			r.retry = 0;
			Log("%s: native reload done, seat idle resumes", r.tag);
		}
		//the legs stay on the held clip until the returning seat idle has fully eased in
		if (r.reloadSeat) {
			BSAnimGroupSequence* seat = FormSequence(animData, r.current);
			r.reloadSeatTime = AdvanceSeatTime(r.reloadSeat, r.reloadSeatTime, dt);
			r.reloadRelease += dt;
			bool back = seat && seat->state == NiControllerSequence::kState_Animating;
			if (back || r.reloadRelease > kReloadSeatReleaseMax) {
				Log("%s: reload seat hold released after %.2fs, %s", r.tag, r.reloadRelease, back ? "seat idle animating" : "timed out");
				EndReloadHold(r);
			}
		}
		if (r.currentClip != r.desiredClip) {
			Request(r, animData, r.desiredClip);
			return;
		}
		if (!r.current) {
			Request(r, animData, r.desiredClip);
			return;
		}
		BSAnimGroupSequence* sequence = RiderSequence(r, animData);
		bool playingOurs = IdleQueue::Playing(animData, r.current);
		if (playingOurs) {
			if (!r.seenActive) {
				r.seenActive = true;
				r.poseEverActive = true;
#if DRIVABLES_BUILD_MODE == 0
				if (r.player && r.currentClip == r.dismountClip)
					Drivables::HorseExitLeanTrace::Clip(kEntries[r.currentClip].file);
#endif
				Log("%s: %s active after %u request(s), seq %p/%u/%s", r.tag,
					kEntries[r.currentClip].name, r.requests, sequence,
					sequence->state, sequence->sequenceName);
				r.carryPending = r.currentClip == kSwimIdle || r.currentClip == kSwimForward
					|| (r.currentClip != kIdle && kEntries[r.currentClip].loop
						&& !LivingMount::IsAirGroup(signals.animationGroup)
						&& Drivables::s_cur->cfg.mountRiderPhaseCarry);
				r.carryVerify = false;
			}
			r.retry = 0;
			bool swim = r.currentClip == kSwimIdle || r.currentClip == kSwimForward;
			SetSequenceFrequency(r, animData, swim ? signals.swimFrequency : signals.animationFrequency);
			if (r.carryPending || r.carryVerify) {
				AnimData* horseData = HorseAnimData(horse);
				BSAnimGroupSequence* horseSeq = horseData
					? horseData->animSequence[AnimData::kSequence_Movement] : nullptr;
				if (swim)
					horseSeq = FormSequence(horseData, s_soloForms[r.currentClip == kSwimForward
						? kSoloSwimForward : kSoloSwimIdle]);
				UpdateGaitPhase(r, sequence, horseSeq);
			}
			return;
		}
		if (r.seenActive && !kEntries[r.currentClip].loop) return;

		r.seenActive = false;
		r.slotLog -= dt;
		if (r.slotLog <= 0) {
			r.slotLog = 2.0f;
			TESIdleForm* other = animData && animData->idleAnim
				? animData->idleAnim->idleForm : nullptr;
			BSAnimGroupSequence* slot = animData && animData->idleAnim
				? animData->idleAnim->agSequence : nullptr;
			Log("%s: rider slot %s, holder %08X (%s), idle seq %p/%u/%s", r.tag,
				other ? "taken" : "empty", other ? other->refID : 0,
				other && other->anim.nifPath.m_data ? other->anim.nifPath.m_data : "none",
				slot, slot ? slot->state : 0xFFFFFFFFu,
				slot && slot->sequenceName ? slot->sequenceName : "none");
		}
		if ((!r.poseEverActive && r.requests >= 4) || !r.gait.Ready(animData, rider)) return;
		r.retry -= dt;
		if (r.retry > 0 || !CanRequest(r, animData)) return;
		++r.requests;
		r.retry = r.poseEverActive ? 0.1f : 0.25f;
		r.gait.Submit(animData, r.current);
	}

	bool RequestSwing(PlayerCharacter* pc, uint32_t serial, bool left, bool backward)
	{
		Rider& r = s_player;
		if (!serial || !r.active || !pc || r.swingHold > 0 || HorseAction::Active(r.action)) return false;
		UInt8 clip = left ? (backward ? kSwordLeftBackward : kSwordLeftForward)
			: (backward ? kSwordRightBackward : kSwordRightForward);
		if (!s_forms[clip]) return false;
		TESForm* horseForm = Drivables::LookupForm(r.horseRefID);
		if (!horseForm || !horseForm->IsActor()) return false;
		auto continuation = CapturePair(pc, static_cast<Actor*>(horseForm));
		auto ride = Drivables::RideContinuation::CapturePlayer(static_cast<Actor*>(horseForm));
		if (!Request(r, BodyAnimData(r, pc), clip)) return false;
		if (!continuation.Current() || !Drivables::RideContinuation::CurrentPlayer(ride)) return false;
		r.swingHold = 1;
		r.swingSerial = serial;
		r.swingReleasing = r.swingReleased = r.swingObserved = false;
		return true;
	}

	Drivables::MountedMelee::PoseStatus ReadSwing(uint32_t serial)
	{
		using namespace Drivables::MountedMelee;
		Rider& r = s_player;
		PoseStatus result;
		result.serial = serial;
		if (!serial || r.swingSerial != serial) return result;
		if (r.swingReleased) { result.state = PoseState::Released; return result; }
		if (!r.active || r.swingHold <= 0) return result;
		auto* pc = PlayerCharacter::GetSingleton();
		AnimData* data = pc ? BodyAnimData(r, pc) : nullptr;
		if (!data || r.currentClip < kSwordRightForward || r.currentClip > kSwordLeftBackward)
			return result;
		if (r.swingReleasing) {
			result.state = PoseState::Releasing;
			if (!FormOwned(data, r.current)) {
				r.swingHold = 0;
				r.swingReleased = true;
				r.current = nullptr;
				r.currentClip = kNoClip;
				r.seenActive = false;
				result.state = PoseState::Released;
			}
			return result;
		}
		auto* sequence = RiderSequence(r, data);
		bool finished = sequence && r.swingObserved && std::isfinite(sequence->lastScaledTime)
			&& sequence->lastScaledTime >= sequence->endKeyTime - 0.001f;
		if (!SequenceActive(sequence) && !finished) {
			result.state = r.swingObserved ? PoseState::Lost : PoseState::Pending;
			return result;
		}
		r.swingObserved = true;
		result.state = PoseState::Playing;
		result.sequenceEpoch = reinterpret_cast<uintptr_t>(sequence);
		result.elapsed = sequence->lastScaledTime - sequence->beginKeyTime;
		result.duration = sequence->endKeyTime - sequence->beginKeyTime;
		//the shipped sword clips have no strike key; retain their existing 0.4s contact.
		result.strikeTime = 0.4f;
		return result;
	}

	void ReleaseSwing(uint32_t serial)
	{
		Rider& r = s_player;
		if (!serial || r.swingSerial != serial || r.swingReleased || r.swingHold <= 0) return;
		if (r.currentClip < kSwordRightForward || r.currentClip > kSwordLeftBackward) return;
		auto* pc = PlayerCharacter::GetSingleton();
		AnimData* data = pc ? BodyAnimData(r, pc) : nullptr;
		r.swingReleasing = true;
		IdleCleanup::StopForm(data, r.current);
	}

	const Drivables::MountedMelee::PoseAdapter& SwingAdapter()
	{
		static const Drivables::MountedMelee::PoseAdapter adapter{RequestSwing, ReadSwing, ReleaseSwing};
		return adapter;
	}

	bool SwingActive()
	{
		return s_player.active && s_player.swingHold > 0;
	}

	unsigned TetherIdleCount()
	{
		return kTetherClipCount;
	}

	float TetherIdleSeconds(unsigned variation)
	{
		return kTetherSeconds[variation % kTetherClipCount];
	}

	float FeedIdleSeconds()
	{
		return kTetherSeconds[kTetherEat];
	}

	static bool BuildSoloForms()
	{
		s_soloBuildAttempted = true;
		TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
		if (!source || source->typeID != kFormType_TESIdleForm) {
			Log("horsemount: solo idle template missing");
			return false;
		}
		//a clip missing from the pack only loses itself, the rest still play
		char path[512];
		UInt32 built = 0;
		for (UInt32 i = 0; i < kSoloClipCount; ++i) {
			if (!kSoloEntries[i].file) continue;
			snprintf(path, sizeof(path), "Data\\meshes\\%s%s", SoloRoot(i),
				kSoloEntries[i].file);
			if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
				Log("horsemount: solo %s unavailable, missing %s", kSoloEntries[i].name, path);
				continue;
			}
			snprintf(path, sizeof(path), "%s%s", SoloRoot(i), kSoloEntries[i].file);
			s_soloForms[i] = BuildForm((TESIdleForm*)source, path, false);
			if (!s_soloForms[i]) {
				Log("horsemount: could not create solo %s form", kSoloEntries[i].name);
				continue;
			}
			built++;
		}
		Log("horsemount: built %u of %u solo clips", built, (UInt32)kSoloClipCount);
		return built != 0;
	}

	static TESIdleForm* HornFormFor(const char* path)
	{
		if (!path || !path[0]) return nullptr;
		for (UInt32 i = 0; i < s_hornFormCount; ++i)
			if (!_stricmp(s_hornForms[i].path, path)) return s_hornForms[i].form;
		if (s_hornFormCount >= kHornFormCapacity) return nullptr;
		HornForm& entry = s_hornForms[s_hornFormCount++];
		strncpy_s(entry.path, path, _TRUNCATE);
		entry.form = nullptr;
		char disk[512];
		snprintf(disk, sizeof(disk), "Data\\meshes\\%s", path);
		TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
		if (GetFileAttributesA(disk) == INVALID_FILE_ATTRIBUTES)
			Log("horsemount: horn clip unavailable, missing %s", disk);
		else if (!source || source->typeID != kFormType_TESIdleForm)
			Log("horsemount: horn idle template missing");
		else if (!(entry.form = BuildForm((TESIdleForm*)source, entry.path, false)))
			Log("horsemount: could not create horn form %s", entry.path);
		return entry.form;
	}

	//the horse's table then the profile horn forms
	constexpr UInt32 kSoloFormSlots = kSoloClipCount + kHornFormCapacity;
	static TESIdleForm* SoloFormAt(UInt32 i)
	{
		return i < kSoloClipCount ? s_soloForms[i] : s_hornForms[i - kSoloClipCount].form;
	}

	bool SoloClipActive(TESObjectREFR* horse)
	{
		AnimData* animData = HorseAnimData(horse);
		if (!animData) return false;
		for (UInt32 i = 0; i < kSoloFormSlots; ++i) {
			TESIdleForm* form = SoloFormAt(i);
			if (!form) continue;
			if (animData->queuedIdleAnim
				&& animData->queuedIdleAnim->idleForm == form) return true;
			if (animData->idleAnim && animData->idleAnim->idleForm == form
				&& SequenceActive(animData->idleAnim->agSequence)) return true;
		}
		return false;
	}

	static bool IsSolo(TESIdleForm* form)
	{
		if (!form) return false;
		for (UInt32 i = 0; i < kSoloFormSlots; ++i)
			if (form == SoloFormAt(i)) return true;
		return false;
	}

	static bool IsHornSlot(unsigned clip) { return clip == kSoloMountHorn || clip == kSoloMountHornRun; }

	//the horn form now on this mount, whichever profile built it
	static TESIdleForm* PlayingHornForm(AnimData* animData)
	{
		TESIdleForm* form = animData && animData->idleAnim ? animData->idleAnim->idleForm : nullptr;
		for (UInt32 i = 0; form && i < s_hornFormCount; ++i)
			if (form == s_hornForms[i].form) return form;
		return nullptr;
	}

	bool StopSoloClip(TESObjectREFR* horse)
	{
		AnimData* animData = HorseAnimData(horse);
		if (!animData) return true;
		auto continuation = Drivables::RideContinuation::Capture((Actor*)horse, animData);
		IdleCleanup::Release(animData, IsSolo);
		//knvse's stop-sequence event can replace the actor or animation data
		if (!Drivables::RideContinuation::Current(continuation)) return false;
		return !animData->idleAnim || !IsSolo(animData->idleAnim->idleForm);
	}

	bool PlaySoloClip(TESObjectREFR* horse, unsigned clip, const Drivables::Config* profile)
	{
		if (!horse || clip >= kSoloClipCount) return false;
		TESIdleForm* form = nullptr;
		if (IsHornSlot(clip))
			form = profile ? HornFormFor(clip == kSoloMountHornRun ? profile->mountHornRunClip : profile->mountHornClip) : nullptr;
		else {
			if (!horse->baseForm || !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)) return false;
			if (!s_soloBuildAttempted) s_soloBuildOk = BuildSoloForms();
			form = s_soloBuildOk ? s_soloForms[clip] : nullptr;
		}
		if (!form) return false;
		AnimData* animData = HorseAnimData(horse);
		if (!IdleQueue::Available(animData, (Actor*)horse) || SoloClipActive(horse)) return false;
		animData->PlayIdle(form);
		return true;
	}

	void HoldSoloClipRate(TESObjectREFR* horse, unsigned clip, float frequency)
	{
		if (clip >= kSoloClipCount) return;
		AnimData* animData = HorseAnimData(horse);
		TESIdleForm* form = IsHornSlot(clip) ? PlayingHornForm(animData) : s_soloForms[clip];
		BSAnimGroupSequence* sequence = form ? FormSequence(animData, form) : nullptr;
		if (sequence) Drivables::SetSequenceFrequency(sequence, frequency);
	}

	float SoloClipSeconds(unsigned clip, const Drivables::Config* profile)
	{
		if (clip == kSoloMountHorn) return profile ? profile->mountHornSeconds : 0;
		if (clip == kSoloMountHornRun) return profile ? profile->mountHornRunSeconds : 0;
		return clip < kSoloClipCount ? kSoloEntries[clip].seconds : 0;
	}

	float SoloClipSweepDegrees(unsigned clip)
	{
		return clip < kSoloClipCount ? kSoloEntries[clip].sweepDegrees : 0;
	}

	const char* SoloClipName(unsigned clip)
	{
		return clip < kSoloClipCount ? kSoloEntries[clip].name : "none";
	}

	const char* LastActionName()
	{
		return s_lastActionName;
	}

	void PlayerRevealed()
	{
		Rider& r = s_player;
		if (!r.active || !r.mountArmed) return;
		r.mountArmed = false;
		r.mountHold = kMountSeconds;
		r.mountStall = 0;
		Log("%s: %s climbs into the seat over %.2fs", r.tag, kEntries[r.mountClip].name,
			kMountSeconds);
	}

	void SetMountFromRight(bool right)
	{
		s_mountFromRight = right;
	}

	bool MountGroundPoint(TESObjectREFR* horse, const Drivables::Config& config, bool fromRight,
		NiVector3& outFeet, float& outYaw)
	{
		NiNode* horseRoot = horse ? horse->GetRefNiNode() : nullptr;
		if (!horseRoot) return false;
		const char* mountNode = config.mountNode[0] ? config.mountNode : "Saddle";
		NiAVObject* saddle = SlopeNode(horseRoot, mountNode);
		if (!saddle) return false;
		//the same seat the ridden pivot is placed on, the actor heading stands in for
		//the settled saddle heading the ride measures later
		float yaw = horse->rotation.z + config.mountRiderYaw * 0.0174532925f;
		Drivables::HorseStandingGround::Pose pose;
		if (auto* r = MountedRider(horse->refID)) {
			if (r->slopeRoot == (UInt32)horseRoot && horse->parentCell
				&& r->slopeCell == horse->parentCell->refID && !r->slopeUnavailable)
				pose = { r->slope.pitch, r->slopeRoll, r->slope.height, r->slopeRoot };
		}
		else Drivables::HorseStandingGround::Read(horse->refID, pose);
		NiMatrix33 heading, inverseHeading, tilt, riderYaw;
		ThisCall(Drivables::kAddr_MakeZRotation, &heading, horse->rotation.z);
		ThisCall(Drivables::kAddr_MakeZRotation, &inverseHeading, -horse->rotation.z);
		ThisCall(Drivables::kAddr_MakeZRotation, &riderYaw, yaw);
		ThisCall(Drivables::kAddr_MatrixFromEuler, &tilt, -pose.pitch, pose.roll, 0.0f);
		auto basis = SlopeProduct(SlopeProduct(SlopeProduct(heading, tilt), inverseHeading), riderYaw);
		float side = fromRight ? config.mountStandSide : -config.mountStandSide;
		NiVector3 offset = {config.riderSideOffset + side, config.riderFwdOffset - Drivables::MountStandPolicy::kAuthoredBack,
			config.riderZOffset - config.mountStandDown};
		auto delta = SlopeVector(basis, offset);
		outFeet = { saddle->m_transformWorld.translate.x + delta.x,
			saddle->m_transformWorld.translate.y + delta.y, saddle->m_transformWorld.translate.z + delta.z };
		outYaw = LivingMount::WrapAngle(yaw + (fromRight ? -1.5707963f : 1.5707963f));
		return std::isfinite(outFeet.x) && std::isfinite(outFeet.y) && std::isfinite(outFeet.z);
	}

	static float BeginDismountClipFor(Rider& r)
	{
		if (!r.active) return 0;
		r.dismountClip = r.fromRight && s_forms[kDismountRight] ? kDismountRight : kDismountLeft;
		if (!s_forms[r.dismountClip]) return 0;
		r.mountHold = 0;
		r.mountArmed = false;
		r.brakePose = 0;
		r.dismountHold = kDismountSeconds + (r.player ? Drivables::HorseBoarding::kExitClockGrace : 0.f);
		Log("%s: %s steps down over %.2fs", r.tag, kEntries[r.dismountClip].name, kDismountSeconds);
		return kDismountSeconds;
	}

	using Drivables::HorseBoarding::Move;

	static Clip BoardingClip(Move move, bool right)
	{
		switch (move) {
			case Move::Shoulder: return right ? kShoulderRight : kShoulderLeft;
			case Move::Alongside: return right ? kRunningRight : kRunningLeft;
			case Move::Walk: return right ? kWalkMountRight : kWalkMountLeft;
			case Move::Hop: return right ? kHopMountRight : kHopMountLeft;
			case Move::Jog: return right ? kJogRight : kJogLeft;
			case Move::Quick: return right ? kQuickDismountRight : kQuickDismountLeft;
			default: return kNoClip;
		}
	}

	bool VariantAvailable(unsigned id, Move move, bool right)
	{
		auto clip = BoardingClip(move, right);
		if (clip == kNoClip || !id) return false;
		if (Drivables::HorseBoarding::AuthoredExit(move))
			return s_player.active && s_player.horseRefID == id && s_forms[clip];
		if (s_buildAttempted) return s_forms[clip] != nullptr;
		char path[512];
		snprintf(path, sizeof(path), "Data\\meshes\\%s%s", kPackRoot, kEntries[clip].file);
		return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
	}

	int ShoulderStep()
	{
		const auto& r = s_player;
		if (!r.active || r.mountHold <= 0) return -1;
		if (r.mountClip >= kWalkMountLeft && r.mountClip <= kHopMountRight) return 0;
		if (r.mountClip < kShoulderLeft || r.mountClip > kRunningRight) return -1;
		return r.mountClipRunning && r.mountHold <= Drivables::HorseBoarding::kShoulderSeconds - kMountHandover - .45f ? 1 : 0;
	}

	float ExitClipPhase()
	{
		auto* player = PlayerCharacter::GetSingleton();
		auto& r = s_player;
		if (!player || !r.active || r.dismountClip == kNoClip) return -1;
		return OwnedPhase(BodyAnimData(r, player), s_forms[r.dismountClip]);
	}

	float BeginDismountClip()
	{
		auto& r = s_player;
		r.fromRight = s_mountFromRight;
		auto move = Drivables::HorseBoarding::Current(r.horseRefID);
		if (Drivables::HorseBoarding::AuthoredExit(move) && VariantAvailable(r.horseRefID, move, r.fromRight)) {
			float seconds = Drivables::HorseBoarding::Seconds(move);
			r.mountHold = 0;
			r.mountArmed = false;
			r.brakePose = 0;
			r.dismountClip = BoardingClip(move, r.fromRight);
			r.dismountHold = seconds + Drivables::HorseBoarding::kExitClockGrace;
			Log("%s: %s over %.2fs", r.tag, kEntries[r.dismountClip].name, seconds);
			return seconds;
		}
		return BeginDismountClipFor(r);
	}

	float MountClipSeconds(unsigned id)
	{
		float seconds = Drivables::HorseBoarding::Seconds(Drivables::HorseBoarding::Current(id));
		return seconds > 0 ? seconds : kMountSeconds;
	}

	float DismountClipSeconds()
	{
		return kDismountSeconds;
	}

	bool DismountClipActive()
	{
		return s_player.active && s_player.dismountHold > 0;
	}

	bool PivotActive()
	{
		return HorseAction::Active(s_player.action)
			&& (s_player.action.id == kPivotLeft || s_player.action.id == kPivotRight);
	}

	bool ReleasePivot()
	{
		if (!PivotActive()) return false;
		if (!s_player.actionStopping) BeginActionStop(s_player, "kick");
		return true;
	}

	float ActionSweepRate()
	{
		if (!HorseAction::Active(s_player.action) || !s_player.action.started) return 0;
		if (s_player.action.id == kRearTurnLeft) return -180.0f / 1.4f;
		if (s_player.action.id == kRearTurnRight) return 180.0f / 1.4f;
		return 0;
	}

	bool TetherIdleActive(TESObjectREFR* horse)
	{
		AnimData* animData = AmbientHorseAnimData(horse);
		if (!animData) return false;
		for (UInt32 i = 0; i < kTetherClipCount; ++i) {
			TESIdleForm* form = s_tetherForms[i];
			if (!form) continue;
			if (animData->queuedIdleAnim
				&& animData->queuedIdleAnim->idleForm == form) return true;
			if (animData->idleAnim && animData->idleAnim->idleForm == form
				&& SequenceActive(animData->idleAnim->agSequence)) return true;
		}
		return false;
	}

	static bool IsTether(TESIdleForm* form)
	{
		if (!form) return false;
		for (UInt32 i = 0; i < kTetherClipCount; ++i)
			if (form == s_tetherForms[i]) return true;
		return false;
	}

	void StopTetherIdle(TESObjectREFR* horse)
	{
		IdleCleanup::Release(AmbientHorseAnimData(horse), IsTether);
	}

	bool PlayTetherIdle(TESObjectREFR* horse, unsigned variation)
	{
		if (!horse || !horse->baseForm || !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)
			|| !AmbientHorseAnimData(horse)) return false;
		if (!s_tetherBuildAttempted) s_tetherBuildOk = BuildTetherForms();
		if (!s_tetherBuildOk) return false;
		AnimData* animData = AmbientHorseAnimData(horse);
		if (!IdleQueue::Available(animData, (Actor*)horse) || TetherIdleActive(horse))
			return false;
		UInt32 refID = horse->refID;
		auto token = Drivables::RideContinuation::Capture((Actor*)horse, animData);
		auto* root = animData->nSceneRoot;
		auto* manager = animData->controllerMngr;
		StopTetherIdle(horse);
		if (!Drivables::RideContinuation::Current(token) || AmbientHorseAnimData(horse) != animData
			|| !IdleQueue::Available(animData, (Actor*)horse) || root != animData->nSceneRoot
			|| manager != animData->controllerMngr) return false;
		UInt32 clip = variation % kTetherClipCount;
		animData->PlayIdle(s_tetherForms[clip]);
		Log("horsemount: tether horse %08X -> %s", refID,
			kTetherEntries[clip].name);
		return true;
	}

	static void StopOwnedIdle(AnimData* data, TESIdleForm* form)
	{
		IdleCleanup::StopForm(data, form);
	}

	static unsigned LifeGait(unsigned clip)
	{
		static const unsigned lifeGaits[] = {
			HorseLife::Idle, HorseLife::Walk, HorseLife::WalkBack, HorseLife::Trot,
			HorseLife::WalkLeft, HorseLife::WalkRight, HorseLife::TrotLeft, HorseLife::TrotRight,
			HorseLife::Sprint, HorseLife::SprintLeft, HorseLife::SprintRight,
			HorseLife::Canter, HorseLife::CanterLeft, HorseLife::CanterRight
		};
		return clip <= kCanterRight ? lifeGaits[clip]
			: clip >= kGallop && clip <= kGallopRight
				? HorseLife::Gallop + clip - kGallop : HorseLife::GaitCount;
	}

	ReactionRide ReactionState(unsigned id)
	{
		TESForm* form = id ? Drivables::LookupForm(id) : nullptr;
		auto* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		ReactionRide result;
		if (!horse) return result;
		const Rider* mounted = nullptr;
		if (s_player.horseRefID == id) mounted = &s_player;
		else for (const auto& rider : s_ai) if (rider.horseRefID == id) { mounted = &rider; break; }
		if (mounted) { result.rider = mounted->riderRefID; result.gait = LifeGait(mounted->currentClip); }
		auto* data = HorseAnimData(horse);
		if (!data || !data->nSceneRoot || !horse->parentCell || horse->IsDeleted()
			|| horse->GetDisabled() || horse->GetDead() || !horse->baseProcess
			|| horse->baseProcess->processLevel > 1 || horse->GetHasKnockedState()
			|| horse->GetSitSleepState() || horse->inWater || horse->isSwimming) return result;
		auto* controller = horse->baseProcess->GetCharacterController();
		if (!controller || controller->chrContext.hkState != hkpCharacterState::kState_OnGround) return result;
		result.safe = true;
		result.still = !HorseWasMoving(horse) && (!horse->actorMover
			|| !HorseIdlePolicy::HasMovementIntent(horse->actorMover->GetMovementFlags()));
		if (mounted) {
			const auto& r = *mounted;
			result.safe = r.active && !r.suspended && !r.mountArmed && r.mountHold <= 0
				&& r.dismountHold <= 0 && !r.deathActive && !r.hitActive && !HorseAction::Active(r.action);
			auto* riderForm = Drivables::LookupForm(r.riderRefID);
			auto* rider = riderForm && riderForm->IsActor() ? (Actor*)riderForm : nullptr;
			float curves[3] = {};
			bool curveTurn = HorseMotion::CurveWeights(r.slot, curves) && (curves[1] > .02f || curves[2] > .02f);
			bool careSafe = result.safe && !r.pat.active && r.swingHold <= 0
				&& rider && !rider->GetDead() && !rider->GetHasKnockedState() && rider->baseProcess
				&& (!r.player || ((PlayerCharacter*)rider)->IsThirdPerson());
			if (careSafe) result.careBlock = r.weaponTransition || rider->baseProcess->IsWeaponOut()
				|| rider->baseProcess->GetWantsWeaponOut() ? CareBlock::Weapon : CareBlock::None;
			else if (result.safe && r.player && rider && !((PlayerCharacter*)rider)->IsThirdPerson())
				result.careBlock = CareBlock::FirstPerson;
			result.calmSafe = result.careBlock == CareBlock::None && !curveTurn && result.gait < HorseLife::GaitCount;
		}
		return result;
	}

	bool CanCrap(Actor* horse)
	{
		if (!horse || !ReactionState(horse->refID).safe) return false;
		auto* data = HorseAnimData(horse);
		auto allowed = [](TESIdleForm* form) {
			for (auto idle : s_tetherForms) if (form == idle) return true;
			return false;
		};
		return data && (!data->idleAnim || allowed(data->idleAnim->idleForm))
			&& (!data->queuedIdleAnim || allowed(data->queuedIdleAnim->idleForm));
	}

	bool BeginCrapIdle(Actor* horse)
	{
		return CanCrap(horse) && Drivables::HorseReactionAnimation::Start(horse->refID,
			Drivables::HorseReactionAnimation::Tail);
	}

	float CrapProgress(Actor* horse)
	{
		return horse ? Drivables::HorseReactionAnimation::Progress(horse->refID,
			Drivables::HorseReactionAnimation::Dropping) : -1;
	}

	void StopCrapIdle(Actor* horse)
	{
		if (horse) Drivables::HorseReactionAnimation::Stop(horse->refID,
			Drivables::HorseReactionAnimation::Dropping);
	}



	static TESIdleForm* s_whistleForm = nullptr;
	static TESIdleForm* s_whistleBodyForm = nullptr;

	AnimData* WhistleAnimData(PlayerCharacter* player, bool thirdPerson)
	{
		if (!player || !player->baseProcess) return nullptr;
		AnimData* data = thirdPerson ? player->baseProcess->GetAnimData() : player->animData1stPerson;
		if (!data || !data->nSceneRoot || data->actor != player
			|| (thirdPerson && data == player->animData1stPerson)) return nullptr;
		return data;
	}

	bool BeginWhistleIdle(PlayerCharacter* player, bool thirdPerson)
	{
		AnimData* data = WhistleAnimData(player, thirdPerson);
		if (!data || player->IsThirdPerson() != thirdPerson
			|| data->idleAnim || data->queuedIdleAnim) return false;
		TESIdleForm*& form = thirdPerson ? s_whistleBodyForm : s_whistleForm;
		if (!form) {
			TESForm* source = Drivables::LookupForm(kChairDynamicIdle);
			if (!source || source->typeID != kFormType_TESIdleForm) return false;
			form = BuildForm((TESIdleForm*)source, thirdPerson
				? "Characters\\_Male\\IdleAnims\\Drivables\\SpecialIdle_DrvHorse_Whistle3rd.kf"
				: "Characters\\_1stPerson\\IdleAnims\\Drivables\\SpecialIdle_DrvHorse_Whistle1st.kf", false);
			//slot 7 leaves the base idle available when the gesture blends out
			if (form) form->data.groupFlags = TESIdleForm::eIFgf_groupSpecialIdle;
		}
		if (!form || WhistleAnimData(player, thirdPerson) != data || data->idleAnim
			|| !IdleQueue::Available(data, player)) return false;
		data->PlayIdle(form);
		return true;
	}

	bool WhistleIdleOwned(PlayerCharacter* player, bool thirdPerson)
	{
		return FormOwned(WhistleAnimData(player, thirdPerson), thirdPerson ? s_whistleBodyForm : s_whistleForm);
	}

	float WhistleIdleProgress(PlayerCharacter* player, bool thirdPerson)
	{
		BSAnimGroupSequence* sequence = FormSequence(WhistleAnimData(player, thirdPerson),
			thirdPerson ? s_whistleBodyForm : s_whistleForm);
		if (!SequenceActive(sequence)) return -1.0f;
		float time = sequence->lastScaledTime - sequence->beginKeyTime;
		return std::isfinite(time) && time >= 0 ? time : -1.0f;
	}

	void LogWhistleIdle(PlayerCharacter* player, bool thirdPerson, const char* phase, float elapsed)
	{
		TESIdleForm* form = thirdPerson ? s_whistleBodyForm : s_whistleForm;
		AnimData* data = WhistleAnimData(player, thirdPerson);
		BSAnimGroupSequence* sequence = FormSequence(data, form);
		if (sequence) {
			Log("horse whistle playback: %s %s elapsed %.3f clip %.3f/%.3f rate %.3f state %u slot %u",
				thirdPerson ? "third-person" : "first-person", phase, elapsed,
				sequence->lastScaledTime - sequence->beginKeyTime,
				sequence->endKeyTime - sequence->beginKeyTime, sequence->frequency,
				sequence->state, form->data.groupFlags);
		}
		else Log("horse whistle playback: %s %s elapsed %.3f sequence absent owned %u",
			thirdPerson ? "third-person" : "first-person", phase, elapsed, FormOwned(data, form));
	}

	void StopWhistleIdle(PlayerCharacter* player, bool thirdPerson)
	{
		IdleCleanup::StopForm(WhistleAnimData(player, thirdPerson),
			thirdPerson ? s_whistleBodyForm : s_whistleForm, !thirdPerson);
	}

	bool FeedIdleActive(TESObjectREFR* horse)
	{
		//ambient eat and commanded feeding share the same form
		return horse && Drivables::HorseFeedingRefID() == horse->refID;
	}

	void StopFeedIdle(TESObjectREFR* horse)
	{
		IdleCleanup::StopForm(HorseAnimData(horse), s_tetherForms[kTetherEat]);
	}

	bool PlayFeedIdle(TESObjectREFR* horse)
	{
		if (!horse || !horse->baseForm || !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)) return false;
		if (!s_tetherBuildAttempted) s_tetherBuildOk = BuildTetherForms();
		if (!s_tetherBuildOk || !s_tetherForms[kTetherEat]) return false;
		AnimData* animData = HorseAnimData(horse);
		if (!IdleQueue::Live(animData, (Actor*)horse)) return false;
		UInt32 refID = horse->refID;
		if (TetherIdleActive(horse)) {
			auto token = Drivables::RideContinuation::Capture((Actor*)horse, animData);
			auto* root = animData->nSceneRoot;
			auto* manager = animData->controllerMngr;
			StopTetherIdle(horse);
			if (!Drivables::RideContinuation::Current(token) || HorseAnimData(horse) != animData
				|| root != animData->nSceneRoot || manager != animData->controllerMngr) return false;
		}
		if (!IdleQueue::Available(animData, (Actor*)horse)) return false;
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i) {
			AutonomousHorse& state = s_autonomousHorses[i];
			if (state.refID != horse->refID) continue;
			state.previousClip = state.clip;
			state.clip = HorseIdlePolicy::kNoClip;
			state.requested = false;
			state.seen = false;
			state.elapsed = 0;
			state.retry = 0;
			state.stillSeconds = 0;
			state.cycle++;
			state.delay = Drivables::HorseCamp::Delay(state.refID, state.cycle, false);
			break;
		}
		animData->PlayIdle(s_tetherForms[kTetherEat]);
		Log("horsemount: feed horse %08X -> eat", refID);
		return true;
	}

	void ObserveAutonomousHorse(unsigned refID)
	{
		Drivables::HorseDroppings::Observe(refID);
		Drivables::OrphanHorses::Note(refID);
		if (!refID) return;
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i)
			if (s_autonomousHorses[i].refID == refID) return;
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i) {
			AutonomousHorse& state = s_autonomousHorses[i];
			if (state.refID) continue;
			state = AutonomousHorse();
			state.refID = refID;
			state.delay = Drivables::HorseCamp::Delay(refID, 0, true);
			s_autonomousFullLogged = false;
			Log("horsemount: autonomous horse %08X observed", refID);
			return;
		}
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i) {
			AutonomousHorse& state = s_autonomousHorses[i];
			TESForm* form = Drivables::LookupForm(state.refID);
			TESObjectREFR* horse = form && form->GetIsReference()
				? (TESObjectREFR*)form : nullptr;
			if (AmbientHorseAnimData(horse)) continue;
			state = AutonomousHorse();
			state.refID = refID;
			state.delay = Drivables::HorseCamp::Delay(refID, 0, true);
			s_autonomousFullLogged = false;
			Log("horsemount: autonomous horse %08X replaced unloaded slot", refID);
			return;
		}
		if (!s_autonomousFullLogged) {
			s_autonomousFullLogged = true;
			Log("horsemount: autonomous horse registry full");
		}
	}

	void ForgetAutonomous(unsigned refID)
	{
		if (!refID) return;
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i)
			if (s_autonomousHorses[i].refID == refID) {
				s_autonomousHorses[i] = AutonomousHorse();
				return;
			}
	}

	static void FinishAutonomousIdle(AutonomousHorse& state, Actor* horse,
		bool stop, const char* result)
	{
		UInt8 clip = state.clip;
		UInt32 refID = state.refID;
		float elapsed = state.elapsed;
		state.previousClip = clip;
		state.clip = HorseIdlePolicy::kNoClip;
		state.requested = false;
		state.seen = false;
		state.elapsed = 0;
		state.retry = 0;
		state.stillSeconds = 0;
		state.cycle++;
		state.delay = Drivables::HorseCamp::Delay(state.refID, state.cycle, false);
		if (stop && horse) StopTetherIdle(horse);
		if (clip < kTetherClipCount)
			Log("horsemount: autonomous horse %08X %s %s after %.2fs",
				refID, kTetherEntries[clip].name, result, elapsed);
	}

	static void SuspendAutonomousIdle(AutonomousHorse& state)
	{
		if (state.haveTransform || state.requested)
			Log("horsemount: autonomous horse %08X suspended, cell or process unavailable", state.refID);
		//native detachment owns the old idle; do not touch its animation slots here.
		state.clip = HorseIdlePolicy::kNoClip;
		state.requested = state.seen = state.haveTransform = false;
		state.elapsed = state.retry = state.stillSeconds = 0;
		state.delay = Drivables::HorseCamp::Delay(state.refID, state.cycle, true);
	}

	static bool AutonomousHorseEligible(Actor* horse, AnimData* animData)
	{
		return horse && animData && animData->nSceneRoot && horse->parentCell
			&& !horse->IsDeleted() && !horse->GetDead()
			&& (horse->lifeState == Actor::kLifeState_Alive
				|| (horse->lifeState == Actor::kLifeState_Restrained
					&& Drivables::HorseWaitOwnsRestraint(horse->refID)))
			&& horse->baseProcess && horse->baseProcess->processLevel == 0
			&& !horse->baseProcess->GetInterruptPackage()
			&& !horse->isInCombat && !horse->combatTarget
			&& !horse->GetHasKnockedState() && !horse->GetSitSleepState()
			&& !horse->inWater && !horse->isSwimming
			&& !AutonomousPriorityBusy(horse->refID) && !Drivables::HorsePettingActive(horse->refID)
			&& !Drivables::HorseCrap::Busy(horse->refID) && !Drivables::HorseReactions::Busy(horse->refID)
			&& !Drivables::HorseSocial::Busy(horse->refID);
	}

	void UpdateAutonomous(float dt)
	{
		if (s_autonomousUpdating || !std::isfinite(dt) || dt <= 0) return;
		struct Guard { Guard() { s_autonomousUpdating = true; } ~Guard() { s_autonomousUpdating = false; } } guard;
		if (dt > 0.1f) dt = 0.1f;
		static_assert(kTetherClipCount == HorseIdlePolicy::kClipCount,
			"horse idle orders differ");
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i) {
			AutonomousHorse& state = s_autonomousHorses[i];
			if (!state.refID) continue;
			TESForm* form = Drivables::LookupForm(state.refID);
			Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!horse || horse->IsDeleted() || !horse->baseForm
				|| horse->baseForm->typeID != kFormType_TESCreature
				|| !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)) {
				state = AutonomousHorse();
				continue;
			}
			AnimData* animData = AmbientHorseAnimData(horse);
			if (!animData) {
				SuspendAutonomousIdle(state);
				continue;
			}

			bool moved = false;
			if (state.haveTransform)
				moved = HorseIdlePolicy::TransformMoved(
					state.lastPosition.x, state.lastPosition.y, state.lastPosition.z,
					state.lastYaw, horse->position.x, horse->position.y,
					horse->position.z, horse->rotation.z);
			state.lastPosition = horse->position;
			state.lastYaw = horse->rotation.z;
			state.haveTransform = true;
			UInt32 movementFlags = horse->actorMover
				? horse->actorMover->GetMovementFlags() : 0;
			bool moving = moved || HorseIdlePolicy::HasMovementIntent(movementFlags)
				|| HorseWasMoving(horse);
			bool eligible = AutonomousHorseEligible(horse, animData);

			if (state.requested) {
				TESIdleForm* idle = state.clip < kTetherClipCount
					? s_tetherForms[state.clip] : nullptr;
				bool owned = FormOwned(animData, idle);
				BSAnimGroupSequence* sequence = FormSequence(animData, idle);
				bool active = SequenceActive(sequence);
				state.elapsed += dt;
				if (!eligible || moving) {
					FinishAutonomousIdle(state, horse, owned,
						moving ? "interrupted by movement" : "interrupted");
					continue;
				}
				if (active) state.seen = true;
				if (!state.seen && state.elapsed <= 0.45f) {
					state.retry -= dt;
					if (state.retry <= 0 && idle && !owned && IdleQueue::Available(animData, horse)
						&& !animData->idleAnim && !animData->queuedIdleAnim) {
						state.retry = 0.1f;
						animData->PlayIdle(idle);
					}
					continue;
				}
				float seconds = TetherIdleSeconds(state.clip);
				if (state.seen && active && state.elapsed < seconds + 0.25f)
					continue;
				FinishAutonomousIdle(state, horse, owned,
					state.seen ? "completed" : "failed to start");
				continue;
			}

			if (!eligible || moving) {
				state.stillSeconds = 0;
				continue;
			}
			state.stillSeconds += dt;
			if (state.stillSeconds < 1.5f) continue;
			state.delay -= dt;
			if (state.delay > 0) continue;
			if (animData->idleAnim || animData->queuedIdleAnim) {
				state.delay = 0.5f;
				continue;
			}
			if (!s_tetherBuildAttempted) {
				auto token = Drivables::RideContinuation::Capture(horse, animData);
				s_tetherBuildOk = BuildTetherForms();
				if (!Drivables::RideContinuation::Current(token) || state.refID != horse->refID) return;
			}
			if (!IdleQueue::Available(animData, horse) || animData->idleAnim) continue;
			if (!s_tetherBuildOk) {
				state.delay = 2.0f;
				continue;
			}
			UInt8 clip = Drivables::HorseCamp::Select(state.refID, state.cycle,
				state.previousClip);
			if (clip >= kTetherClipCount || !s_tetherForms[clip]) {
				state.delay = 2.0f;
				continue;
			}
			state.clip = clip;
			state.requested = true;
			state.seen = false;
			state.elapsed = 0;
			state.retry = 0.1f;
			UInt32 refID = state.refID;
			animData->PlayIdle(s_tetherForms[clip]);
			Log("horsemount: autonomous horse %08X -> %s",
				refID, kTetherEntries[clip].name);
		}
	}

	void ResetAutonomous()
	{
		for (UInt32 i = 0; i < kAutonomousHorseSlots; ++i) {
			AutonomousHorse& state = s_autonomousHorses[i];
			UInt32 refID = state.requested ? state.refID : 0;
			state = AutonomousHorse();
			if (refID) {
				TESForm* form = Drivables::LookupForm(refID);
				Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
				if (horse && !horse->IsDeleted()) StopTetherIdle(horse);
			}
		}
		s_autonomousFullLogged = false;
	}

	static bool SeatWorldRider(Rider& r, NiVector3& out)
	{
		RefreshVisualNodes(r);
		if (!r.active || !r.visualPivot) return false;
		out = r.visualPivot->m_transformWorld.translate;
		return true;
	}

	static HorseAnimTrace::Sequence TraceSequence(unsigned slot, AnimData* data, BSAnimGroupSequence* seq)
	{
		if (!data || !seq) return {};
		return { reinterpret_cast<std::uintptr_t>(seq), HorseAnimTrace::Clip(slot, seq->sequenceName),
			seq->state, seq->cycleType, data->timePassed, seq->frequency,
			seq->beginKeyTime, seq->endKeyTime, seq->lastScaledTime,
			seq->weightedLastTime, seq->offset, seq->weight,
			seq->lastTime, seq->destFrame, seq->endTime,
			reinterpret_cast<std::uintptr_t>(seq->partnerSequence) };
	}

	static void TraceVisual(Rider& r, Actor* rider, TESObjectREFR* horse, NiNode* riderRoot)
	{
		if (!r.player) return;
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		if (HorseResumeTrace::Active(r.horseRefID))
			HorseResumeTrace::Visual(horse, rider, HorseAnimData(horse), BodyAnimData(r, rider));
#endif
		auto* frame = HorseAnimTrace::Current();
		if (!frame) return;
		static NiFixedString pelvisName = NiFixedString::Intern("Bip01 Pelvis");
		NiAVObject* pelvis = riderRoot->GetObjectByName(&pelvisName);
		auto point = [](const NiVector3& value) -> HorseAnimTrace::Point {
			return { value.x, value.y, value.z };
		};
		++frame->visualCalls;
		frame->thirdPerson = ((PlayerCharacter*)rider)->IsThirdPerson();
		frame->horse = point(horse->position);
		frame->heading = horse->rotation.z;
		frame->saddle = point(r.saddle->m_transformWorld.translate);
		frame->pivot = point(r.visualPivot->m_transformWorld.translate);
		frame->pelvisValid = pelvis != nullptr;
		frame->pelvis = pelvis ? point(pelvis->m_transformWorld.translate) : HorseAnimTrace::Point{};
		frame->carryPending = r.carryPending;
		AnimData* horseData = HorseAnimData(horse);
		AnimData* riderData = BodyAnimData(r, rider);
		HorsePivotTrace::CaptureNeck(horseData ? horseData->nSceneRoot : nullptr, HorseLife::WaitingForPivot(r.slot));
		HorsePivotTrace::CaptureHeadBlend(horseData);
		frame->sequence[HorseAnimTrace::HorseMove] = TraceSequence(HorseAnimTrace::HorseMove, horseData,
			horseData ? horseData->animSequence[AnimData::kSequence_Movement] : nullptr);
		frame->sequence[HorseAnimTrace::HorseAction] = TraceSequence(HorseAnimTrace::HorseAction, horseData,
			horseData && horseData->idleAnim ? horseData->idleAnim->agSequence : nullptr);
		frame->sequence[HorseAnimTrace::RiderIdle] = TraceSequence(HorseAnimTrace::RiderIdle, riderData,
			riderData && riderData->idleAnim ? riderData->idleAnim->agSequence : nullptr);
	}

#if DRIVABLES_BUILD_MODE == 0
#endif
	//the engine reload pushes the seat clip off the whole body, the pelvis and legs stay on it
	static void HoldReloadSeat(const Rider& r, Actor* rider, NiNode* riderRoot)
	{
		static const char* const kSeatBones[] = {"Bip01 Pelvis", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot",
			"Bip01 L Toe0", "Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot", "Bip01 R Toe0"};
		BSAnimGroupSequence* seat = r.reloadSeat;
		bool trace = s_reloadSeatLogFrame == 0 || s_reloadSeatLogFrame == 1 || s_reloadSeatLogFrame == 10 || s_reloadSeatLogFrame == 30;
		++s_reloadSeatLogFrame;
		if (!seat || !seat->controlledBlocks || !seat->idTags || seat->numControlledBlocks > 256) {
			if (trace) Log("%s reload seat: no seat sequence", r.tag);
			return;
		}
		NiAVObject* thigh = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, "Bip01 L Thigh");
		NiAVObject* pelvis = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, "Bip01 Pelvis");
		float thighBefore[3] = {thigh ? thigh->m_transformLocal.rotate.cr[0][0] : 0, thigh ? thigh->m_transformLocal.rotate.cr[1][1] : 0, thigh ? thigh->m_transformLocal.rotate.cr[2][2] : 0};
		NiVector3 pelvisBefore = pelvis ? pelvis->m_transformLocal.translate : NiVector3();
		UInt32 matched = 0, updated = 0, rotated = 0, moved = 0;
		for (UInt32 i = 0; i < seat->numControlledBlocks; ++i) {
			const char* name = seat->idTags[i].m_kAVObjectName.Get();
			NiInterpolator* interpolator = seat->controlledBlocks[i].interpolator;
			bool listed = false;
			for (const char* bone : kSeatBones) listed = listed || (name && !strcmp(name, bone));
			if (!listed || !interpolator) continue;
			++matched;
			NiAVObject* node = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
					Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, name);
			NiQuatTransform value = {};
			if (!node || !interpolator->Update(r.reloadSeatTime, node, value)) continue;
			++updated;
			NiQuaternion& q = value.rotate;
			float length = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
			if (std::isfinite(length) && length > 0.5f) {
				q = NiQuaternion(q.w / length, q.x / length, q.y / length, q.z / length);
				((NiMatrix33 * (__thiscall*)(const NiQuaternion*, NiMatrix33*))0x4F0180)(&q, &node->m_transformLocal.rotate);
				++rotated;
			}
			//-FLT_MAX marks a channel the track does not key
			const NiVector3& t = value.translate;
			if (std::isfinite(t.x) && std::isfinite(t.y) && std::isfinite(t.z) && t.x > -FLT_MAX && t.y > -FLT_MAX && t.z > -FLT_MAX) {
				node->m_transformLocal.translate = t;
				++moved;
			}
		}
		if (trace && thigh && pelvis) {
			const NiMatrix33& a = thigh->m_transformLocal.rotate;
			const NiVector3& p = pelvis->m_transformLocal.translate;
			Log("%s reload seat %u: %s state %u t %.3f blocks %u matched %u updated %u rotated %u moved %u, thigh %.3f/%.3f/%.3f -> %.3f/%.3f/%.3f, pelvis %.1f/%.1f/%.1f -> %.1f/%.1f/%.1f",
				r.tag, s_reloadSeatLogFrame - 1, seat->sequenceName ? seat->sequenceName : "none", seat->state, r.reloadSeatTime,
				seat->numControlledBlocks, matched, updated, rotated, moved, thighBefore[0], thighBefore[1],
				thighBefore[2], a.cr[0][0], a.cr[1][1], a.cr[2][2], pelvisBefore.x, pelvisBefore.y, pelvisBefore.z, p.x,
				p.y, p.z);
		}
	}

	static bool ApplyMountEntryAnchor(Rider& r, Actor* rider, NiNode* root)
	{
		if (!r.player || !s_entryAnchor.scene) return false;
		if (r.mountHold <= 0 || r.hitActive || r.deathActive || r.suspended
			|| !static_cast<PlayerCharacter*>(rider)->IsThirdPerson() || r.mountClip >= kClipCount) {
			s_entryAnchor.scene = nullptr;
			return false;
		}
		float phase = OwnedPhase(BodyAnimData(r, rider), s_forms[r.mountClip]);
		constexpr float kEntryBlendPhase = .12f;
		float t = LivingMount::Clamp(phase / kEntryBlendPhase, 0.f, 1.f);
		if (t >= 1 && root == s_entryAnchor.scene) {
			if (r.mountClipRunning && r.poseEverActive) s_entryAnchor.scene = nullptr;
			return true;
		}
		return s_entryAnchor.Apply(root, r.visualPivot, t * t * (3.f - 2.f * t));
	}

	//the pelvis in nonaccum space, the compatibility skeleton hangs five nodes between the two
	static bool PelvisUnderNonAccum(NiAVObject* pelvis, NiAVObject* nonAccum, NiVector3& out, UInt32& between)
	{
		out = pelvis->m_transformLocal.translate;
		between = 0;
		for (NiAVObject* node = pelvis->m_parent; node && between < 8; node = node->m_parent, ++between) {
			if (node == nonAccum) return true;
			NiVector3 turned = SlopeVector(node->m_transformLocal.rotate, out);
			float scale = node->m_transformLocal.scale;
			const NiVector3& at = node->m_transformLocal.translate;
			out = {at.x + turned.x * scale, at.y + turned.y * scale, at.z + turned.z * scale};
		}
		return false;
	}

	static bool ApplyVisualRider(Rider& r, Actor* rider)
	{
		if (!r.active || !rider || rider->refID != r.riderRefID) return false;
		TESForm* form = Drivables::LookupForm(r.horseRefID);
		TESObjectREFR* horse = form && (form->IsActor()
			|| form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
		if (!horse) {
			if (!r.player) AiSceneReady(r, rider, nullptr);
			else SetVisibility(r, rider, false);
			return false;
		}
		if (!r.player && !AiSceneReady(r, rider, horse)) return false;
		RefreshVisualNodes(r);

		UInt8* horseRoot = Drivables::GetVehicleNode(horse);
		const Drivables::Config& config = Drivables::s_cur->cfg;
		const char* mountNode = config.mountNode[0] ? config.mountNode : "Saddle";
		if ((NiNode*)horseRoot != r.horseSceneRoot || strcmp(mountNode, r.mountNode)) {
			r.horseSceneRoot = (NiNode*)horseRoot;
			r.saddle = nullptr;
			r.saddleMissingLogged = false;
			strncpy_s(r.mountNode, mountNode, _TRUNCATE);
		}
		if (horseRoot && !r.saddle) {
			r.saddleEpoch = Drivables::SeatNodeEpoch::g_current;
			r.saddle = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				Drivables::kAddr_GetObjectByName)(horseRoot, r.mountNode);
			if (r.saddle)
				Log("%s: mount node %s ready %p", r.tag, r.mountNode, r.saddle);
			else if (!r.saddleMissingLogged) {
				Log("%s: mount node %s missing", r.tag, r.mountNode);
				r.saddleMissingLogged = true;
			}
		}
		if (!r.saddle) {
			SetVisibility(r, rider, false);
			return false;
		}

		NiNode* riderRoot = rider->GetRefNiNode();
		if (!riderRoot) {
			SetVisibility(r, rider, false);
			return false;
		}
		if (riderRoot != r.riderSceneRoot) {
			r.riderSceneRoot = riderRoot;
			r.visualPivot = nullptr;
			r.visualMissingLogged = false;
			r.visualActive = false;
		}
		//the engine can rebuild the skeleton under the same root, which leaves the
		//spliced pivot out of the rendered tree and the rider at his raw placement
		NiAVObject* nonAccum = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, "Bip01 NonAccum");
		if (!nonAccum) {
			SetVisibility(r, rider, false);
			return false;
		}
		//another seat system can splice its own pivot between ours and NonAccum
		//(the traffic cyclist start did), those foreign nodes are held at identity
		//while the horse owns the body, and a pivot missing from the chain is
		//spliced again
		NiAVObject* foreign[4] = {};
		UInt32 foreignCount = 0;
		bool pivotInChain = false;
		if (r.visualPivot) {
			NiAVObject* walk = nonAccum->m_parent;
			for (UInt32 depth = 0; walk && depth < 6; ++depth, walk = walk->m_parent) {
				if (walk == r.visualPivot) { pivotInChain = true; break; }
				if (foreignCount < 4) foreign[foreignCount++] = walk;
			}
			if (!pivotInChain) {
				Log("%s: rider visual pivot %p left the chain, splicing again", r.tag,
					r.visualPivot);
				r.visualPivot = nullptr;
				foreignCount = 0;
			}
		}
		if (!r.visualPivot) {
			r.pivotEpoch = Drivables::SeatNodeEpoch::g_current;
			r.visualPivot = (NiNode*)Drivables::SpliceNode((UInt8*)riderRoot,
				"Bip01 NonAccum", Drivables::kRiderPivotName);
			if (!r.visualPivot) {
				if (!r.visualMissingLogged) Log("%s: rider visual pivot missing", r.tag);
				r.visualMissingLogged = true;
				SetVisibility(r, rider, false);
				return false;
			}
			Log("%s: rider visual pivot ready %p", r.tag, r.visualPivot);
		}
		NiAVObject* parent = r.visualPivot->m_parent;
		if (!parent) {
			SetVisibility(r, rider, false);
			return false;
		}
		for (UInt32 i = 0; i < foreignCount; ++i) {
			NiAVObject* node = foreign[i];
			if (node->m_transformLocal.translate.x == 0
				&& node->m_transformLocal.translate.y == 0
				&& node->m_transformLocal.translate.z == 0
				&& node->m_transformLocal.rotate.cr[0][0] == 1.0f
				&& node->m_transformLocal.rotate.cr[1][1] == 1.0f) continue;
			if (!r.foreignPivotLogged)
				Log("%s: foreign seat pivot %s held at identity", r.tag,
					NodeName(node));
			r.foreignPivotLogged = true;
			node->m_transformLocal.translate = { 0, 0, 0 };
			((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
				&node->m_transformLocal.rotate, 0);
		}

		float heading = horse->rotation.z;
		NiMatrix33 terrainTilt, inverseTerrainTilt;
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		if (r.player) HorseResumeTrace::Terrain(r.horseRefID, (NiNode*)horseRoot, false);
#endif
		bool tilted = ApplyHorseSlope(r, horse, (NiNode*)horseRoot, terrainTilt, inverseTerrainTilt);
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		if (r.player) HorseResumeTrace::Terrain(r.horseRefID, (NiNode*)horseRoot, true);
#endif
		NiMatrix33 saddleRotation(r.saddle->m_transformWorld.rotate);
		if (tilted) saddleRotation = SlopeProduct(inverseTerrainTilt, saddleRotation);
		float saddleYaw = SaddleHeading(saddleRotation, heading);
		if (!r.saddleBiasKnown && r.idleSeconds >= 0.5f
			&& !HorseAction::Active(r.action)) {
			//measured on the settled mounted idle so the accepted seat is unchanged,
			//a basis surprise keeps the old actor-heading seat and says so
			float bias = LivingMount::WrapAngle(saddleYaw - heading);
			r.saddleBiasKnown = true;
			r.saddleFollow = std::fabs(bias) < 0.7853982f;
			r.saddleBias = r.saddleFollow ? bias : 0;
			Log("%s: saddle heading bias %.2f deg%s", r.tag, bias * 57.2957795f,
				r.saddleFollow ? "" : ", rider keeps the actor heading");
			if (r.saddleFollow) {
				//the saddle frame on the settled idle, rebased on the actor heading
				NiMatrix33 unheading;
				((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
					&unheading, -heading);
				r.saddleBind = SlopeProduct(unheading, saddleRotation);
				r.saddleBindKnown = true;
			}
		}
		float yaw = (r.saddleFollow ? LivingMount::WrapAngle(saddleYaw - r.saddleBias)
			: heading) + config.mountRiderYaw * 0.0174532925f;
		NiMatrix33 targetRotation;
		((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
			&targetRotation, yaw);
		if (tilted) targetRotation = SlopeProduct(terrainTilt, targetRotation);
		//the landing pose pitches the back nose-down about the hips, an upright seat
		//would have the rump rise through it, so the rider pitches with the saddle
		//about the seat's side axis. roll stays with the clips
		if (r.saddleBindKnown && config.mountRiderTilt > 0) {
			NiMatrix33 riderYaw;
			((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
				&riderYaw, config.mountRiderYaw * 0.0174532925f);
			NiMatrix33 full(SlopeProduct(SlopeProduct(r.saddle->m_transformWorld.rotate,
				Transposed(r.saddleBind)), riderYaw));
			NiVector3 side = { targetRotation.cr[0][0], targetRotation.cr[1][0],
				targetRotation.cr[2][0] };
			NiMatrix33 lean(AxisComponent(SlopeProduct(full, Transposed(targetRotation)),
				side, LivingMount::Clamp(config.mountRiderTilt, 0.0f, 1.5f), 0.9f));
			targetRotation = SlopeProduct(lean, targetRotation);
		}
		NiVector3 trim = {
			config.riderSideOffset,
			config.riderFwdOffset,
			config.riderZOffset
		};
		NiVector3 target = r.saddle->m_transformWorld.translate;
		target.x += targetRotation.cr[0][0] * trim.x
			+ targetRotation.cr[0][1] * trim.y + targetRotation.cr[0][2] * trim.z;
		target.y += targetRotation.cr[1][0] * trim.x
			+ targetRotation.cr[1][1] * trim.y + targetRotation.cr[1][2] * trim.z;
		target.z += targetRotation.cr[2][0] * trim.x
			+ targetRotation.cr[2][1] * trim.y + targetRotation.cr[2][2] * trim.z;
		if (tilted && r.player && r.slope.pitch != 0 && r.mountHold <= 0 && r.dismountHold <= 0 && !r.mountArmed) {
			float moving = LivingMount::Clamp(std::fabs(Drivables::s_cur->planarMotion.speed)
					/ std::fmax(1.0f, config.animSpeedBase),
				0, 1);
			NiVector3 side = {std::cos(heading), -std::sin(heading), 0};
			NiMatrix33 brace(AxisComponent(terrainTilt, side, -0.5f * moving, 0.26f));
			targetRotation = SlopeProduct(brace, targetRotation);
		}
		if (r.brakePose > 0) {
			NiMatrix33 brace;
			ThisCall(Drivables::kAddr_MatrixFromEuler, &brace, -r.brakePose * .10471976f, 0.f, 0.f);
			targetRotation = SlopeProduct(targetRotation, brace);
		}
		if (!IsBoardingClip(r.currentClip)) {
			r.standLoggedClip = kNoClip;
		} else if (NiAVObject* pelvis = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, "Bip01 Pelvis")) {
			//the pelvis still holds last frame's animation here
			NiVector3 at;
			UInt32 between = 0;
			if (!PelvisUnderNonAccum(pelvis, nonAccum, at, between)) {
				if (r.standLoggedClip != r.currentClip)
					Log("%s: %s stand shift off, pelvis sits under %s", r.tag, kEntries[r.currentClip].name,
						NodeName(pelvis->m_parent));
				r.standLoggedClip = r.currentClip;
			} else {
				auto extra = Drivables::MountStandPolicy::Extra({at.x, at.y, at.z}, config.mountStandSide,
					config.mountStandDown);
				if (extra.y != 0 || extra.z != 0) {
					NiMatrix33 wrapper;
					ThisCall(Drivables::kAddr_MakeZRotation, &wrapper, -1.5707963f);
					NiVector3 local = {extra.x, extra.y, extra.z};
					NiVector3 world = SlopeVector(SlopeProduct(targetRotation, wrapper), local);
					float scale = parent->m_transformWorld.scale;
					target.x += world.x * scale;
					target.y += world.y * scale;
					target.z += world.z * scale;
				}
				if (r.standLoggedClip != r.currentClip && std::fabs(at.y) >= Drivables::MountStandPolicy::kAuthoredSide) {
					Log("%s: %s stand shift, pelvis %.1f/%.1f/%.1f through %u node(s), out %.1f up %.1f", r.tag,
						kEntries[r.currentClip].name, at.x, at.y, at.z, between, extra.y, extra.z);
					r.standLoggedClip = r.currentClip;
				}
			}
		}
		if (!std::isfinite(target.x) || !std::isfinite(target.y)
			|| !std::isfinite(target.z)) {
			SetVisibility(r, rider, false);
			return false;
		}
		//the pivot still holds last frame's write here, so a world transform that no
		//longer matches that write means something moved the chain after the hook
		if (r.lastTargetValid && ++r.driftFrames >= 60) {
			r.driftFrames = 0;
			const NiVector3& now = r.visualPivot->m_transformWorld.translate;
			float dx = now.x - r.lastTarget.x;
			float dy = now.y - r.lastTarget.y;
			float dz = now.z - r.lastTarget.z;
			const NiMatrix33& rot = r.visualPivot->m_transformWorld.rotate;
			float facing = rot.cr[0][1] * r.lastTargetRotation.cr[0][1]
				+ rot.cr[1][1] * r.lastTargetRotation.cr[1][1]
				+ rot.cr[2][1] * r.lastTargetRotation.cr[2][1];
			float drift = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (drift > 25.0f || facing < 0.996f) {
				NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
					Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, "Bip01 Pelvis");
				Log("%s drift: pivot world %.1f/%.1f/%.1f vs written %.1f/%.1f/%.1f (%.1f units, facing dot %.3f), parent %s at %.1f/%.1f/%.1f up %.2f, pivot local %.1f/%.1f/%.1f, nonaccum local %.1f/%.1f/%.1f, pelvis %.1f/%.1f/%.1f, pc %.1f/%.1f/%.1f",
					r.tag,
					now.x, now.y, now.z, r.lastTarget.x, r.lastTarget.y, r.lastTarget.z,
					drift, facing,
					NodeName(parent),
					parent->m_transformWorld.translate.x, parent->m_transformWorld.translate.y,
					parent->m_transformWorld.translate.z, parent->m_transformWorld.rotate.cr[2][2],
					r.visualPivot->m_transformLocal.translate.x,
					r.visualPivot->m_transformLocal.translate.y,
					r.visualPivot->m_transformLocal.translate.z,
					nonAccum->m_transformLocal.translate.x, nonAccum->m_transformLocal.translate.y,
					nonAccum->m_transformLocal.translate.z,
					pelvis ? pelvis->m_transformWorld.translate.x : 0,
					pelvis ? pelvis->m_transformWorld.translate.y : 0,
					pelvis ? pelvis->m_transformWorld.translate.z : 0,
					rider->position.x, rider->position.y, rider->position.z);
			}
		}
		NiVector3 delta = {
			target.x - parent->m_transformWorld.translate.x,
			target.y - parent->m_transformWorld.translate.y,
			target.z - parent->m_transformWorld.translate.z
		};
		r.visualPivot->m_transformLocal.translate =
			Drivables::WorldDeltaToLocal(parent, delta);
		NiMatrix33 parentInverse;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col)
				parentInverse.cr[row][col] = parent->m_transformWorld.rotate.cr[col][row];
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
			Drivables::kAddr_MatrixMultiply)(&parentInverse,
			&r.visualPivot->m_transformLocal.rotate, &targetRotation);
		//the rider clips face +x below NonAccum, the engine renders Bip01 as identity
		//and vanilla sequences carry the x-to-y wrapper (and a 60 unit root height) on
		//NonAccum itself, so whichever vanilla sequence played beside our clip owned the
		//seat's yaw and height and the rider turned and sank when it changed
		nonAccum->m_transformLocal.translate = { 0, 0, 0 };
		((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
			&nonAccum->m_transformLocal.rotate, -1.5707963f);
		if (r.player) Drivables::RiderOverlayNodes::Neutralize(r.visualPivot);
		if (r.reloadSeat) HoldReloadSeat(r, rider, riderRoot);
		Drivables::UpdateSceneObject((UInt8*)r.visualPivot);
		r.lastTarget = target;
		r.lastTargetRotation = targetRotation;
		r.lastTargetValid = true;
		auto hoofContinuation = CapturePair(rider, horse);
		bool entryPose = false;
		if (r.player && s_entryAnchor.scene) {
			entryPose = ApplyMountEntryAnchor(r, rider, riderRoot);
			if (!hoofContinuation.Current()) return false;
		}
		HorseHoofContact::Capture(r.slot, horse);
		if (!hoofContinuation.Current()) return false;
		TraceVisual(r, rider, horse, riderRoot);
		++r.visualTraceFrame;
		if (++r.anomalyFrames >= 60) {
			r.anomalyFrames = 0;
			auto find = [riderRoot](const char* name) -> NiAVObject* {
				return (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
					Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, name);
			};
			NiAVObject* pelvis = find("Bip01 Pelvis");
			NiAVObject* head = find("Bip01 Head");
			NiMatrix33 expectedNode;
			((void(__thiscall*)(NiMatrix33*, float))Drivables::kAddr_MakeZRotation)(
				&expectedNode, LivingMount::VisualYaw(heading, config.mountVisualYaw));
			const NiMatrix33& node = r.horseSceneRoot->m_transformLocal.rotate;
			float nodeDot = expectedNode.cr[0][0] * node.cr[0][0]
				+ expectedNode.cr[1][0] * node.cr[1][0];
			float nodeError = std::acos(nodeDot < -1 ? -1.0f : nodeDot > 1 ? 1.0f : nodeDot);
			//a pure yaw parent keeps its up axis vertical, the rider clips assume it
			float parentUpZ = parent->m_transformWorld.rotate.cr[2][2];
			NiVector3 seat = {
				rider->position.x - horse->position.x,
				rider->position.y - horse->position.y,
				rider->position.z - horse->position.z
			};
			float torsoUp = -2.0f;
			if (pelvis && head) {
				NiVector3 up = {
					head->m_transformWorld.translate.x - pelvis->m_transformWorld.translate.x,
					head->m_transformWorld.translate.y - pelvis->m_transformWorld.translate.y,
					head->m_transformWorld.translate.z - pelvis->m_transformWorld.translate.z
				};
				float length = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
				if (length > 0.001f) torsoUp = up.z / length;
			}
			if (nodeError > 0.0873f || parentUpZ < 0.95f
				|| (torsoUp > -1.5f && torsoUp < 0.5f)
				|| seat.x * seat.x + seat.y * seat.y + seat.z * seat.z > 250000.0f) {
				AnimData* animData = BodyAnimData(r, rider);
				TESIdleForm* idle = animData && animData->idleAnim
					? animData->idleAnim->idleForm : nullptr;
				BSAnimGroupSequence* slot = animData && animData->idleAnim
					? animData->idleAnim->agSequence : nullptr;
				Log("%s anomaly: horse node yaw off %.1f deg, parent up %.2f, torso up %.2f, pc rot %.2f/%.2f horse rot %.2f saddle yaw %.2f, pc-horse %.0f/%.0f/%.0f, clip %s idle %08X %s seq %u",
					r.tag,
					nodeError * 57.2957795f, parentUpZ, torsoUp, rider->rotation.x,
					rider->rotation.z, heading, saddleYaw, seat.x, seat.y, seat.z,
					r.currentClip < kClipCount ? kEntries[r.currentClip].name
						: HorseAction::Active(r.action) && r.action.id < kActionCount
							? kActions[r.action.id].name : "none",
					idle ? idle->refID : 0,
					idle && idle->anim.nifPath.m_data ? idle->anim.nifPath.m_data : "none",
					slot ? slot->state : 0xFFFFFFFFu);
			}
		}
		if (r.visualTraceFrame == 1 || r.visualTraceFrame == 30
			|| r.visualTraceFrame == 120) {
			auto find = [riderRoot](const char* name) -> NiAVObject* {
				return (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
					Drivables::kAddr_GetObjectByName)((UInt8*)riderRoot, name);
			};
			NiAVObject* nonAccum = find("Bip01 NonAccum");
			NiAVObject* pelvis = find("Bip01 Pelvis");
			NiAVObject* leftFoot = find("Bip01 L Foot");
			NiAVObject* rightFoot = find("Bip01 R Foot");
			NiVector3 nonAccumWorld = nonAccum ? nonAccum->m_transformWorld.translate : NiVector3();
			NiVector3 pelvisLocal = pelvis ? pelvis->m_transformLocal.translate : NiVector3();
			NiVector3 pelvisWorld = pelvis ? pelvis->m_transformWorld.translate : NiVector3();
			NiVector3 leftFootWorld = leftFoot ? leftFoot->m_transformWorld.translate : NiVector3();
			NiVector3 rightFootWorld = rightFoot ? rightFoot->m_transformWorld.translate : NiVector3();
			Log("%s visual %u: trim %.1f/%.1f/%.1f horse %.1f/%.1f/%.1f saddle %.1f/%.1f/%.1f target %.1f/%.1f/%.1f",
				r.tag, r.visualTraceFrame, trim.x, trim.y, trim.z,
				horse->position.x, horse->position.y, horse->position.z,
				r.saddle->m_transformWorld.translate.x,
				r.saddle->m_transformWorld.translate.y,
				r.saddle->m_transformWorld.translate.z,
				target.x, target.y, target.z);
			Log("%s visual %u: player %.1f/%.1f/%.1f rootL %.1f/%.1f/%.1f rootW %.1f/%.1f/%.1f parentW %.1f/%.1f/%.1f",
				r.tag, r.visualTraceFrame, rider->position.x, rider->position.y, rider->position.z,
				riderRoot->m_transformLocal.translate.x,
				riderRoot->m_transformLocal.translate.y,
				riderRoot->m_transformLocal.translate.z,
				riderRoot->m_transformWorld.translate.x,
				riderRoot->m_transformWorld.translate.y,
				riderRoot->m_transformWorld.translate.z,
				parent->m_transformWorld.translate.x,
				parent->m_transformWorld.translate.y,
				parent->m_transformWorld.translate.z);
			Log("%s visual %u: pivotL %.1f/%.1f/%.1f pivotW %.1f/%.1f/%.1f nonAccumW %.1f/%.1f/%.1f pelvisL %.1f/%.1f/%.1f pelvisW %.1f/%.1f/%.1f feetW %.1f/%.1f/%.1f %.1f/%.1f/%.1f",
				r.tag, r.visualTraceFrame,
				r.visualPivot->m_transformLocal.translate.x,
				r.visualPivot->m_transformLocal.translate.y,
				r.visualPivot->m_transformLocal.translate.z,
				r.visualPivot->m_transformWorld.translate.x,
				r.visualPivot->m_transformWorld.translate.y,
				r.visualPivot->m_transformWorld.translate.z,
				nonAccumWorld.x, nonAccumWorld.y, nonAccumWorld.z,
				pelvisLocal.x, pelvisLocal.y, pelvisLocal.z,
				pelvisWorld.x, pelvisWorld.y, pelvisWorld.z,
				leftFootWorld.x, leftFootWorld.y, leftFootWorld.z,
				rightFootWorld.x, rightFootWorld.y, rightFootWorld.z);
		}
		r.visualActive = true;
		bool easingIn = r.mountHold > 0 && !r.mountClipRunning;
		SetVisibility(r, rider, r.poseEverActive && !easingIn, entryPose);
		if (r.active && !r.suspended && !r.deathActive && !r.hitActive && !r.pat.active
			&& !r.weaponTransition && !HorseAction::Active(r.action)
			&& !Drivables::HorseMovingCare::OwnsPose(r.horseRefID, r.riderRefID)
			&& r.mountHold <= 0 && r.dismountHold <= 0 && r.swingHold <= 0)
			HorseInertia::Apply(r.slot, rider, riderRoot, r.visualPivot);
		else HorseInertia::Clear(r.slot);
		if (r.reinsFittedVisible && !r.suspended) {
			float reinDt = r.reinDt;
			r.reinDt = 0;
			HorseReinHold::Apply(horse, rider, r.reinMask, reinDt, r.reinSag);
		}
		HorseSaddleGun::Apply(r.slot, Drivables::MountAbility::SaddleGun(Drivables::s_cur->cfg) ? r.saddle : nullptr, rider, riderRoot, r.active && !r.suspended && !r.deathActive && !r.weaponTransition && r.mountHold <= 0 && r.dismountHold <= 0 && r.swingHold <= 0);
		return r.poseEverActive;
	}

	//StopIdle only touches the slot's own sequence, a gait clip still easing out of a
	//handover survives it and leaves the body in a half seat sunk through the floor.
	//0x4EFDC0 = BSAnimGroupSequence::Deactivate(easeOut, transition)
	static void DeactivateRiderSequences(const Rider& r, AnimData* animData)
	{
		if (!animData || !animData->controllerMngr) return;
		NiTArray<NiControllerSequence*>& sequences = animData->controllerMngr->sequences;
		for (UInt16 i = 0; i < sequences.firstFreeEntry; i++) {
			NiControllerSequence* seq = sequences.data[i];
			if (!seq || !seq->sequenceName || !seq->state) continue;
			if (!strstr(seq->sequenceName, "horse_pack")) continue;
			Log("%s: deactivating %s (state %u)", r.tag, seq->sequenceName, seq->state);
			((bool(__thiscall*)(NiControllerSequence*, float, bool))0x4EFDC0)(seq, 0.0f, false);
		}
	}

	static bool EndRider(Rider& r, Actor* rider)
	{
		EndReloadHold(r);
		if (r.player) {
			InterlockedExchange(&s_activeSnapshot, 0);
			ResetFirstPersonBones();
		}
		SetDeathHold(r.horseRefID, false);
		TESForm* horseForm = Drivables::LookupForm(r.horseRefID);
		TESObjectREFR* horse = horseForm && horseForm->IsActor()
			? (TESObjectREFR*)horseForm : nullptr;
		bool stable = StableAiPair(rider, horse);
		r.active = false;
		AnimData* animData = stable ? BodyAnimData(r, rider) : nullptr;
		AnimData* horseData = stable ? HorseAnimData(horse) : nullptr;
		PairContinuation continuation = {
			Drivables::RideContinuation::Capture(rider, animData),
			Drivables::RideContinuation::Capture((Actor*)horse, horseData)
		};
		if (r.player) {
			Drivables::HorseMovingCare::Cancel(r.horseRefID, true);
			if (!continuation.Current()) return false;
		}
		HorseHoofContact::Clear(r.slot);
		HorseInertia::Clear(r.slot);
		if (!continuation.Current()) return false;
		HorseMotion::Clear(r.slot);
		if (!continuation.Current()) return false;
		HorseLife::Clear(r.slot);
		if (!continuation.Current()) return false;
		HorseReins::Clear(r.slot);
		HorseReinHold::Clear(r.horseRefID);
		HorseSaddleGun::Clear(r.slot);
		r.reinsInHand = false;
		r.reinsFittedVisible = false;
		r.reinMask = 0;
		if (!continuation.Current()) return false;
		if (r.action.id < kActionCount
			&& (!StopActionForms(animData, horseData, r.action.id) || !continuation.Current())) return false;
		if (r.hitActive
			&& (!StopHitForms(animData, horseData, r.hitClip) || !continuation.Current())) return false;
		if (IdleCleanup::Owns(animData, IsOurs)) {
			IdleCleanup::Release(animData, IsOurs);
			if (!continuation.Current()) return false;
		}
		DeactivateRiderSequences(r, animData);
		if (IdleCleanup::Owns(horseData, IsHorseAction)) {
			IdleCleanup::Release(horseData, IsHorseAction);
			if (!continuation.Current()) return false;
		}
		if (stable && r.player && !r.deathActive && r.dismountClip != kNoClip && r.slopeWritten
			&& horse && horse->parentCell && horse->parentCell->refID == r.slopeCell
			&& Drivables::HorseStandingGround::Return(r.horseRefID,
				{ r.slope.pitch, r.slopeRoll, r.slope.height, r.slopeRoot })) {
			r.slopeWritten = false;
			Log("%s: terrain returned to waiting horse", r.tag);
		}
		if (stable) ResetVisual(r, rider);
		else ForgetVisual(r);
		Drivables::SetLivingMountRootMotionRef(r.slot, 0);
		r.riderRefID = 0;
		r.horseRefID = 0;
		r.gait = {};
		r.desiredClip = kIdle;
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.requests = 0;
		r.retry = 0;
		r.seenActive = false;
		r.poseEverActive = false;
		r.suspended = false;
		r.weaponTransition = false;
		r.swingHold = 0;
		r.pat = MountedPat();
		r.lastPOV = -1;
		r.rearKeyDown = false;
		r.rearKeySampled = false;
		r.deathActive = false;
		r.deathClip = kNoDeathClip;
		r.deathElapsed = 0;
		r.deathRetry = 0;
		r.deathHorseSeen = false;
		r.deathRiderSeen = false;
		ClearHitState(r);
		ResetActionState(r);
		if (stable) SetVisibility(r, rider, true);
		Log("%s: ended", r.tag);
		return true;
	}

	static bool ActionCoastsRider(const Rider& r)
	{
		return HorseAction::Active(r.action) && r.action.id < kActionCount
			&& kActions[r.action.id].spec.coast;
	}

	static bool CanPairJumpRider(const Rider& r)
	{
		return r.active && !HorseAction::Active(r.action)
			&& s_actionRiderForms[kJumpCanter] && s_actionHorseForms[kJumpCanter];
	}

	static bool TakeJumpLaunchRider(Rider& r)
	{
		bool due = r.jumpLaunchDue && HorseAction::Active(r.action) && !r.actionStopping;
		r.jumpLaunchDue = false;
		if (due && r.action.id == kRearJump) {
			TESForm* form = Drivables::LookupForm(r.horseRefID);
			due = form && form->IsActor() && RearJumpSupported(r, static_cast<Actor*>(form));
		}
		return due;
	}

	bool Begin(PlayerCharacter* pc, TESObjectREFR* horse, bool animateMount)
	{
		Drivables::MountEntryAnchor entry;
		entry.Capture(animateMount && pc && pc->IsThirdPerson() ? pc->GetRefNiNode() : nullptr);
		s_player.fromRight = s_mountFromRight;
		if (!BeginRider(s_player, pc, horse, animateMount)) return false;
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		if (!animateMount && Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg))
			HorseResumeTrace::Begin(horse, s_player.riderRefID);
#endif
		s_entryAnchor = entry;
		auto move = Drivables::HorseBoarding::Current(s_player.horseRefID);
		auto clip = BoardingClip(move, s_player.fromRight);
		if (animateMount && clip != kNoClip && !Drivables::HorseBoarding::AuthoredExit(move) && s_forms[clip]) {
			float seconds = Drivables::HorseBoarding::Seconds(move);
			s_player.desiredClip = s_player.mountClip = clip;
			s_player.mountHold = seconds - kMountHandover;
			Log("%s: %s over %.2fs", s_player.tag, kEntries[clip].name, seconds);
		}
		return true;
	}

	static void UpdateMotion(Rider& r, Actor* rider, TESObjectREFR* horse,
		const Signals& signals, float dt)
	{
		AnimData* body = BodyAnimData(r, rider);
		AnimData* mount = HorseAnimData(horse);
		auto weaponOut = [&]() {
			BaseProcess* process = rider ? rider->baseProcess : nullptr;
			return r.player ? Drivables::DriveByArmed((PlayerCharacter*)rider)
				: process && (process->IsWeaponOut() || process->GetWantsWeaponOut());
		};
		bool supported = (signals.grounded && !signals.airborne) || signals.terrainSupported;
		bool gaitSafe = r.active && !r.suspended && !r.deathActive && !r.hitActive
			&& !r.pat.active && !r.weaponTransition && !HorseAction::Active(r.action)
			&& r.mountHold <= 0 && r.dismountHold <= 0 && r.swingHold <= 0;
		bool moving = gaitSafe && !signals.soloBusy && supported && !weaponOut()
			&& signals.controllerValid && mount && !mount->idleAnim
			&& HorseMotion::GaitForGroup(signals.animationGroup) < HorseMotion::GaitCount;
		bool eligible = moving && r.seenActive && !r.carryPending && !r.carryVerify
			&& r.currentClip == ClipForGroup(HorseMotion::StraightGroup(signals.animationGroup));
		auto continuation = CapturePair(rider, horse, body, mount);
		//0xa37260 blends two priority tiers, so no gait or life tier starts under the flinch
		bool hitLayer = Drivables::HorseHitLayer::Playing(r.horseRefID);
		bool overlay = HorseLife::PoseActive(r.slot) || (hitLayer && !HorseMotion::ReadStatus(r.slot).active);
		HorseMotion::Update(r.slot, {{(Actor*)horse, mount, mount ? mount->animSequence[AnimData::kSequence_Movement] : nullptr}, {rider, body, RiderSequence(r, body)}, signals.yawRate, signals.turnCapacity, dt, (signals.footwork || Drivables::s_cur->cfg.mountContinuousCanter) && Drivables::s_cur->cfg.mountRiderPhaseCarry, eligible, signals.turnDeadZone, signals.footwork ? HorseMotion::Footwork : HorseMotion::GaitForGroup(signals.animationGroup), overlay, moving, signals.footworkSide});
		if (!continuation.Current()) return;
		if (auto* frame = r.player ? HorseAnimTrace::Current() : nullptr) {
			const auto status = HorseMotion::ReadStatus(r.slot);
			frame->motion = {unsigned(Drivables::s_cur->cfg.mountContinuousCanter && Drivables::s_cur->cfg.mountRiderPhaseCarry),
				unsigned(eligible), status.active, status.fading, status.busy, status.cancel, status.gait,
				r.currentClip, r.carryVerify, r.actionStopping, r.pendingAction,
				status.curve, status.velocity, signals.turnDeadZone};
		}
		bool armed = weaponOut();
		bool handsFree = !r.deathActive && !r.hitActive && !r.pat.active && !r.weaponTransition && !armed
			&& r.mountHold <= 0 && r.dismountHold <= 0 && r.swingHold <= 0
			&& signals.grounded && !signals.airborne;
		bool holdSafe = handsFree && !HorseAction::Active(r.action) && !signals.soloBusy;
		bool seatClip = r.currentClip <= kCanterRight || (r.currentClip >= kGallop && r.currentClip <= kGallopRight);
		bool poseReady = r.seenActive && !r.carryPending && !r.carryVerify && seatClip;
		bool held = holdSafe && poseReady;
		unsigned gait = LifeGait(r.currentClip);
		if (r.player) {
			Drivables::HorseMovingCare::Update({{(Actor*)horse, mount, mount ? mount->animSequence[AnimData::kSequence_Movement] : nullptr},
				{rider, body, RiderSequence(r, body)}, gait,
				r.active && !r.suspended && holdSafe && signals.controllerValid
					&& mount && !signals.footwork && ((PlayerCharacter*)rider)->IsThirdPerson()
					&& Drivables::s_cur->cfg.mountRiderPhaseCarry
					&& Drivables::HorseAppearance::TackVisible(horse),
				!HorseLife::PoseActive(r.slot),
				poseReady && mount && !mount->idleAnim});
			if (!continuation.Current()) return;
		}
		bool carePose = Drivables::HorseMovingCare::OwnsPose(r.horseRefID, r.riderRefID);
		const auto& stamina = Drivables::s_cur->livingMountStamina;
		unsigned solo = Drivables::s_cur->mountSolo.livingMountSolo;
		bool transition = signals.soloBusy && solo <= kSoloWalkEndRight;
		bool lifeSafe = (held || (transition && r.seenActive && !r.pat.active && !r.weaponTransition
			&& !r.deathActive && !r.hitActive && !HorseAction::Active(r.action) && !armed
			&& !r.carryPending && !r.carryVerify && r.mountHold <= 0 && r.dismountHold <= 0
			&& r.swingHold <= 0 && signals.grounded && !signals.airborne));
		bool gaitOwner = !signals.footwork && signals.controllerValid && mount
			&& (!mount->idleAnim || (transition && mount->idleAnim->idleForm == s_soloForms[solo]));
		lifeSafe = lifeSafe && gaitOwner;
		HorseLife::Frame life = { (Actor*)horse, rider, mount, body, RiderSequence(r, body), gait,
			Drivables::s_cur->planarMotion.speed, stamina.initialized ? 1 - stamina.current / Drivables::kHorseStaminaCapacity : 0, dt,
			Drivables::s_cur->cfg.mountLife && Drivables::s_cur->cfg.mountRiderPhaseCarry,
			r.active && !r.suspended && lifeSafe && !carePose && !(transition && gait == HorseLife::Idle), false, { 1,0,0 } };
		life.continuousCanter = HorseMotion::CurveWeights(r.slot, life.curves);
		life.inertia = Drivables::s_cur->cfg.mountRiderInertia && Drivables::s_cur->cfg.mountRiderPhaseCarry;
		using Mode = HorseInertia::Mode;
		Mode inertia = life.eligible ? Mode::Riding : Mode::Off;
		life.eligible = life.eligible && HorseMotion::OverlayReady(r.slot) && !hitLayer;
		HorseLife::Update(r.slot, life);
		if (!continuation.Current()) return;
		if (inertia == Mode::Off && life.inertia && r.player && gaitSafe && seatClip && r.poseEverActive
			&& !armed && !hitLayer && !carePose && gaitOwner && !signals.jumpTakeoff
			&& !signals.rear && (!signals.soloBusy || (transition && !signals.airborne))
			&& ((signals.animationGroup == LivingMount::kIdleGroup && signals.grounded && !signals.airborne)
				|| HorseMotion::GaitForGroup(signals.animationGroup) < HorseMotion::GaitCount)
			&& Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg) && !Drivables::s_cur->mountSwimming.livingMountSwimming
			&& body && body->idleAnim && IsSeatLoop(body->idleAnim->idleForm)) {
			if (signals.airborne) inertia = Mode::Air;
			else if (signals.grounded && (transition || !poseReady)) inertia = Mode::Blend;
		}
		HorseRiderTrace::Eligibility(r.slot, life.inertia, inertia != Mode::Off);
		HorseInertia::Stride stride;
		if (r.player && life.inertia && inertia != Mode::Off && !signals.soloBusy
			&& Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg)) {
			stride.gait = gait;
			if (poseReady && inertia == Mode::Riding && (gait == HorseLife::Walk || gait == HorseLife::Trot)) {
				stride.phase = OwnedPhase(body, r.current);
				stride.speed = Drivables::s_cur->planarMotion.speed;
			}
		}
		HorseInertia::Update(r.slot, rider, horse, body, dt, life.inertia ? inertia : Mode::Off, stride);
		if (!continuation.Current()) return;
		//the rider keeps the reins whenever both hands are free of a weapon, a pat, a climb, a swing or the water
		auto reinClip = [](UInt8 clip) {
			return clip == kNoClip || clip <= kJumpForward || (clip >= kGallop && clip <= kGallopRight);
		};
		bool reinsBase = !r.deathActive && !r.pat.active && !r.weaponTransition && r.mountHold <= 0 && r.dismountHold <= 0
			&& r.swingHold <= 0 && r.poseEverActive && reinClip(r.currentClip) && !Drivables::s_cur->mountSwimming.livingMountSwimming;
		bool leftOnlyRein = reinsBase && armed && r.player && HorseGunPose::HoldsLeftRein();
		bool reinsHeld = reinsBase && !armed;
		bool reinsFitted = (Drivables::s_cur->cfg.mountContinuousCanter || Drivables::s_cur->cfg.mountLife)
			&& Drivables::s_cur->cfg.mountRiderPhaseCarry && Drivables::HorseAppearance::TackVisible(horse);
		bool reinsVisible = r.active && !r.suspended && r.poseEverActive;
		r.reinsInHand = reinsFitted && reinsVisible && (reinsHeld || leftOnlyRein);
		r.reinsFittedVisible = reinsFitted && reinsVisible;
		r.reinMask = reinsFitted && reinsVisible ? (reinsHeld ? 3u : leftOnlyRein ? 1u
																				  : 0u)
												 : 0u;
		float turnFrac = signals.turnCapacity > 0.01f ? std::fmin(1.0f, std::fabs(signals.yawRate) / signals.turnCapacity) : 0;
		float speedFrac = Drivables::s_cur->cfg.topSpeed > 0.01f
			? std::fmin(1.0f, std::fabs(Drivables::s_cur->planarMotion.speed) / (Drivables::s_cur->cfg.mountRunThreshold > 0 ? Drivables::s_cur->cfg.mountRunThreshold : Drivables::s_cur->cfg.topSpeed))
			: 0;
		r.brakePose = r.player ? Drivables::s_playerSession.mountMotion.hardStop.pose : 0;
		r.reinSag = (1.f - r.brakePose) * std::fmax(0.0f, 1.0f - std::fmax(speedFrac, turnFrac));
		r.reinDt = dt;
		HorseReins::Update(r.slot, {(Actor*)horse, rider, mount, body, reinsFitted, reinsVisible, reinsHeld || leftOnlyRein});
		if (!continuation.Current()) return;
		bool contactSafe = r.active && !r.suspended && r.poseEverActive && !r.deathActive && !r.hitActive
			&& r.mountHold <= 0 && r.dismountHold <= 0 && signals.controllerValid
			&& signals.grounded && !signals.airborne && !signals.jumpTakeoff
			&& !Drivables::s_cur->mountSwimming.livingMountSwimming;
		HorseHoofContact::Update(r.slot, (Actor*)horse, rider,
			Drivables::s_cfgGlobal.horseHoofDust && contactSafe, Drivables::s_cur->planarMotion.speed,
			{Drivables::s_cfgGlobal.horseWetHoofSeconds, Drivables::s_cfgGlobal.horseWaterStepGain},
			r.player && Drivables::s_playerSession.mountMotion.hardStop.active);
	}

	void Update(PlayerCharacter* pc, TESObjectREFR* horse,
		const Signals& signals, float dt)
	{
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		HorseResumeTrace::Update(horse, dt);
#endif
		auto continuation = CapturePair(pc, horse);
		HorseSaddleGun::Tick(s_player.slot, dt);
		Signals effective = signals;
		if (!Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg)) {
			//non-horse mounts keep their own creature KFs and skip horse-skeleton paired actions
			effective.pivot = 0;
			effective.rear = false;
			effective.canRear = false;
			effective.jumpTakeoff = false;
		}
		UpdateRider(s_player, pc, horse, effective, dt);
		if (!continuation.Current()) return;
		UpdateMotion(s_player, pc, horse, effective, dt);
		if (!continuation.Current()) return;
		UpdateSlope(s_player, effective, dt);
		if (auto* frame = HorseAnimTrace::Current()) {
			frame->control = 1;
			frame->driveDt = dt;
			frame->speed = Drivables::s_playerSession.planarMotion.speed;
			frame->yawRate = Drivables::s_playerSession.mountMotion.yawRate;
			frame->group = signals.animationGroup;
			frame->grounded = signals.grounded;
			frame->airborne = signals.airborne;
			frame->controllerValid = signals.controllerValid;
			frame->takeoff = signals.jumpTakeoff;
			frame->action = HorseAction::Active(s_player.action) ? s_player.action.id + 1 : 0;
			frame->desiredClip = s_player.desiredClip;
			frame->steering.keySteer = Drivables::s_playerSession.actions.steer;
			frame->steering.throttle = Drivables::s_playerSession.actions.throttle;
			frame->steering.slopePitch = s_player.slope.pitch;
			frame->steering.slopeRoll = s_player.slopeRoll;
		}
	}

	bool UpdateGroundContact(bool grounded, bool airborne, bool jumping, float dt)
	{
		return UpdateGroundContactFor(s_player, grounded, airborne, jumping, dt);
	}

	bool BeginDeath(PlayerCharacter* pc, TESObjectREFR* horse, bool moving)
	{
		if (!horse || !horse->baseForm || !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)) return false;
		return BeginDeathRider(s_player, pc, horse, moving);
	}

	bool UpdateDeath(PlayerCharacter* pc, TESObjectREFR* horse, float dt)
	{
		return UpdateDeathRider(s_player, pc, horse, dt);
	}

	bool DeathActive()
	{
		return s_player.deathActive;
	}

	void QueueHit(unsigned refID, unsigned sourceRefID)
	{
		if (!refID) return;
		for (UInt32 i = 0; i < kHitSlots; ++i) {
			if ((UInt32)InterlockedCompareExchange(&s_hitQueue[i].refID, 0, 0)
				!= refID) continue;
			InterlockedExchange(&s_hitQueue[i].sourceRefID, (LONG)sourceRefID);
			return;
		}
		for (UInt32 i = 0; i < kHitSlots; ++i) {
			if (InterlockedCompareExchange(&s_hitQueue[i].refID,
				kHitQueueClaimed, 0) != 0) continue;
			InterlockedExchange(&s_hitQueue[i].sourceRefID, (LONG)sourceRefID);
			InterlockedExchange(&s_hitQueue[i].refID, (LONG)refID);
			return;
		}
	}

	void UpdateHits(float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		for (UInt32 i = 0; i < kHitSlots; ++i)
			UpdateHorseHit(s_horseHits[i], dt);
		for (UInt32 i = 0; i < kHitSlots; ++i) {
			LONG queued = InterlockedCompareExchange(&s_hitQueue[i].refID, 0, 0);
			if (!queued || queued == kHitQueueClaimed) continue;
			if (InterlockedCompareExchange(&s_hitQueue[i].refID,
				kHitQueueClaimed, queued) != queued)
				continue;
			UInt32 sourceRefID = (UInt32)InterlockedExchange(
				&s_hitQueue[i].sourceRefID, 0);
			InterlockedExchange(&s_hitQueue[i].refID, 0);
			UInt32 refID = (UInt32)queued;
			TESForm* form = Drivables::LookupForm(refID);
			Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!horse || horse->IsDeleted() || !horse->parentCell || horse->GetDead()
				|| !horse->baseForm || horse->baseForm->typeID != kFormType_TESCreature
				|| !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)) continue;
			if (!s_hitBuildAttempted) s_hitBuildOk = BuildHitForms();
			if (!s_hitBuildOk) continue;
			UInt8 clip = SelectHitClip(horse, sourceRefID);
			Rider* mounted = MountedRider(refID);
			if (!mounted) {
				BeginHorseHit(horse, clip);
				continue;
			}
			TESForm* riderForm = Drivables::LookupForm(mounted->riderRefID);
			Actor* rider = riderForm && riderForm->IsActor() ? (Actor*)riderForm : nullptr;
			BeginHitRider(*mounted, rider, horse, clip);
		}
	}

	bool ReleaseJumpForFall(PlayerCharacter* player, Actor* horse)
	{
		Rider& r = s_player;
		if (!r.active || !player || !horse || player->refID != r.riderRefID
			|| horse->refID != r.horseRefID || !HorseAction::Active(r.action)
			|| !IsJumpAction(r.action.id)) return false;
		//keep the original win32 horse-before-rider getter order.
		AnimData* horseData = HorseAnimData(horse);
		AnimData* riderData = BodyAnimData(r, player);
		auto continuation = CapturePair(player, horse, riderData, horseData);
		if (!StopActionForms(riderData, horseData, r.action.id) || !continuation.Current()) return false;
		ResetActionState(r);
		r.currentClip = kNoClip;
		r.current = nullptr;
		r.seenActive = false;
		return true;
	}

	bool Stumble(PlayerCharacter* player, Actor* horse)
	{
		if (!player || !horse || !horse->baseForm || !Drivables::HorseAppearance::IsBase(horse->baseForm->refID)
			|| s_player.horseRefID != horse->refID) return false;
		if (!s_hitBuildAttempted) s_hitBuildOk = BuildHitForms();
		return s_hitBuildOk && BeginHitRider(s_player, player, horse, HorseHitDirection::kFrontLeft);
	}

	void QueueDeath(unsigned refID)
	{
		if (!refID || !SetDeathHold((UInt32)refID, true)) return;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if ((UInt32)InterlockedCompareExchange(&s_deathQueue[i], 0, 0) == refID)
				return;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if (InterlockedCompareExchange(&s_deathQueue[i], (LONG)refID, 0) == 0)
				return;
		SetDeathHold((UInt32)refID, false);
	}

	void UpdateDeaths(float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			UpdateHorseDeath(s_horseDeaths[i], dt);
		for (UInt32 i = 0; i < kDeathSlots; ++i) {
			UInt32 refID = (UInt32)InterlockedExchange(&s_deathQueue[i], 0);
			if (!refID) continue;
			if (IsMountedHorseRef(refID)) {
				if (s_player.horseRefID != refID) SetDeathHold(refID, false);
				continue;
			}
			TESForm* form = Drivables::LookupForm(refID);
			if (!form || !form->IsActor() || !BeginHorseDeath((Actor*)form))
				SetDeathHold(refID, false);
		}
	}

	bool HoldsDeathRagdoll(unsigned refID)
	{
		if (!refID) return false;
		for (UInt32 i = 0; i < kDeathSlots; ++i)
			if ((UInt32)InterlockedCompareExchange(&s_deathHolds[i], 0, 0) == refID)
				return true;
		return false;
	}

	void ResetDeaths()
	{
		ResetAutonomous();
		for (UInt32 i = 0; i < kDeathSlots; ++i) {
			InterlockedExchange(&s_deathQueue[i], 0);
			InterlockedExchange(&s_deathHolds[i], 0);
			s_horseDeaths[i] = HorseDeath();
		}
		for (UInt32 i = 0; i < kHitSlots; ++i) {
			InterlockedExchange(&s_hitQueue[i].refID, 0);
			InterlockedExchange(&s_hitQueue[i].sourceRefID, 0);
			s_horseHits[i] = HorseHit();
		}
		s_player.deathActive = false;
		ClearHitState(s_player);
		for (UInt32 i = 0; i < Drivables::kMaxAiSessions; ++i) {
			s_ai[i].deathActive = false;
			ClearHitState(s_ai[i]);
		}
	}

	void End(PlayerCharacter* pc)
	{
		HorseAnimTrace::End("dismount");
		HorseHoofContact::Reset("dismount");
		EndRider(s_player, pc);
	}

	bool Active()
	{
		return InterlockedCompareExchange(&s_activeSnapshot, 0, 0) != 0;
	}

	bool ActionActive()
	{
		return s_player.hitActive || HorseAction::Active(s_player.action);
	}

	bool ActionCoasts()
	{
		return s_player.hitActive || ActionCoastsRider(s_player);
	}

	bool JumpActionActive()
	{
		return HorseAction::Active(s_player.action) && IsJumpAction(s_player.action.id);
	}
	bool RearActionActive()
	{
		return HorseAction::Active(s_player.action) && IsRearAction(s_player.action.id);
	}
	float JumpVelocityScale()
	{
		return s_player.action.id == kRearJump
			? HorseRearJump::VelocityScale(Drivables::s_cur->cfg.mountRearJumpHeightMult) : 1.0f;
	}

	bool CanPairJump()
	{
		return Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg) && CanPairJumpRider(s_player);
	}

	bool TakeJumpLaunch()
	{
		return TakeJumpLaunchRider(s_player);
	}

	bool ApplyVisual(PlayerCharacter* pc)
	{
		if (!ApplyVisualRider(s_player, pc)) return false;
		if (pc->byte64C && DialogMenu::Get()) {
			//the skinned face sits outside the seat pivot and still bounds the unseated pose
			static NiFixedString name = NiFixedString::Intern("BSFaceGenNiNodeSkinned");
			auto* root = pc->GetRefNiNode();
			if (auto* face = root ? root->GetObjectByName(&name) : nullptr)
				face->UpdateTransformAndBounds(NiUpdateData{});
		}
		return true;
	}

	bool FacingYaw(float& out)
	{
		if (!s_player.active || !s_player.lastTargetValid) return false;
		float x = s_player.lastTargetRotation.cr[0][1];
		float y = s_player.lastTargetRotation.cr[1][1];
		float length = sqrtf(x * x + y * y);
		if (!std::isfinite(length) || length < 0.0001f) return false;
		out = atan2f(x / length, y / length);
		return std::isfinite(out);
	}

	bool SeatWorld(NiVector3& out)
	{
		return SeatWorldRider(s_player, out);
	}

	bool FirstPersonCameraPosition(PlayerCharacter* pc, NiVector3& out)
	{
		if (!pc || pc->IsThirdPerson() || !s_player.active || !s_player.visualActive
			|| (s_player.lastPOV != kMountedBodyView && s_player.lastPOV != kMountedWeaponView
				&& s_player.lastPOV != kMountingView))
			return false;
		AnimData* anim = BodyAnimData(s_player, pc);
		NiNode* body = pc->GetRefNiNode();
		if (!anim || !anim->nHead || !body || body != s_player.riderSceneRoot) return false;
		return Drivables::RiderFirstPerson::EyePosition(anim->nHead, body, pc->rotation.z, out);
	}

	void ApplyFallbackVisual(PlayerCharacter* pc)
	{
		SetVisibility(s_player, pc, false);
	}

	static Rider* AiRider(unsigned index)
	{
		return index < Drivables::kMaxAiSessions ? &s_ai[index] : nullptr;
	}

	static bool StoredAiSceneReady(Rider& r)
	{
		TESForm* riderForm = r.riderRefID ? Drivables::LookupForm(r.riderRefID) : nullptr;
		TESForm* horseForm = r.horseRefID ? Drivables::LookupForm(r.horseRefID) : nullptr;
		Actor* rider = riderForm && riderForm->IsActor() ? (Actor*)riderForm : nullptr;
		TESObjectREFR* horse = horseForm && horseForm->IsActor()
			? (TESObjectREFR*)horseForm : nullptr;
		return AiSceneReady(r, rider, horse);
	}

	bool AiBegin(unsigned index, Actor* rider, TESObjectREFR* horse, bool fromRight)
	{
		Rider* r = AiRider(index);
		if (!r) return false;
		r->fromRight = fromRight;
		return BeginRider(*r, rider, horse, true);
	}

	bool AiReady(unsigned index, Actor* rider, TESObjectREFR* horse)
	{
		Rider* r = AiRider(index);
		return r && (r->active ? AiSceneReady(*r, rider, horse)
			: StableAiPair(rider, horse));
	}

	void AiSuspend(unsigned index)
	{
		if (Rider* r = AiRider(index)) SuspendRider(*r);
	}

	float AiBeginDismountClip(unsigned index, bool fromRight)
	{
		Rider* r = AiRider(index);
		if (!r) return 0;
		r->fromRight = fromRight;
		return BeginDismountClipFor(*r);
	}

	bool AiMountClipActive(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended && r->mountHold > 0;
	}

	bool AiDismountClipActive(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended && r->dismountHold > 0;
	}

	void AiUpdate(unsigned index, Actor* rider, TESObjectREFR* horse,
		const Signals& signals, float dt)
	{
		if (Rider* r = AiRider(index)) {
			auto continuation = CapturePair(rider, horse);
			HorseSaddleGun::Tick(r->slot, dt);
			Signals effective = signals;
			if (!Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg)) {
				effective.pivot = 0;
				effective.rear = false;
				effective.canRear = false;
				effective.jumpTakeoff = false;
			}
			UpdateRider(*r, rider, horse, effective, dt);
			if (!continuation.Current()) return;
			UpdateMotion(*r, rider, horse, effective, dt);
			if (!continuation.Current()) return;
			UpdateSlope(*r, signals, dt);
		}
	}

	bool AiUpdateGroundContact(unsigned index, bool grounded, bool airborne, bool jumping, float dt)
	{
		Rider* r = AiRider(index);
		return r && r->active && StoredAiSceneReady(*r)
			&& UpdateGroundContactFor(*r, grounded, airborne, jumping, dt);
	}

	static bool EndAiRider(unsigned index)
	{
		Rider* r = AiRider(index);
		if (!r) return true;
		TESForm* form = r->riderRefID ? Drivables::LookupForm(r->riderRefID) : nullptr;
		return EndRider(*r, form && form->IsActor() ? (Actor*)form : nullptr);
	}

	void AiEnd(unsigned index)
	{
		EndAiRider(index);
	}

	bool AiEndChecked(unsigned index)
	{
		return EndAiRider(index);
	}

	void AiEndAll()
	{
		for (unsigned i = 0; i < Drivables::kMaxAiSessions; ++i)
			if ((s_ai[i].active || s_ai[i].horseRefID) && !EndAiRider(i)) return;
	}

	static float RiderSaddleHeight(const Rider& r)
	{
		if (!r.active || !r.saddle || !r.horseRefID) return 0;
		TESForm* form = Drivables::LookupForm(r.horseRefID);
		TESObjectREFR* horse = form && form->IsActor() ? (TESObjectREFR*)form : nullptr;
		if (!horse) return 0;
		float height = r.saddle->m_transformWorld.translate.z - horse->position.z;
		return std::isfinite(height) && height > 0 ? height : 0;
	}

	float SaddleHeight()
	{
		return RiderSaddleHeight(s_player);
	}

	float AiSaddleHeight(unsigned index)
	{
		Rider* r = AiRider(index);
		return r ? RiderSaddleHeight(*r) : 0;
	}

	bool AiActive(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active;
	}

	bool AiActionActive(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended && HorseAction::Active(r->action);
	}

	bool AiActionCoasts(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended && ActionCoastsRider(*r);
	}

	bool AiJumpActionActive(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended
			&& HorseAction::Active(r->action) && IsJumpAction(r->action.id);
	}

	bool AiCanPairJump(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended && Drivables::MountAbility::HorseBody(Drivables::s_cur->cfg) && CanPairJumpRider(*r);
	}

	bool AiTakeJumpLaunch(unsigned index)
	{
		Rider* r = AiRider(index);
		return r && r->active && !r->suspended && TakeJumpLaunchRider(*r);
	}

	bool AiApplyVisual(unsigned index, Actor* rider)
	{
		Rider* r = AiRider(index);
		return r && ApplyVisualRider(*r, rider);
	}

	bool AiSeatWorld(unsigned index, NiVector3& out)
	{
		Rider* r = AiRider(index);
		return r && r->active && StoredAiSceneReady(*r) && SeatWorldRider(*r, out);
	}
}

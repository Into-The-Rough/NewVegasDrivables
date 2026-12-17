#include "dynamics/VehiclePresentation.h"
#include "BucketLoader.h"
#include "camera/RiderFirstPerson.h"
#include "nvse/GameAPI.h"
#include "RideControls.h"
#include "NativeTravellerFollow.h"
#include "HorseLead.h"
#include "CowboyLasso.h"
#include "VehicleProfiles.h"
#include "drivables/RideContinuation.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/CarAnim.h"
#include "drivables/IdleCleanup.h"
#include "drivables/IdleHandover.h"
#include "drivables/CycleAnim.h"
#include "drivables/CycleMountPose.h"
#include "drivables/CycleMountEntry.h"
#include "drivables/BarPosture.h"
#include "drivables/RaceDynamite.h"
#include "drivables/DeckAnim.h"
#include "drivables/DeckGrindRuntime.h"
#include "drivables/DeckGrabRuntime.h"
#include "dynamics/DeckGrab.h"
#include "dynamics/DeckCalm.h"
#include "dynamics/DeckSwitch.h"
#include "drivables/DeckSpinRuntime.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/RiderIK.h"
#include "dynamics/CycleContact.h"
#include "dynamics/MotorcycleDab.h"
#include "dynamics/RiderAlignment.h"
#include "dynamics/GroundEvidence.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/Kickstart.h"
#include "dynamics/KickstartPolicy.h"
#include "drivables/DriveCamera.h"
#include "drivables/HorseGunPose.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseExitContact.h"
#include "drivables/HorseExitPose.h"
#include "drivables/HorsePetting.h"
#include "drivables/RiderArmIK.h"
#include "drivables/WheelchairRider.h"
#include "dynamics/WheelchairPose.h"
#include "drivables/RiderAnim.h"
#include "drivables/DriverSeatScale.h"
#include "drivables/RiderVisualDiag.h"
#include "drivables/CompanionPassenger.h"
#include "drivables/OneBody.h"
#include "drivables/SeatArmedPose.h"
#include "drivables/SeatNodeEpoch.h"
#include "drivables/RiderOverlayNodes.h"
#include "drivables/SeatedRootPose.h"
#include "drivables/PlayerSeat.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/SupportRide.h"
#include "drivables/HavokMotionApi.h"
#include "drivables/SteadyFrame.h"
#include "src/BuildMode.h"

namespace Drivables
{
	UInt32 SeatNodeEpoch::g_current = 1;
	static NiAVObject* FindNode(NiNode* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root->GetObjectByName(&key);
	}
	//pre-order with the first match per name, the order NiNode::GetObjectByName (0xA5E560) searches in
	static void WalkNodes(NiAVObject* object, const char* const* keys, NiAVObject** out, UInt32 count, UInt32& missing)
	{
		if (const char* name = *(const char**)((UInt8*)object + 0x8))
			for (UInt32 i = 0; i < count; ++i)
				if (!out[i] && keys[i] == name) {
					out[i] = object;
					--missing;
				}
		NiNode* node = missing ? object->GetNiNode() : nullptr;
		if (!node) return;
		NiAVObject** kids = *(NiAVObject***)((UInt8*)node + 0xA0);
		UInt16 end = *(UInt16*)((UInt8*)node + 0xA6);
		for (UInt16 i = 0; kids && i < end && missing; ++i)
			if (kids[i]) WalkNodes(kids[i], keys, out, count, missing);
	}
	//keys are interned on first use and the reference is kept for the process
	static void FindNodes(NiNode* root, const char* const* names, const char** keys, UInt32 count, NiAVObject** out)
	{
		if (!keys[0])
			for (UInt32 i = 0; i < count; ++i)
				keys[i] = ((const char*(__cdecl*)(const char*))kAddr_InternString)(names[i]);
		memset(out, 0, count * sizeof(NiAVObject*));
		UInt32 missing = count;
		if (root) WalkNodes(root, keys, out, count, missing);
	}
	static void RefreshBicycleRiderNodes(BicycleRider& r, NiNode* root);
	static void RefreshBicycleVehicleNodes(BicycleRider& r, TESObjectREFR* veh);

	constexpr UInt32 kFormID_ChairDynamicIdle = 0x00003BCB;
	constexpr UInt32 kFormID_RustyBicycleBaseLow = 0x00000AE6;
	constexpr UInt32 kFormID_MotorcycleBaseLow = 0x00000AE9;
	constexpr UInt32 kFormID_ApocalypticBuggyBaseLow = 0x00000ADB;
	constexpr UInt32 kFormID_HotrodBaseLow = 0x00000ADF;
	constexpr UInt32 kFormID_OldRustyCarBaseLow = 0x00000AF3;
	constexpr UInt32 kFormID_Buggy736BaseLow = 0x00000AF8;
	constexpr UInt32 kFormID_CorvegaBaseLow = 0x00000AFB;
	constexpr UInt32 kFormID_TruckFlatbedBaseLow = 0x00000AFE;
	constexpr UInt32 kFormID_TruckArmyBaseLow = 0x00000CF7;
	constexpr UInt32 kFormID_TruckFireBaseLow = 0x00000CFC;
	constexpr UInt32 kFormID_WheelchairBaseLow = 0x00000B01;
	constexpr UInt32 kFormID_HighwaymanBaseLow = 0x00000B03;
	constexpr UInt32 kFormID_PatrolCarBaseLow = 0x00000B10;
	constexpr UInt32 kFormID_GolfCartBaseLow = 0x00000B14;
	constexpr UInt32 kFormID_DeathCarBaseLow = 0x00000B17;
	constexpr UInt32 kFormID_HopperBaseLow = 0x00000B26;
	constexpr UInt32 kFormID_PogoBaseLow = 0x00000B2A;
	constexpr UInt32 kFormID_HoverBikeBaseLow = 0x00000B2D;


	static BicycleRider s_player;
	static DriverSeatScale s_driverSeatScale;
	static Sound s_bicycleBreath;
	BicycleRider& PlayerRider() { return s_player; }
	static UInt32 s_riderPoseFrame = 0;
	void BeginRiderPoseFrame()
	{
		s_riderPoseFrame++;
	}
	UInt32 RiderPoseFrame() { return s_riderPoseFrame; }

	static BicycleRider s_aiRiders[kMaxAiSessions];
	static bool s_aiRiderActive[kMaxAiSessions];

	BicycleRider& AiRider(UInt32 bank)
	{
		return s_aiRiders[bank < kMaxAiSessions ? bank : 0];
	}

	bool AiRiderActive(UInt32 bank)
	{
		return bank < kMaxAiSessions && s_aiRiderActive[bank];
	}

	void SetAiRiderActive(UInt32 bank, bool active)
	{
		if (bank >= kMaxAiSessions) return;
		s_aiRiderActive[bank] = active;
		if (!active) {
			RiderVisualDiag::Forget(s_aiRiders[bank]);
			s_aiRiders[bank] = BicycleRider();
		}
	}

	//mirrors the player's order in the camera hook: pivot, grips when the pack owns
	//the bars, the breathing bob before the leg solve so planted feet flex the knees
	void ApplyAiRiderVisual(UInt32 bank, Actor* driver)
	{
		if (!AiRiderActive(bank) || !driver) return;
		BicycleRider& r = s_aiRiders[bank];
		//the pre sample reads the cached nodes, trust them for this callback first
		RefreshBicycleRiderNodes(r, driver->GetRefNiNode());
		RiderVisualDiag::PassBegin(r, driver, _ReturnAddress());
		bool applied = r.worldValid && ApplyBicycleRiderVisual(r, driver);
		if (applied) {
			bool freeBody = r.cyclePack && CycleAnim::FreeBody(*r.cyclePack);
			bool packBars = r.cyclePack && CycleAnim::Active(*r.cyclePack);
			if (!freeBody && r.motorcycle) ApplyBicyclePedalPose(r, driver);
			if (!freeBody && (packBars || r.motorcycle)) ApplyBicycleGripPose(r, driver);
			ApplyRiderAmbientMotion(r, driver);
			if (!freeBody && !r.motorcycle) ApplyBicyclePedalPose(r, driver);
		}
		RiderVisualDiag::PassEnd(r, driver, applied);
	}
	static bool IsPlayerRider(Actor* actor)
	{
		return actor && actor == (Actor*)PlayerCharacter::GetSingleton();
	}
	static void FitPlayerDriver(NiNode* pivot, Actor* rider)
	{
		s_driverSeatScale.Apply(pivot, s_playerSession.driving && s_playerSession.cfg.fitShortDriver && !s_playerSession.cfg.livingMount && IsPlayerRider(rider));
	}

	static bool UsesDefaultHopperSeat(Actor* actor)
	{
		return IsPlayerRider(actor) && s_cfg.hopper && !s_cfg.bodyIdleLow
			&& s_seatedRiderIdleFormID == kFormID_ChairDynamicIdle;
	}
	//a drawn weapon and the pip-boy both stop the chair idle, the cached seat holds the body meanwhile
	static bool HopperSeatBusy(Actor* actor)
	{
		BaseProcess* process = actor ? actor->baseProcess : nullptr;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return s_dbDrawn || (ui && ui->pipBoyMode) || (process && (process->GetWantsWeaponOut() || process->IsWeaponOut()));
	}
	static const char* const s_hopperSeatBoneNames[] = {
		"Bip01 NonAccum", "Bip01 Pelvis",
		"Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 L Toe0",
		"Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot", "Bip01 R Toe0",
		"Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
		"Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand",
		"Bip01 L Thumb1", "Bip01 L Thumb11", "Bip01 L Thumb12",
		"Bip01 L Finger1", "Bip01 L Finger11", "Bip01 L Finger12",
		"Bip01 L Finger2", "Bip01 L Finger21", "Bip01 L Finger22",
		"Bip01 L Finger3", "Bip01 L Finger31", "Bip01 L Finger32",
		"Bip01 L Finger4", "Bip01 L Finger41", "Bip01 L Finger42",
		"Bip01 L ForeTwist", "Bip01 LUpArmTwistBone"
	};
	constexpr UInt32 kHopperSeatBoneCount = sizeof s_hopperSeatBoneNames
		/ sizeof s_hopperSeatBoneNames[0];
	constexpr UInt32 kHopperSeatAnchorCount = 13;
	constexpr UInt8 kHopperSeatSettleFrames = 3;
	constexpr float kHopperSeatTranslationToleranceSq = 4.0f;
	constexpr float kHopperSeatRotationToleranceSq = 0.15f;
	static NiNode* s_hopperSeatRoot = nullptr;
	static NiAVObject* s_hopperSeatNodes[kHopperSeatBoneCount] = {};
	static NiMatrix33 s_hopperSeatRotations[kHopperSeatBoneCount] = {};
	static NiVector3 s_hopperSeatTranslations[kHopperSeatBoneCount] = {};
	static bool s_hopperSeatNodesResolved = false;
	static UInt32 s_hopperSeatEpoch = 0;
	static bool s_hopperSeatNodesReady = false;
	static bool s_hopperSeatPoseValid = false;
	static bool s_hopperSeatCaptureLogged = false;
	static bool s_hopperSeatHold = false;
	static UInt8 s_hopperSeatSettledFrames = 0;
	//the chair idle restarts from its first frame and keeps moving, the held pose blends into it
	constexpr UInt8 kHopperSeatBlendFrames = 12;
	static UInt8 s_hopperSeatBlendFrames = 0;

	static void ResetHopperSeatPose()
	{
		s_hopperSeatRoot = nullptr;
		memset(s_hopperSeatNodes, 0, sizeof s_hopperSeatNodes);
		s_hopperSeatNodesResolved = false;
		s_hopperSeatNodesReady = false;
		s_hopperSeatPoseValid = false;
		s_hopperSeatCaptureLogged = false;
		s_hopperSeatHold = false;
		s_hopperSeatSettledFrames = 0;
	}

	static bool FindHopperSeatNodes(NiNode* root, bool log)
	{
		static const char* s_keys[kHopperSeatBoneCount] = {};
		FindNodes(root, s_hopperSeatBoneNames, s_keys, kHopperSeatBoneCount, s_hopperSeatNodes);
		for (UInt32 i = 0; i < kHopperSeatBoneCount; ++i)
			if (!s_hopperSeatNodes[i]) {
				if (log) Log("driver body hopper seat bone %s missing", s_hopperSeatBoneNames[i]);
				return false;
			}
		return true;
	}

	static bool ResolveHopperSeatNodes(NiNode* root)
	{
		if (root != s_hopperSeatRoot) {
			ResetHopperSeatPose();
			s_hopperSeatRoot = root;
		}
		if (s_hopperSeatNodesReady && SeatNodeEpoch::Stale(s_hopperSeatEpoch))
			s_hopperSeatNodesReady = FindHopperSeatNodes(root, false);
		if (s_hopperSeatNodesResolved) return s_hopperSeatNodesReady;
		s_hopperSeatNodesResolved = true;
		if (!FindHopperSeatNodes(root, true)) return false;
		s_hopperSeatEpoch = SeatNodeEpoch::g_current;
		s_hopperSeatNodesReady = true;
		Log("driver body hopper seat nodes ready");
		return true;
	}

	static bool HopperSeatTransformFinite(NiAVObject* node)
	{
		if (!node) return false;
		const float* rotation = node->m_transformLocal.rotate;
		for (UInt32 i = 0; i < 9; ++i)
			if (!std::isfinite(rotation[i])) return false;
		const NiVector3& translation = node->m_transformLocal.translate;
		return std::isfinite(translation.x) && std::isfinite(translation.y)
			&& std::isfinite(translation.z);
	}

	static bool CaptureHopperSeatPose()
	{
		for (UInt32 i = 0; i < kHopperSeatBoneCount; ++i)
			if (!HopperSeatTransformFinite(s_hopperSeatNodes[i])) return false;
		for (UInt32 i = 0; i < kHopperSeatBoneCount; ++i) {
			s_hopperSeatRotations[i] = s_hopperSeatNodes[i]->m_transformLocal.rotate;
			s_hopperSeatTranslations[i] = s_hopperSeatNodes[i]->m_transformLocal.translate;
		}
		s_hopperSeatPoseValid = true;
		if (!s_hopperSeatCaptureLogged) {
			s_hopperSeatCaptureLogged = true;
			Log("driver body hopper seat cached %u bones", kHopperSeatBoneCount);
		}
		return true;
	}

	static bool HopperSeatPoseSettled()
	{
		for (UInt32 i = 0; i < kHopperSeatAnchorCount; ++i) {
			NiAVObject* node = s_hopperSeatNodes[i];
			if (!HopperSeatTransformFinite(node)) return false;
			NiVector3 delta = {
				node->m_transformLocal.translate.x - s_hopperSeatTranslations[i].x,
				node->m_transformLocal.translate.y - s_hopperSeatTranslations[i].y,
				node->m_transformLocal.translate.z - s_hopperSeatTranslations[i].z
			};
			if (delta.x * delta.x + delta.y * delta.y + delta.z * delta.z
				> kHopperSeatTranslationToleranceSq)
				return false;
			const float* current = node->m_transformLocal.rotate;
			const float* seated = s_hopperSeatRotations[i];
			float rotationError = 0;
			for (UInt32 n = 0; n < 9; ++n) {
				float difference = current[n] - seated[n];
				rotationError += difference * difference;
			}
			if (rotationError > kHopperSeatRotationToleranceSq) return false;
		}
		return true;
	}

	//the rider lags the ball: sinks on every launch and landing, thrown back by the kick
	static void HopperRiderLag(NiVector3& worldDelta, float worldRotation[9])
	{
		const HopperFeel::State& feel = s_cur->hopper.feel;
		worldDelta.z += feel.seat.position;
		if (feel.lean.position == 0) return;
		float heading = s_cur->planarMotion.fAlpha;
		float tilt[9];
		if (!HopperFeel::TiltMatrix(-feel.lean.position, sinf(heading), cosf(heading), tilt)) return;
		HopperFeel::Multiply(tilt, worldRotation, worldRotation);
	}

	static void ApplyHopperSeatPose(Actor* actor, NiNode* root)
	{
		if (!IsPlayerRider(actor)) return;
		if (!UsesDefaultHopperSeat(actor)) {
			if (s_hopperSeatRoot) ResetHopperSeatPose();
			return;
		}
		if (!ResolveHopperSeatNodes(root)) return;
		bool weaponBusy = HopperSeatBusy(actor);
		//a restarted idle crossfades in from the standing pose, the live bones are only worth
		//blending to once its sequence is animating on its own
		AnimData* animData = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		BSAnimGroupSequence* idleSequence = animData && animData->idleAnim
			? animData->idleAnim->agSequence
			: nullptr;
		bool idlePlaying = s_seatedRiderIdleActive && idleSequence
			&& idleSequence->state == NiControllerSequence::kState_Animating;
		if (!s_hopperSeatHold) {
			//the idle flag lags the engine by a frame, a capture on that frame would cache the
			//standing pose the stopped idle left behind and the hold would pin the wrong body
			if (!weaponBusy && idlePlaying)
				CaptureHopperSeatPose();
			if ((weaponBusy || !idlePlaying) && s_hopperSeatPoseValid) {
				s_hopperSeatHold = true;
				s_hopperSeatSettledFrames = 0;
				Log("driver body hopper seat hold active");
			}
		} else if (weaponBusy || !idlePlaying) {
			s_hopperSeatSettledFrames = 0;
			s_hopperSeatBlendFrames = 0;
		} else {
			bool settled = HopperSeatPoseSettled();
			s_hopperSeatSettledFrames = settled ? s_hopperSeatSettledFrames + 1 : 0;
			++s_hopperSeatBlendFrames;
			if (s_hopperSeatSettledFrames >= kHopperSeatSettleFrames
				|| s_hopperSeatBlendFrames >= kHopperSeatBlendFrames) {
				Log("driver body hopper seat hold released after %u frames%s",
					s_hopperSeatBlendFrames, settled ? ", settled" : ", blended");
				s_hopperSeatHold = false;
				s_hopperSeatSettledFrames = 0;
				s_hopperSeatBlendFrames = 0;
				CaptureHopperSeatPose();
				return;
			}
		}
		if (!s_hopperSeatHold || !s_hopperSeatPoseValid) return;
		float live = (float)s_hopperSeatBlendFrames / kHopperSeatBlendFrames;
		for (UInt32 i = 0; i < kHopperSeatBoneCount; ++i) {
			NiAVObject* node = s_hopperSeatNodes[i];
			if (live <= 0) {
				node->m_transformLocal.rotate = s_hopperSeatRotations[i];
				node->m_transformLocal.translate = s_hopperSeatTranslations[i];
				continue;
			}
			NiMatrix33 blended;
			BlendCameraRotation(s_hopperSeatRotations[i], node->m_transformLocal.rotate, live, blended);
			node->m_transformLocal.rotate = blended;
			const NiVector3& held = s_hopperSeatTranslations[i];
			NiVector3& t = node->m_transformLocal.translate;
			t.x = held.x + (t.x - held.x) * live;
			t.y = held.y + (t.y - held.y) * live;
			t.z = held.z + (t.z - held.z) * live;
		}
	}
	static bool CyclePackActive(const BicycleRider& r)
	{
		return r.cyclePack ? CycleAnim::Active(*r.cyclePack) : CycleAnim::Active();
	}
	//seat trim of the pack rider along the frame's forward and up, a profile that stands to ride adds its lift
	static void CyclePackTrim(const BicycleRider& r, float& forward, float& up)
	{
		float stand = r.cyclePack ? CycleAnim::StandWeight(*r.cyclePack) : CycleAnim::StandWeight();
		forward = s_cfg.bicycleStandForward * stand;
		up = s_cfg.bicycleAnimZ + s_cfg.bicycleStandRise * stand;
	}
	static bool DeckPackActive(const BicycleRider& r)
	{
		return r.deckPack ? DeckAnim::Active(*r.deckPack) : DeckAnim::Active();
	}

	//the pack's height trim less what its playing clip stands its feet over the stand pose's
	static float DeckPackZ(const BicycleRider& r)
	{
		return s_cfg.deckAnimZOff - (r.deckPack ? DeckAnim::RiderDrop(*r.deckPack) : DeckAnim::RiderDrop());
	}

	//the ollie arms from the sim's real jump, the action key default is unbound
	void NotifyDeckJump(BicycleRider& r)
	{
		if (r.deckStance) r.ollieTime = 0;
	}
	void NotifyDeckJump() { NotifyDeckJump(s_player); }
	//a seated driver's sockets and bounce spring, the player's set first, then one per ai bank
	struct DriverSockets {
		NiAVObject* footrestL = nullptr;
		NiAVObject* footrestR = nullptr;
		NiAVObject* gripL = nullptr;
		NiAVObject* gripR = nullptr;
		bool footFullLeg = false;
		bool gripOriented = false;
		float bounceOffset = 0;
		float bounceVel = 0;
		float bouncePrevZ = 0;
		float bouncePrevVz = 0;
		int bounceWarm = 0;
		float bouncePeak = 0;
		int bounceLogTimer = 0;
		bool resolved = false;
		bool poseLogged = false;
	};
	static DriverSockets s_driverSockets[kMaxAiSessions + 1];
	static BicycleRider s_aiDrivers[kMaxAiSessions];
	static DriverSockets& CurrentDriverSockets()
	{
		return s_driverSockets[IsAiBank(s_cur) ? (s_cur - s_aiSessions) + 1 : 0];
	}
	//an npc driving on the player's bank shares the player's caches and gets no socket pose
	static bool DriverSocketsOwned()
	{
		return IsAiBank(s_cur) || !s_aiDriving;
	}
#define s_driverFootrestL (CurrentDriverSockets().footrestL)
#define s_driverFootrestR (CurrentDriverSockets().footrestR)
#define s_driverGripL (CurrentDriverSockets().gripL)
#define s_driverGripR (CurrentDriverSockets().gripR)
#define s_driverFootFullLeg (CurrentDriverSockets().footFullLeg)
#define s_driverGripOriented (CurrentDriverSockets().gripOriented)
#define s_driverBounceOffset (CurrentDriverSockets().bounceOffset)
#define s_driverBounceVel (CurrentDriverSockets().bounceVel)
#define s_driverBouncePrevZ (CurrentDriverSockets().bouncePrevZ)
#define s_driverBouncePrevVz (CurrentDriverSockets().bouncePrevVz)
#define s_driverBounceWarm (CurrentDriverSockets().bounceWarm)
#define s_driverBouncePeak (CurrentDriverSockets().bouncePeak)
#define s_driverBounceLogTimer (CurrentDriverSockets().bounceLogTimer)
#define s_driverFootrestResolved (CurrentDriverSockets().resolved)
#define s_driverFootrestPoseLogged (CurrentDriverSockets().poseLogged)

	static NiNode* s_bicycleFirstPersonRoot = nullptr;
	static bool s_bicycleFirstPersonRootLogged = false;
	bool s_bicycleWeaponHolsterIssued = false;





	RootMotionFn s_originalRootMotion = nullptr;
	//per-session ai driver refIDs, the hook reads off the animation task threads
	static volatile LONG s_aiRootMotionDrivers[kMaxAiSessions] = {};
	//slot 0 is the player's mount, 1 + bank index an ai session's
	static volatile LONG s_livingMountRootMotionRefIDs[1 + kMaxAiSessions] = {};

	static void AddAiRootMotionDriver(UInt32 refID)
	{
		if (!refID) return;
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			LONG seen = InterlockedCompareExchange(&s_aiRootMotionDrivers[i], (LONG)refID, 0);
			if (seen == 0 || (UInt32)seen == refID) return;
		}
	}

	static void RemoveAiRootMotionDriver(UInt32 refID)
	{
		if (!refID) return;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			InterlockedCompareExchange(&s_aiRootMotionDrivers[i], 0, (LONG)refID);
	}

	static bool IsAiRootMotionDriver(UInt32 refID)
	{
		if (!refID) return false;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if ((UInt32)InterlockedCompareExchange(&s_aiRootMotionDrivers[i], 0, 0) == refID)
				return true;
		return false;
	}

	void ClearAiRootMotionDrivers()
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			InterlockedExchange(&s_aiRootMotionDrivers[i], 0);
	}

	void SetLivingMountRootMotionRef(unsigned slot, UInt32 refID)
	{
		if (slot > kMaxAiSessions) return;
		InterlockedExchange(&s_livingMountRootMotionRefIDs[slot], (LONG)refID);
	}

	CallDetour s_rootMotionDetour;
	RootMotionFn s_originalPlayerRootMotionRotated = nullptr;
	RootMotionFn s_originalPlayerRootMotionZeroZ = nullptr;
	CallDetour s_playerRootMotionRotatedDetour;
	CallDetour s_playerRootMotionZeroZDetour;
	static bool s_riderRootMotionLogged = false;

	static void FindBicycleHandGripNodes(BicycleHandGrip& grip, NiNode* root, unsigned found[2])
	{
		constexpr UInt32 kCount = 2 + BicycleHandPose::kBoneCount;
		static const char* s_names[kCount] = { "Bip01 L Hand", "Bip01 R Hand" };
		static const char* s_keys[kCount] = {};
		if (!s_names[2])
			for (UInt32 i = 0; i < BicycleHandPose::kBoneCount; ++i) s_names[2 + i] = BicycleHandPose::kBones[i].name;
		NiAVObject* nodes[kCount];
		FindNodes(root, s_names, s_keys, kCount, nodes);
		grip.hands[0] = nodes[0];
		grip.hands[1] = nodes[1];
		for (UInt32 i = 0; i < BicycleHandPose::kBoneCount; ++i) {
			grip.bones[i] = nodes[2 + i];
			if (grip.bones[i]) ++found[i / BicycleHandPose::kHandBones];
		}
	}
	static void RefreshBicycleHandGrip(BicycleHandGrip& grip, NiNode* root)
	{
		if (!grip.resolved || !root || root != grip.root || !SeatNodeEpoch::Stale(grip.epoch)) return;
		unsigned found[2] = {};
		FindBicycleHandGripNodes(grip, root, found);
	}
	static void RestoreBicycleHandGrip(BicycleHandGrip& grip, Actor* actor)
	{
		UInt32 written = grip.written;
		grip.written = 0;
		if (!written || !actor || actor->GetRefNiNode() != grip.root) return;
		RefreshBicycleHandGrip(grip, grip.root);
		bool changed[2] = {};
		for (UInt32 i = 0; i < BicycleHandPose::kBoneCount; ++i) {
			NiAVObject* node = grip.bones[i];
			if ((written & (1u << i)) && node
				&& !memcmp(&node->LocalRotate(), BicycleHandPose::kBones[i].rotation, sizeof(NiMatrix33))) {
				node->LocalRotate() = grip.base[i];
				changed[i / BicycleHandPose::kHandBones] = true;
			}
		}
		for (unsigned side = 0; side < 2; ++side)
			if (changed[side] && grip.hands[side]) UpdateSceneObject((UInt8*)grip.hands[side]);
	}
	static void ApplyBicycleHandGrip(BicycleHandGrip& grip, Actor* actor, NiNode* root,
		bool left, bool right)
	{
		RestoreBicycleHandGrip(grip, actor);
		if (!root || (!left && !right)) return;
		if (root != grip.root) {
			grip.root = root;
			grip.resolved = false;
		}
		RefreshBicycleHandGrip(grip, root);
		if (!grip.resolved) {
			grip.resolved = true;
			grip.epoch = SeatNodeEpoch::g_current;
			unsigned found[2] = {};
			FindBicycleHandGripNodes(grip, root, found);
			Log("bicycle finger grip: native 2hmaim pose, joints L %u/15 R %u/15", found[0], found[1]);
		}
		const bool active[2] = { left, right };
		for (UInt32 i = 0; i < BicycleHandPose::kBoneCount; ++i) {
			NiAVObject* node = grip.bones[i];
			if (!node || !active[i / BicycleHandPose::kHandBones]) continue;
			grip.base[i] = node->LocalRotate();
			memcpy(&node->LocalRotate(), BicycleHandPose::kBones[i].rotation, sizeof(NiMatrix33));
			grip.written |= 1u << i;
		}
		for (unsigned side = 0; side < 2; ++side)
			if (active[side] && grip.hands[side]) UpdateSceneObject((UInt8*)grip.hands[side]);
	}
	static void RestoreMotorcycleGrip(BicycleRider& r, Actor* actor)
	{
		unsigned count = r.gripArmCount;
		r.gripArmCount = 0;
		bool spineOwned = r.stuntSpineOwned;
		r.stuntSpineOwned = false;
		if ((!count && !spineOwned) || !actor || actor->GetRefNiNode() != r.nodesRoot) return;
		NiAVObject* nodes[] = {r.nodes.clavicleL,r.nodes.upperArmL,r.nodes.forearmL,r.nodes.handL,
			r.nodes.clavicleR,r.nodes.upperArmR,r.nodes.forearmR,r.nodes.handR};
		for (unsigned i=0;i<count;++i) if (nodes[i]
			&& !memcmp(&nodes[i]->LocalRotate(),&r.gripWritten[i],sizeof(NiMatrix33)))
			nodes[i]->LocalRotate() = r.gripBase[i];
		for (unsigned i=0;i<count;i+=kMotorcycleArmBones)
			if (nodes[i]) UpdateSceneObject((UInt8*)nodes[i]);
		if (spineOwned && r.nodes.spine
			&& !memcmp(&r.nodes.spine->LocalRotate(), &r.stuntSpineWritten, sizeof(NiMatrix33))) {
			r.nodes.spine->LocalRotate() = r.stuntSpineBase;
			UpdateSceneObject((UInt8*)r.nodes.spine);
		}
	}
	static NiNode* s_driverExitRoot = nullptr;
	bool NeutralizeBicycleRiderVisual(BicycleRider& r, Actor* actor)
	{
		if (&r == &s_player) s_driverSeatScale.Release();
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		RestoreBicycleHandGrip(r.handGrip, actor);
		RestoreMotorcycleGrip(r, actor);
		ReleaseRiderBones(r);
		if (!r.visualActive) return false;
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || root != r.sceneRoot || !r.visualPivot) {
			r.sceneRoot = nullptr;
			r.visualPivot = nullptr;
			r.visualActive = false;
			r.visualMissingLogged = false;
			return false;
		}
		if (IsPlayerRider(actor) && s_driverExitRoot == root) {
			ApplySeatedRiderExitBlend(actor);
			r.visualActive = false;
			return true;
		}
		r.visualPivot->m_transformLocal.translate = { 0, 0, 0 };
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&r.visualPivot->m_transformLocal.rotate, 0);
		UpdateSceneObject((UInt8*)r.visualPivot);
		r.visualActive = false;
		return true;
	}
	bool NeutralizeBicycleRiderVisual(PlayerCharacter* pc)
	{
		return NeutralizeBicycleRiderVisual(s_player, (Actor*)pc);
	}
	static void ResetBicycleRiderVisual(BicycleRider& r, Actor* actor)
	{
		NeutralizeBicycleRiderVisual(r, actor);
		r.handGrip.root = nullptr;
		r.handGrip.resolved = false;
		r.sceneRoot = nullptr;
		r.visualPivot = nullptr;
		r.motorcycleNonAccum = nullptr;
		r.visualActive = false;
		r.visualMissingLogged = false;
		r.nodes = {};
		r.nodesResolved = false;
		r.legNodes = {};
		r.legNodesResolved = false;
		r.gripPoseLogged = false;
		r.shoulderProbePass = 0;
		r.pedalPoseLogged = false;
	}
	static UInt32 s_driverSeatDiagFrames = 0;
	static NiNode* s_seatedRiderRestRoot = nullptr;
	static NiVector3 s_seatedRiderRestPelvis = {};
	static NiVector3 s_seatedRiderRestSpine = {};
	static bool s_seatedRiderRestValid = false;
	static NiTransform s_driverExitAnchor;
	static NiVector3 s_driverExitRestPelvis = {};
	static NiVector3 s_driverExitFullPelvis = {};
	static float s_driverAlignmentWeight = 0;
	static DWORD s_driverExitStart = 0;
	constexpr float kDriverExitFadeSeconds = 1.5f;

	static void ClearSeatedRiderRest()
	{
		s_seatedRiderRestRoot = nullptr;
		s_seatedRiderRestValid = false;
	}

	static void CaptureSeatedRiderRest(Actor* actor)
	{
		ClearSeatedRiderRest();
		if (!IsPlayerRider(actor)) return;
		NiNode* root = actor->GetRefNiNode();
		if (!root) return;
		NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "Bip01 Pelvis");
		NiAVObject* spine = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "Bip01 Spine");
		if (!pelvis || !spine) return;
		const NiVector3& pelvisLocal = pelvis->m_transformLocal.translate;
		const NiVector3& spineLocal = spine->m_transformLocal.translate;
		if (!std::isfinite(pelvisLocal.x) || !std::isfinite(pelvisLocal.y)
			|| !std::isfinite(pelvisLocal.z) || !std::isfinite(spineLocal.x)
			|| !std::isfinite(spineLocal.y) || !std::isfinite(spineLocal.z)) return;
		s_seatedRiderRestRoot = root;
		s_seatedRiderRestPelvis = pelvisLocal;
		s_seatedRiderRestSpine = spineLocal;
		s_seatedRiderRestValid = true;
	}

	static bool RestoreSeatedRiderRest(Actor* actor)
	{
		//stopping the idle retires the clip now, but its final translations survive until the
		//next animation update and would apply the get-out sidestep a second time
		if (!s_seatedRiderRestValid || !IsPlayerRider(actor)
			|| actor->GetRefNiNode() != s_seatedRiderRestRoot) return false;
		NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)s_seatedRiderRestRoot, "Bip01 Pelvis");
		NiAVObject* spine = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)s_seatedRiderRestRoot, "Bip01 Spine");
		if (!pelvis || !spine) return false;
		pelvis->m_transformLocal.translate = s_seatedRiderRestPelvis;
		spine->m_transformLocal.translate = s_seatedRiderRestSpine;
		return true;
	}

	static void RefreshSeatedRiderPivot(VehicleSessionState& bank, Actor* rider)
	{
		if (!bank.seatedRiderVisualPivot || !SeatNodeEpoch::Stale(bank.seatedRiderPivotEpoch)) return;
		NiNode* root = rider ? rider->GetRefNiNode() : nullptr;
		bank.seatedRiderVisualPivot = root && root == bank.seatedRiderSceneRoot
			? (NiNode*)FindNode(root, kRiderPivotName) : nullptr;
	}
	static void RefreshSeatedRiderVehicleNodes(TESObjectREFR* veh);

	static void ClearDriverExitBlend(Actor* pc)
	{
		NiNode* root = pc ? pc->GetRefNiNode() : nullptr;
		NiAVObject* pivot = root && root == s_driverExitRoot ? FindNode(root, kRiderPivotName) : nullptr;
		bool horse = HorseExitContact::Active();
		float floor = HorseExitContact::Floor();
		if (horse && (s_playerSession.driving || !HorseExitContact::Owns(pc, pivot))) pivot = nullptr;
		s_driverExitRoot = nullptr;
		s_driverAlignmentWeight = 0;
		if (horse) HorseExitPose::Clear(pc, root, pivot);
		HorseExitContact::Reset();
		if (!pivot) return;
		pivot->m_transformLocal.translate = {0, 0, 0};
		pivot->m_transformLocal.rotate = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		UpdateSceneObject((UInt8*)pivot);
		auto* player = PlayerCharacter::GetSingleton();
		if (horse && player && player->GetRefNiNode() == root) HorseExitContact::Trace(player, "release", floor);
	}

	void BeginSeatedRiderExitBlend(Actor* pc)
	{
		if (!IsPlayerRider(pc)) return;
		ClearDriverExitBlend(pc);
		SeatNodeEpoch::Begin();
		RefreshSeatedRiderPivot(s_playerSession, pc);
		const auto& player = s_playerSession;
		NiNode* root = pc->GetRefNiNode();
		bool cycle = CycleAnim::Active() && CycleAnim::Transition().kind == CycleTransition::kDismount;
		if (cycle) RefreshBicycleRiderNodes(s_player, root);
		NiAVObject* pivot = cycle ? s_player.visualPivot : player.seatedRiderVisualPivot;
		if (!root || root != (cycle ? s_player.sceneRoot : player.seatedRiderSceneRoot)
			|| !(cycle ? s_player.visualActive : player.seatedRiderVisualActive) || !pivot
			|| (!cycle && !CarAnim::TransitionAvailable(player.carAnim))) return;
		NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "Bip01 Pelvis");
		if (!pelvis || !s_seatedRiderRestValid || s_seatedRiderRestRoot != root) {
			Log("car transition exit alignment missing pelvis baseline");
			return;
		}
		s_driverExitRestPelvis = s_seatedRiderRestPelvis;
		s_driverExitFullPelvis = pelvis->m_transformLocal.translate;
		if (RiderAlignment::PoseWeight(s_driverExitFullPelvis, s_driverExitRestPelvis,
			s_driverExitFullPelvis, -1) <= 0) {
			Log("car transition exit alignment has no finite pose displacement");
			return;
		}
		//capture before the capsule teleport changes the parent. the visual anchor stays in world space
		s_driverExitAnchor = pivot->m_transformWorld;
		s_driverExitRoot = root;
		s_driverAlignmentWeight = 1;
		s_driverExitStart = GetTickCount();
		Log("car transition exit alignment follows sampled pelvis %.3f/%.3f/%.3f -> %.3f/%.3f/%.3f",
			s_driverExitFullPelvis.x, s_driverExitFullPelvis.y, s_driverExitFullPelvis.z,
			s_driverExitRestPelvis.x, s_driverExitRestPelvis.y, s_driverExitRestPelvis.z);
	}

	void BeginHorseRiderExitBlend(Actor* pc, const NiVector3& landing)
	{
		if (!IsPlayerRider(pc) || s_driverExitRoot || !s_playerSession.driving || !s_playerSession.cfg.livingMount) return;
		NiNode* root = pc->GetRefNiNode();
		auto* pivot = root ? FindNode(root, kRiderPivotName) : nullptr;
		auto* pelvis = pivot ? FindNode(root, "Bip01 Pelvis") : nullptr;
		if (!pelvis || !HorseExitContact::Capture(pc, root, pivot, landing)) return;
		HorseExitPose::Capture(pc, root, pivot);
		s_driverExitRestPelvis = {};
		s_driverExitFullPelvis = pelvis->m_transformLocal.translate;
		s_driverExitAnchor = pivot->m_transformWorld;
		s_driverExitRoot = root;
		s_driverAlignmentWeight = 1;
		s_driverExitStart = GetTickCount();
	}

	void ApplySeatedRiderExitBlend(Actor* pc)
	{
		if (!s_driverExitRoot) return;
		NiNode* root = pc ? pc->GetRefNiNode() : nullptr;
		if (!IsPlayerRider(pc) || root != s_driverExitRoot) {
			ClearDriverExitBlend(nullptr);
			return;
		}
		NiAVObject* pivot = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, kRiderPivotName);
		const bool horse = HorseExitContact::Active();
		if (horse && s_playerSession.driving && !HorseExitContact::Applied() && HorseExitContact::Owns(pc, pivot)
			&& GetTickCount() - s_driverExitStart < 100) return;
		if (horse && (s_playerSession.driving || !HorseExitContact::Owns(pc, pivot))) {
			ClearDriverExitBlend(nullptr);
			return;
		}
		NiAVObject* parent = pivot ? pivot->m_parent : nullptr;
		NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)((UInt8*)root, "Bip01 Pelvis");
		if (!parent || !pelvis) {
			ClearDriverExitBlend(pc);
			Log("car transition exit alignment lost its skeleton nodes");
			return;
		}
		//the idle record can disappear while its sampled translations still fade.
		//measure that displacement; never clear the pivot because a sequence lookup failed
		float weight = RiderAlignment::PoseWeight(pelvis->m_transformLocal.translate,
			s_driverExitRestPelvis, s_driverExitFullPelvis, s_driverAlignmentWeight);
		//a later pose such as prone moves the pelvis too, so the weight only falls and the fade ends it
		const auto now = GetTickCount();
		bool first = horse && !HorseExitContact::Applied();
		if (first) s_driverExitStart = now;
		float elapsed = (now - s_driverExitStart) * .001f;
		float fade = 1.0f - elapsed / kDriverExitFadeSeconds;
		float poseWeight = -1.f;
		if (horse) {
			poseWeight = HorseExitPose::Apply(pc, root, pivot, elapsed);
			auto* player = PlayerCharacter::GetSingleton();
			if (!player || player != pc || player->GetRefNiNode() != root || s_driverExitRoot != root
				|| s_playerSession.driving || !HorseExitContact::Owns(player, pivot)
				|| FindNode(root, kRiderPivotName) != pivot || pivot->m_parent != parent) return;
			weight = HorseExitContact::Weight(pc, root, pivot, weight);
			fade = 1.f - std::fmax(0.f, elapsed - .16f) / .24f;
		}
		if (weight > s_driverAlignmentWeight) weight = s_driverAlignmentWeight;
		if (weight > fade) weight = fade;
		if (weight <= 0 && poseWeight <= 0) {
			ClearDriverExitBlend(pc);
			Log("car transition exit alignment released at %s",
				fade <= 0 ? "the end of its fade" : "neutral sampled pelvis");
			return;
		}
		NiVector3 delta = RiderAlignment::WeightedDelta(s_driverExitAnchor.translate,
			parent->m_transformWorld.translate, weight);
		pivot->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		NiMatrix33 inverse, target;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col)
				inverse.cr[row][col] = parent->m_transformWorld.rotate.cr[col][row];
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&inverse, &target, &s_driverExitAnchor.rotate);
		NiMatrix33 identity = { 1,0,0, 0,1,0, 0,0,1 };
		BlendCameraRotation(identity, target, poseWeight >= 0.f ? poseWeight : weight, pivot->m_transformLocal.rotate);
		if (horse && !HorseExitContact::Place(pc, root, pivot, std::fmax(weight, poseWeight), fade)) {
			ClearDriverExitBlend(pc);
			return;
		}
		s_driverAlignmentWeight = weight;
		UpdateSceneObject((UInt8*)pivot);
		if (horse) {
			auto* player = PlayerCharacter::GetSingleton();
			if (player && player->GetRefNiNode() == root && HorseExitContact::Owns(player, pivot)) {
				if (first) HorseExitContact::Trace(player, "placed", HorseExitContact::Floor());
#if DRIVABLES_BUILD_MODE == 0
				else HorseExitContact::TraceBlend(player, poseWeight);
#endif
			}
		}
	}

	static void ResetSeatedRiderVisual(Actor* pc)
	{
		RefreshSeatedRiderPivot(*s_cur, pc);
		OccupantSway::Restore(s_cur->driverSway, pc ? pc->GetRefNiNode() : nullptr);
		s_cur->driverSway = {};
		if (s_seatedRiderVisualActive && pc && pc->GetRefNiNode() == s_seatedRiderSceneRoot
			&& s_seatedRiderVisualPivot) {
			if (IsPlayerRider(pc) && s_driverExitRoot == s_seatedRiderSceneRoot) {
				ApplySeatedRiderExitBlend(pc);
			}
			else {
				s_seatedRiderVisualPivot->m_transformLocal.translate = { 0, 0, 0 };
				((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
					&s_seatedRiderVisualPivot->m_transformLocal.rotate, 0);
				RestoreSeatedRiderRest(pc);
				UpdateSceneObject((UInt8*)s_seatedRiderVisualPivot);
			}
		}
		if (s_cur == &s_playerSession) ClearSeatedRiderRest();
		s_seatedRiderSceneRoot = nullptr;
		s_seatedRiderVisualPivot = nullptr;
		s_seatedRiderVisualActive = false;
		s_seatedRiderVisualMissingLogged = false;
		s_seatedRiderRootRefValid = false;
		if (s_cur == &s_playerSession) ResetHopperSeatPose();
	}

	static void CaptureDriverTraceNode(NiAVObject* object, DriverTraceNode& out)
	{
		out.object = object;
		if (!object) return;
		out.local = object->m_transformLocal.translate;
		out.world = object->m_transformWorld.translate;
		out.flags = object->m_flags;
	}

	void CaptureSeatedRiderTrace(Actor* pc, SeatedRiderTrace& out)
	{
		out = SeatedRiderTrace();
		RefreshSeatedRiderPivot(s_playerSession, pc);
		const VehicleSessionState& player = s_playerSession;
		NiNode* root = pc ? pc->GetRefNiNode() : nullptr;
		CaptureDriverTraceNode(root, out.root);
		if (root) {
			NiAVObject* nonAccum = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)((UInt8*)root, "Bip01 NonAccum");
			NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)((UInt8*)root, "Bip01 Pelvis");
			NiAVObject* spine = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)((UInt8*)root, "Bip01 Spine");
			CaptureDriverTraceNode(nonAccum, out.nonAccum);
			CaptureDriverTraceNode(pelvis, out.pelvis);
			CaptureDriverTraceNode(spine, out.spine);
		}
		NiAVObject* pivot = root == player.seatedRiderSceneRoot
			? player.seatedRiderVisualPivot : nullptr;
		if (root && root == s_driverExitRoot)
			pivot = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)((UInt8*)root, kRiderPivotName);
		CaptureDriverTraceNode(pivot, out.pivot);
		out.targetWorld = player.seatedRiderWorld;
		out.rootReference = player.seatedRiderRootRef;
		out.targetValid = player.seatedRiderWorldValid;
		out.visualActive = player.seatedRiderVisualActive;
		out.idleActive = player.seatedRiderIdleActive;
		out.rootReferenceValid = player.seatedRiderRootRefValid;
		out.carState = player.carAnim.machine.state;
		out.transition = player.carAnim.transition;
		out.transitionStage = player.carAnim.transitionStage;
		out.transitionTime = player.carAnim.transitionTime;
		out.transitionStageTime = player.carAnim.transitionStageTime;
		out.alignmentWeight = s_driverAlignmentWeight;
		out.exitBlendActive = s_driverExitRoot != nullptr;
		out.carFormID = player.carAnim.current ? player.carAnim.current->refID : 0;
		AnimData* animData = pc && pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		BSAnimGroupSequence* sequence = animData && animData->idleAnim
			? animData->idleAnim->agSequence : nullptr;
		BSAnimGroupSequence* movement = animData
			? animData->animSequence[AnimData::kSequence_Movement] : nullptr;
		out.idleFormID = animData && animData->idleAnim && animData->idleAnim->idleForm
			? animData->idleAnim->idleForm->refID : 0;
		if (sequence) {
			out.sequenceState = sequence->state;
			out.sequenceTime = sequence->lastScaledTime;
		}
		if (movement) {
			out.movementState = movement->state;
			out.movementTime = movement->lastScaledTime;
		}
	}

	static void BuildBicycleRiderRotation(const BicycleRider& r, NiMatrix33& out)
	{
		NiMatrix33 heading;
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&heading, s_heading);
		float cr = cosf(-r.roll), sr = sinf(-r.roll);
		float cp = cosf(-r.pitch), sp = sinf(-r.pitch);
		NiMatrix33 roll = { cr,0,sr, 0,1,0, -sr,0,cr };
		NiMatrix33 pitch = { 1,0,0, 0,cp,-sp, 0,sp,cp };
		NiMatrix33 pose;
		//base's +90 axis map turns the rig's x/y rotations into player -y/-x
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&roll, &pose, &pitch);
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&heading, &out, &pose);
	}
	//1 with the player's board drawn facing its travel, -1 half round, the sign a lean in the rider's own axes takes
	static float DeckLeanSign(const BicycleRider& r) { return &r == &s_player && s_cfg.deckPropulsion ? DeckSpinRuntime::Stance() : 1.0f; }

	static void BuildBicycleFrameTarget(BicycleRider& r, NiAVObject* frame, NiVector3& outWorld, NiMatrix33& outRotation)
	{
		NiVector3 frameWorld = frame->m_transformWorld.translate;
		NiMatrix33 frameRotation;
		frameRotation = frame->m_transformWorld.rotate;
		if (&r == &s_player) SteadyFrame::Rider(frameWorld, frameRotation);
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&frameRotation, &outRotation, &r.axisCorrection);
		NiVector3 local = { s_cfg.riderSideOffset, s_cfg.riderFwdOffset, s_cfg.riderZOffset };
		NiVector3 offset = {
			outRotation.cr[0][0] * local.x + outRotation.cr[0][1] * local.y + outRotation.cr[0][2] * local.z,
			outRotation.cr[1][0] * local.x + outRotation.cr[1][1] * local.y + outRotation.cr[1][2] * local.z,
			outRotation.cr[2][0] * local.x + outRotation.cr[2][1] * local.y + outRotation.cr[2][2] * local.z
		};
		outWorld = frameWorld;
		outWorld.x += offset.x;
		outWorld.y += offset.y;
		outWorld.z += offset.z;
	}
	constexpr float kSkeletonRootHeight = 67.77f;	//bip01 nonaccum z in the vanilla _male skeleton
	bool ApplyBicycleRiderVisual(BicycleRider& r, Actor* actor)
	{
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		RestoreBicycleHandGrip(r.handGrip, actor);
		BeginRiderBonePass(r);
		//restore only the limb rotations owned by the previous contact pass
		RestoreMotorcycleGrip(r, actor);
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root) return false;
		if (root != r.sceneRoot) {
			r.sceneRoot = root;
			r.visualPivot = nullptr;
			r.motorcycleNonAccum = nullptr;
			r.nodes = {};
			r.nodesResolved = false;
			r.ledger = RiderBoneLedger();
			r.legNodes = {};
			r.legNodesResolved = false;
			r.gripPoseLogged = false;
			r.shoulderProbePass = 0;
			r.pedalPoseLogged = false;
			r.visualActive = false;
			r.visualMissingLogged = false;
		}
		if (!r.visualPivot) {
			r.pivotEpoch = SeatNodeEpoch::g_current;
			NiFixedString boneKey = NiFixedString::Intern("Bip01 NonAccum");
			NiFixedString pivotKey = NiFixedString::Intern(kRiderPivotName);
			r.motorcycleNonAccum = root->GetObjectByName(&boneKey);
			r.visualPivot = (NiNode*)root->GetObjectByName(&pivotKey);
			if (!r.visualPivot)
				r.visualPivot = (NiNode*)SpliceNodeAbove(r.motorcycleNonAccum,kRiderPivotName);
			if (!r.visualPivot) {
				if (!r.visualMissingLogged) Log("bicycle rider visual pivot missing");
				r.visualMissingLogged = true;
				return false;
			}
			Log("bicycle rider visual pivot ready %p", r.visualPivot);
		}
		if (&r == &s_player) FitPlayerDriver(r.visualPivot, actor);
		NiAVObject* parent = r.visualPivot->m_parent;
		if (!parent) return false;
		if (r.vehicleFrameLive && r.vehicleFrame) {
			BuildBicycleFrameTarget(r, r.vehicleFrame, r.world, r.rotation);
			//imported packs are authored at standing height, the seat trim lifts them
			//onto the saddle without touching the ik basis or the legacy anims
			float trimForward = 0, trimUp = 0;
			if (CyclePackActive(r)) CyclePackTrim(r, trimForward, trimUp);
			if (trimForward != 0 || trimUp != 0) {
				const NiMatrix33& cr = r.rotation;
				r.world.x += cr.cr[0][1] * trimForward + cr.cr[0][2] * trimUp;
				r.world.y += cr.cr[1][1] * trimForward + cr.cr[1][2] * trimUp;
				r.world.z += cr.cr[2][1] * trimForward + cr.cr[2][2] * trimUp;
			}
			//the engine owns the nonaccum root height and leaves it wherever the player's
			//last animation had it, the seat trim assumes the skeleton's 67.8, lift the
			//difference so the pelvis lands where the trim says on every mount
			if (CyclePackActive(r) && r.motorcycleNonAccum) {
				float lift = kSkeletonRootHeight - r.motorcycleNonAccum->m_transformLocal.translate.z;
				if (std::isfinite(lift) && fabsf(lift) < 40.0f) {
					const NiMatrix33& cr = r.rotation;
					r.world.x += cr.cr[0][2] * lift;
					r.world.y += cr.cr[1][2] * lift;
					r.world.z += cr.cr[2][2] * lift;
				}
			}
			r.dabApplied = NiVector3(0, 0, 0);
			if (r.dabWeight > 0.001f) {
				float weight = r.dabWeight * CycleMountPose::SeatWeight(r, actor);
				r.dabApplied = {r.dabSlide.x * weight, r.dabSlide.y * weight, r.dabSlide.z * weight};
				r.world.x += r.dabApplied.x;
				r.world.y += r.dabApplied.y;
				r.world.z += r.dabApplied.z;
			}
			if (DeckPackActive(r)) {
				const NiMatrix33& tr = r.rotation;
				float trimZ = DeckPackZ(r);
				r.world.x += tr.cr[0][1] * s_cfg.deckAnimFwdOff + tr.cr[0][2] * trimZ;
				r.world.y += tr.cr[1][1] * s_cfg.deckAnimFwdOff + tr.cr[1][2] * trimZ;
				r.world.z += tr.cr[2][1] * s_cfg.deckAnimFwdOff + tr.cr[2][2] * trimZ;
			}
			//the kickflip roll spins the whole lean chain including the rider frame,
			//hold the level basis from the pop so the board flips under a steady rider
			if (s_cfg.deckPropulsion && s_cur->deckRide.flipTime > 0) {
				if (!r.flipHoldValid) {
					r.flipHoldRot = r.rotation;
					r.flipHoldValid = true;
				}
				r.rotation = r.flipHoldRot;
				NiVector3 seat = { s_cfg.riderSideOffset, s_cfg.riderFwdOffset, s_cfg.riderZOffset };
				const NiMatrix33& hold = r.flipHoldRot;
				r.world = r.vehicleFrame->m_transformWorld.translate;
				if (&r == &s_player) r.world.z += SteadyFrame::RiderLift();
				r.world.x += hold.cr[0][0] * seat.x + hold.cr[0][1] * seat.y + hold.cr[0][2] * seat.z;
				r.world.y += hold.cr[1][0] * seat.x + hold.cr[1][1] * seat.y + hold.cr[1][2] * seat.z;
				r.world.z += hold.cr[2][0] * seat.x + hold.cr[2][1] * seat.y + hold.cr[2][2] * seat.z;
			}
			else r.flipHoldValid = false;
		}
		//the seat basis is the bike's, every ik target reads it. a pack authored to
		//another convention yaws the body alone, never the basis the limbs solve in
		NiMatrix33 bodyRotation;
		bodyRotation = r.rotation;
		if (CyclePackActive(r) && s_cfg.bicycleAnimYaw != 0) {
			NiMatrix33 packYaw;
			((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
				&packYaw, s_cfg.bicycleAnimYaw * 0.0174532925f);
			((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
				&r.rotation, &bodyRotation, &packYaw);
		}
		if (DeckPackActive(r)) {
			float facing = (r.deckPack ? DeckAnim::RiderFacing(*r.deckPack) : DeckAnim::RiderFacing()) * DeckLeanSign(r);
			if (facing != 0) {
				//columns are the rider's right, forward and up
				float c = cosf(facing), s = sinf(facing);
				for (int row = 0; row < 3; row++) {
					float right = r.rotation.cr[row][0], forward = r.rotation.cr[row][1];
					bodyRotation.cr[row][0] = right * c + forward * s;
					bodyRotation.cr[row][1] = forward * c - right * s;
				}
			}
		}
		//keep the evaluated bip01/nonaccum pair; raw kf root values are not its live pose
		NiVector3 delta = {
			r.world.x - root->m_transformWorld.translate.x,
			r.world.y - root->m_transformWorld.translate.y,
			r.world.z - root->m_transformWorld.translate.z
		};
		r.visualPivot->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		NiMatrix33 parentInverse;
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++)
				parentInverse.cr[row][col] = parent->m_transformWorld.rotate.cr[col][row];
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&parentInverse, &r.visualPivot->m_transformLocal.rotate, &bodyRotation);
		if (IsPlayerRider(actor)) RiderOverlayNodes::Neutralize(r.visualPivot);
		UpdateSceneObject((UInt8*)r.visualPivot);
		r.visualActive = true;
		CycleMountEntry::Apply(actor, root, r.visualPivot);
		return true;
	}
	bool ApplyBicycleRiderVisual(PlayerCharacter* pc)
	{
		return ApplyBicycleRiderVisual(s_player, (Actor*)pc);
	}
	//no hit means no floor, including the ankle ik consumers of this value. on a steep
	//support surface the vertical probes find the track around the car, not a floor
	static float RiderGroundZ()
	{
		if (SupportRide::OffLevel()) return GroundEvidence::kNoGround;
		return GroundEvidence::Read(s_cur->springs.fGndZ, s_fPhHit).lowest;
	}

	static void BuildSeatedRiderTarget(NiAVObject* frame)
	{
		NiTransform seat;
		if (BucketLoader::SeatPose(ResolveVehicleRef(), seat)) {
			((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
				&seat.rotate, &s_seatedRiderRotation, &s_seatedRiderAxisCorrection);
			s_seatedRiderWorld = seat.translate;
			s_seatedRiderWorldValid = true;
			return;
		}
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&frame->m_transformWorld.rotate, &s_seatedRiderRotation, &s_seatedRiderAxisCorrection);
		const NiVector3& local = s_seatedRiderSeatLocal;
		NiVector3 offset = {
			frame->m_transformWorld.rotate.cr[0][0] * local.x
				+ frame->m_transformWorld.rotate.cr[0][1] * local.y
				+ frame->m_transformWorld.rotate.cr[0][2] * local.z,
			frame->m_transformWorld.rotate.cr[1][0] * local.x
				+ frame->m_transformWorld.rotate.cr[1][1] * local.y
				+ frame->m_transformWorld.rotate.cr[1][2] * local.z,
			frame->m_transformWorld.rotate.cr[2][0] * local.x
				+ frame->m_transformWorld.rotate.cr[2][1] * local.y
				+ frame->m_transformWorld.rotate.cr[2][2] * local.z
		};
		s_seatedRiderWorld = frame->m_transformWorld.translate;
		s_seatedRiderWorld.x += offset.x;
		s_seatedRiderWorld.y += offset.y;
		s_seatedRiderWorld.z += offset.z;
		s_seatedRiderWorldValid = true;
	}
	bool ApplySeatedRiderVisual(Actor* pc)
	{
		NiNode* root = pc ? pc->GetRefNiNode() : nullptr;
		OccupantSway::Restore(s_cur->driverSway, root);
		if (!root || !s_seatedRiderWorldValid) return false;
		if (root != s_seatedRiderSceneRoot) {
			s_seatedRiderSceneRoot = root;
			s_seatedRiderVisualPivot = nullptr;
			s_seatedRiderVisualActive = false;
			s_seatedRiderVisualMissingLogged = false;
			s_seatedRiderRootRefValid = false;
			//the seated driver layers its deltas through the player's rider slots
			if (IsPlayerRider(pc)) s_player.ledger = RiderBoneLedger();
		}
		RefreshSeatedRiderVehicleNodes(nullptr);
		RefreshSeatedRiderPivot(*s_cur, pc);
		if (!s_seatedRiderVisualPivot) {
			s_cur->seatedRiderPivotEpoch = SeatNodeEpoch::g_current;
			s_seatedRiderVisualPivot = (NiNode*)SpliceNode(
				(UInt8*)root, "Bip01 NonAccum", kRiderPivotName);
			if (!s_seatedRiderVisualPivot) {
				if (!s_seatedRiderVisualMissingLogged) Log("driver body visual pivot missing");
				s_seatedRiderVisualMissingLogged = true;
				return false;
			}
			Log("driver body visual pivot ready %p", s_seatedRiderVisualPivot);
		}
		if (s_cur == &s_playerSession) FitPlayerDriver(s_seatedRiderVisualPivot, pc);
		NiAVObject* parent = s_seatedRiderVisualPivot->m_parent;
		if (!parent) return false;
		if (s_seatedRiderVehicleFrame) BuildSeatedRiderTarget(s_seatedRiderVehicleFrame);
		float alignmentWeight = CarAnim::Mounting(s_carAnim) && !s_seatedRiderIdleActive
			? CarAnim::TransitionBlendWeight(s_carAnim, pc, true) : 1.0f;
		NiVector3 delta = RiderAlignment::WeightedDelta(s_seatedRiderWorld,
			parent->m_transformWorld.translate, alignmentWeight);
		float seatRotation[9];
		memcpy(seatRotation, &s_seatedRiderRotation, sizeof seatRotation);
		if (s_cfg.hopper && IsPlayerRider(pc)) HopperRiderLag(delta, seatRotation);
		s_seatedRiderVisualPivot->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		NiMatrix33 parentInverse;
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++)
				parentInverse.cr[row][col] = parent->m_transformWorld.rotate.cr[col][row];
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&parentInverse, &s_seatedRiderVisualPivot->m_transformLocal.rotate, (NiMatrix33*)seatRotation);
		if (alignmentWeight < 1) {
			NiMatrix33 identity = { 1,0,0, 0,1,0, 0,0,1 };
			NiMatrix33 target(s_seatedRiderVisualPivot->m_transformLocal.rotate);
			BlendCameraRotation(identity, target, alignmentWeight,
				s_seatedRiderVisualPivot->m_transformLocal.rotate);
		}
		if (IsPlayerRider(pc)) s_driverAlignmentWeight = alignmentWeight;
		ApplyHopperSeatPose(pc, root);
		//vanilla sequences carry the root height and the x-to-y wrapper on Bip01 NonAccum
		//under the pivot, so whichever one plays beside the seat clip owns the seat's
		//height and yaw. the clip's own root is captured once it is playing and held
		//from then on, a flinch, a weapon draw or the clip dropping out no longer lifts
		//or turns the seated body
		NiAVObject* nonAccum = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
			(UInt8*)s_seatedRiderVisualPivot, "Bip01 NonAccum");
		if (nonAccum && s_seatedRiderRootRefValid) {
			nonAccum->m_transformLocal.translate = s_seatedRiderRootRef;
			nonAccum->m_transformLocal.rotate = s_seatedRiderRootRefRotation;
		}
		else if (nonAccum && s_seatedRiderIdleActive && pc->baseProcess
			&& !CarAnim::TransitionActive(s_carAnim)) {
			AnimData* animData = pc->baseProcess->GetAnimData();
			AnimIdle* idle = animData ? animData->idleAnim : nullptr;
			BSAnimGroupSequence* seat = idle ? idle->agSequence : nullptr;
			//get-in becomes ready before it reaches the seat; only the driving clip owns this baseline
			bool owned = idle && idle->idleForm && (CarAnim::Active(s_carAnim)
				? idle->idleForm == s_carAnim.current
				: idle->idleForm->refID == s_seatedRiderIdleFormID);
			static UInt32 waited = 0;
			bool held = false;
			if (owned && seat && !CarAnim::Active(s_carAnim))
				held = SeatedRootPose::Root(seat, nonAccum, s_seatedRiderRootRef, s_seatedRiderRootRefRotation,
					s_seatedRiderBaseLow == kFormID_PogoBaseLow);
			else if (owned && seat && SeatedRootPose::Ready(seat, nonAccum)) {
				s_seatedRiderRootRef = nonAccum->m_transformLocal.translate;
				s_seatedRiderRootRefRotation = nonAccum->m_transformLocal.rotate;
				held = true;
			}
			if (held) {
				nonAccum->m_transformLocal.translate = s_seatedRiderRootRef;
				nonAccum->m_transformLocal.rotate = s_seatedRiderRootRefRotation;
				s_seatedRiderRootRefValid = true;
				if (waited == pc->refID) waited = 0;
				Log("driver body root held at %.1f/%.1f/%.1f actor %08X base %06X idle %08X",
					s_seatedRiderRootRef.x, s_seatedRiderRootRef.y, s_seatedRiderRootRef.z,
					pc->refID, s_seatedRiderBaseLow, idle->idleForm->refID);
			} else if (owned && seat && seat->state == NiControllerSequence::kState_Animating
				&& waited != pc->refID) {
				waited = pc->refID;
				Log("driver body root waits on the seat clip, share %.2f displayed %.1f actor %08X",
					SeatedRootPose::Share(seat), nonAccum->m_transformLocal.translate.z, pc->refID);
			}
		}
		if (IsPlayerRider(pc)) RiderOverlayNodes::Neutralize(s_seatedRiderVisualPivot);
		UpdateSceneObject((UInt8*)s_seatedRiderVisualPivot);
		if (s_seatedRiderBaseLow == kFormID_HoverBikeBaseLow
			&& s_seatedRiderIdleActive && s_seatedRiderVehicleFrame) {
			NiFixedString seatKey = NiFixedString::Intern("HoverSeat");
			NiFixedString pelvisKey = NiFixedString::Intern("Bip01 Pelvis");
			NiAVObject* seat = s_seatedRiderVehicleFrame->GetObjectByName(&seatKey);
			NiAVObject* pelvis = s_seatedRiderVisualPivot->GetObjectByName(&pelvisKey);
			if (seat && pelvis) {
				//the shared idle's priority-zero root can inherit a standing height.
				//fit the evaluated pelvis to the hoverbike marker without changing the clip
				constexpr float kHoverSeatPelvisClearance = 3.0f;
				const NiTransform& frame = seat->m_transformWorld;
				NiVector3 target = {
					frame.translate.x + frame.rotate.cr[0][2] * frame.scale * kHoverSeatPelvisClearance,
					frame.translate.y + frame.rotate.cr[1][2] * frame.scale * kHoverSeatPelvisClearance,
					frame.translate.z + frame.rotate.cr[2][2] * frame.scale * kHoverSeatPelvisClearance
				};
				NiVector3 shift = WorldDeltaToLocal(parent,
					RiderAlignment::WeightedDelta(target, pelvis->WorldTranslate(), 1.0f));
				if (std::isfinite(shift.x) && std::isfinite(shift.y) && std::isfinite(shift.z)) {
					NiVector3& local = s_seatedRiderVisualPivot->LocalTranslate();
					local.x += shift.x;
					local.y += shift.y;
					local.z += shift.z;
					UpdateSceneObject((UInt8*)s_seatedRiderVisualPivot);
					if (!s_seatedRiderVisualActive)
						Log("hoverbike seat: pelvis anchored to HoverSeat, local correction %.2f/%.2f/%.2f",
							shift.x, shift.y, shift.z);
				}
			}
		}
		static NiFixedString pelvisKey = NiFixedString::Intern("Bip01 Pelvis");
		if (NiAVObject* pelvis = s_seatedRiderVisualPivot->GetObjectByName(&pelvisKey)) {
			float lift = RiderAlignment::PelvisGroundLift(pelvis->WorldTranslate().z,
				RiderGroundZ(), s_seatedRiderRotation.cr[2][2]);
			if (lift > 0) {
				NiVector3 shift = WorldDeltaToLocal(parent, { 0, 0, lift });
				NiVector3& local = s_seatedRiderVisualPivot->LocalTranslate();
				local.x += shift.x;
				local.y += shift.y;
				local.z += shift.z;
				UpdateSceneObject((UInt8*)s_seatedRiderVisualPivot);
			}
		}
		s_seatedRiderVisualActive = true;
		if (OccupantSway::Eligible(s_cfg) && s_seatedRiderIdleActive && !s_mountPhase
			&& !s_dbDrawn && !HorseGunPose::OwnsRightArm())
			OccupantSway::Apply(s_cur->driverSway, root, s_seatedRiderVehicleFrame, true);
		if (s_cfg.hopper && ++s_driverSeatDiagFrames >= 90) {
			s_driverSeatDiagFrames = 0;
			UInt8** kids = *(UInt8***)((UInt8*)s_seatedRiderVisualPivot + 0xA0);
			NiAVObject* nonAccum = kids ? (NiAVObject*)kids[0] : nullptr;
			NiAVObject* pelvis = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
				(UInt8*)root, "Bip01 Pelvis");
			AnimData* diagData = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
			BSAnimGroupSequence* diagSeq = diagData && diagData->idleAnim
				? diagData->idleAnim->agSequence : nullptr;
			BSAnimGroupSequence* diagMove = diagData
				? diagData->animSequence[AnimData::kSequence_Movement] : nullptr;
			Log("driver seat z: %s pivot %.1f target %.1f nonaccum %.1f (local %.1f) pelvis %.1f frame %.1f gnd %.1f actor %.1f idle %d seq %s state %u t %.2f move %s state %u sit %u foot %u/%u %.2f",
				IsPlayerRider(pc) ? "player" : "npc",
				s_seatedRiderVisualPivot->m_transformWorld.translate.z, s_seatedRiderWorld.z,
				nonAccum ? nonAccum->m_transformWorld.translate.z : -1.0f,
				nonAccum ? nonAccum->m_transformLocal.translate.z : -1.0f,
				pelvis ? pelvis->m_transformWorld.translate.z : -1.0f,
				s_seatedRiderVehicleFrame ? s_seatedRiderVehicleFrame->m_transformWorld.translate.z : -1.0f,
				RiderGroundZ(), pc->position.z, s_seatedRiderIdleActive ? 1 : 0,
				diagSeq && diagSeq->sequenceName ? diagSeq->sequenceName : "none",
				diagSeq ? diagSeq->state : 0xFFFFFFFFu, diagSeq ? diagSeq->lastScaledTime : -1.0f,
				diagMove && diagMove->sequenceName ? diagMove->sequenceName : "none",
				diagMove ? diagMove->state : 0xFFFFFFFFu, *(UInt32*)((UInt8*)pc + 0x1AC),
				pc->ragDollController ? pc->ragDollController->footIKEnabled : 0u,
				pc->ragDollController ? pc->ragDollController->footIKActive : 0u,
				pc->ragDollController ? pc->ragDollController->footIKPelvisOffset : 0.0f);
		}
		return true;
	}
	static NiVector3 VectorSub(const NiVector3& a, const NiVector3& b)
	{
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}
	static NiVector3 VectorAddScaled(const NiVector3& a, const NiVector3& b, float scale)
	{
		return { a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale };
	}
	static float VectorDot(const NiVector3& a, const NiVector3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}
	static NiVector3 VectorCross(const NiVector3& a, const NiVector3& b)
	{
		return {
			a.y * b.z - a.z * b.y,
			a.z * b.x - a.x * b.z,
			a.x * b.y - a.y * b.x
		};
	}
	static float VectorLength(const NiVector3& value)
	{
		return sqrtf(VectorDot(value, value));
	}
	static bool NormalizeVector(NiVector3& value)
	{
		float length = VectorLength(value);
		if (length < 0.0001f) return false;
		float inverse = 1.0f / length;
		value.x *= inverse;
		value.y *= inverse;
		value.z *= inverse;
		return true;
	}
	static void IdentityMatrix(NiMatrix33& matrix)
	{
		matrix = { 1,0,0, 0,1,0, 0,0,1 };
	}
	//engine GrabIK solves Havok ragdoll poses, not the live NiNode biped
	static bool RotationBetweenVectors(NiVector3 from, NiVector3 to, NiMatrix33& out)
	{
		if (!NormalizeVector(from) || !NormalizeVector(to)) return false;
		float cosine = VectorDot(from, to);
		if (cosine > 1.0f) cosine = 1.0f;
		else if (cosine < -1.0f) cosine = -1.0f;
		NiVector3 axis = VectorCross(from, to);
		float sine = VectorLength(axis);
		if (sine < 0.00001f) {
			if (cosine > 0) {
				IdentityMatrix(out);
				return true;
			}
			NiVector3 reference = fabsf(from.x) < 0.8f
				? NiVector3{ 1,0,0 } : NiVector3{ 0,1,0 };
			axis = VectorCross(from, reference);
			if (!NormalizeVector(axis)) return false;
			sine = 0;
		}
		else {
			axis.x /= sine;
			axis.y /= sine;
			axis.z /= sine;
		}
		float oneMinusCosine = 1.0f - cosine;
		float x = axis.x, y = axis.y, z = axis.z;
		out = {
			cosine + x*x*oneMinusCosine, x*y*oneMinusCosine - z*sine, x*z*oneMinusCosine + y*sine,
			y*x*oneMinusCosine + z*sine, cosine + y*y*oneMinusCosine, y*z*oneMinusCosine - x*sine,
			z*x*oneMinusCosine - y*sine, z*y*oneMinusCosine + x*sine, cosine + z*z*oneMinusCosine
		};
		return true;
	}
	//a skewed local grows through the transposed parent every pass it is composed onto
	static void SquareRotation(NiMatrix33& m)
	{
		NiVector3 x = {m.cr[0][0], m.cr[1][0], m.cr[2][0]};
		NiVector3 y = {m.cr[0][1], m.cr[1][1], m.cr[2][1]};
		if (!NormalizeVector(x)) return;
		y = VectorAddScaled(y, x, -VectorDot(y, x));
		if (!NormalizeVector(y)) return;
		NiVector3 z = VectorCross(x, y);
		m.cr[0][0] = x.x;
		m.cr[1][0] = x.y;
		m.cr[2][0] = x.z;
		m.cr[0][1] = y.x;
		m.cr[1][1] = y.y;
		m.cr[2][1] = y.z;
		m.cr[0][2] = z.x;
		m.cr[1][2] = z.y;
		m.cr[2][2] = z.z;
	}
	bool AimBicycleRiderNode(BicycleRider* rider, NiAVObject* node, const NiVector3& childWorld,
		const NiVector3& targetWorld)
	{
		if (!node || !node->m_parent) return false;
		if (rider) ClaimRiderBone(*rider, node);
		NiMatrix33 delta;
		if (!RotationBetweenVectors(
			VectorSub(childWorld, node->m_transformWorld.translate),
			VectorSub(targetWorld, node->m_transformWorld.translate), delta))
			return false;
		NiMatrix33 world;
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&delta, &world, &node->m_transformWorld.rotate);
		NiMatrix33 parentInverse;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col)
				parentInverse.cr[row][col] = node->m_parent->m_transformWorld.rotate.cr[col][row];
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&parentInverse, &node->m_transformLocal.rotate, &world);
		SquareRotation(node->m_transformLocal.rotate);
		if (rider) CommitRiderBone(*rider, node);
		UpdateSceneObject((UInt8*)node);
		return true;
	}
	static bool BicycleRiderNodesReady(const BicycleRider& r)
	{
		const BicycleRiderNodes& n = r.nodes;
		return n.spine && n.spine1 && n.spine2 && n.clavicleL && n.clavicleR
			&& n.upperArmL && n.upperArmR && n.forearmL && n.forearmR
			&& n.handL && n.handR;
	}
	static BicycleRiderNodes FindBicycleRiderNodes(NiNode* root)
	{
		static const char* const s_names[] = {
			"Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
			"Bip01 L Clavicle", "Bip01 R Clavicle",
			"Bip01 L UpperArm", "Bip01 R UpperArm",
			"Bip01 L Forearm", "Bip01 R Forearm",
			"Bip01 L Hand", "Bip01 R Hand",
			"Bip01 Neck", "Bip01 Head",
			"Bip01 L ForeTwist", "Bip01 R ForeTwist",
			"Bip01 LUpArmTwistBone", "Bip01 RUpArmTwistBone"};
		constexpr UInt32 kCount = sizeof s_names / sizeof s_names[0];
		static_assert(sizeof(BicycleRiderNodes) == kCount * sizeof(NiAVObject*));
		static const char* s_keys[kCount] = {};
		BicycleRiderNodes nodes;
		FindNodes(root, s_names, s_keys, kCount, (NiAVObject**)&nodes);
		return nodes;
	}
	static bool ResolveBicycleRiderNodes(BicycleRider& r, NiNode* root)
	{
		if (root != r.nodesRoot) {
			r.nodesRoot = root;
			r.nodesResolved = false;
		}
		if (r.nodesResolved)
			return BicycleRiderNodesReady(r);
		r.nodesResolved = true;
		r.nodesEpoch = SeatNodeEpoch::g_current;
		r.nodes = FindBicycleRiderNodes(root);
		bool ready = BicycleRiderNodesReady(r);
		Log("bicycle grip rider nodes %s", ready ? "ready" : "missing");
		return ready;
	}
	static RiderIK::Vec3 ToIK(const NiVector3& v) { return { v.x, v.y, v.z }; }
	static NiVector3 FromIK(const RiderIK::Vec3& v) { return { v.x, v.y, v.z }; }
	bool SolveRiderArm(NiAVObject* upperArm, NiAVObject* forearm, NiAVObject* hand,
		const NiVector3& target, const NiVector3& pole, const NiVector3& poleFallback,
		const NiMatrix33* handWorldRotation, float& miss, BicycleRider* rider)
	{
		miss = 999.0f;
		if (!upperArm || !forearm || !hand || !hand->m_parent) return false;
		NiVector3 shoulder = upperArm->m_transformWorld.translate;
		NiVector3 elbow = forearm->m_transformWorld.translate;
		NiVector3 wrist = hand->m_transformWorld.translate;
		RiderIK::TwoBone solve;
		if (!RiderIK::SolveTwoBone(ToIK(shoulder), ToIK(elbow), ToIK(wrist),
				ToIK(target), ToIK(pole), ToIK(poleFallback), solve)
			|| !AimBicycleRiderNode(rider, upperArm, elbow, FromIK(solve.joint)))
			return false;
		if (!AimBicycleRiderNode(rider, forearm, hand->m_transformWorld.translate, target))
			return false;
		if (handWorldRotation) {
			NiMatrix33 parentInverse;
			for (int row = 0; row < 3; ++row)
				for (int col = 0; col < 3; ++col)
					parentInverse.cr[row][col] =
						hand->m_parent->m_transformWorld.rotate.cr[col][row];
			NiMatrix33 local;
			NiMatrix33 desired;
			desired = *handWorldRotation;
			((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))
				kAddr_MatrixMultiply)(&parentInverse, &local, &desired);
			const float* values = local;
			for (UInt32 i = 0; i < 9; ++i)
				if (!std::isfinite(values[i])) return false;
			if (rider) ClaimRiderBone(*rider, hand);
			hand->m_transformLocal.rotate = local;
			SquareRotation(hand->m_transformLocal.rotate);
			if (rider) CommitRiderBone(*rider, hand);
			UpdateSceneObject((UInt8*)hand);
		}
		miss = VectorLength(VectorSub(hand->m_transformWorld.translate, target));
		return std::isfinite(miss);
	}
	//elbows on upright bars hang down and a little out, the wide default pole abducts
	//the upper arm and bunches the deltoid up beside the neck
	constexpr float kBarElbowForward = -2.0f, kBarElbowOut = 10.0f, kBarElbowUp = -24.0f;
	//a rider squared to wide bars carries the elbows further out
	constexpr float kWideElbowForward = -4.0f, kWideElbowOut = 15.0f, kWideElbowUp = -21.0f;
	static float SolveBicycleRiderArm(BicycleRider& r, NiAVObject* upperArm, NiAVObject* forearm,
		NiAVObject* hand, const NiVector3& target, const NiVector3& forward,
		const NiVector3& up, const NiVector3& outward, bool hangingElbow = false, const NiMatrix33* handRotation = nullptr,
		bool wide = false)
	{
		RiderIK::Vec3 pole = RiderIK::ArmPole(ToIK(upperArm->m_transformWorld.translate),
			ToIK(forward), ToIK(up), ToIK(outward));
		if (hangingElbow) {
			float flex = hand == r.nodes.handL ? r.life.elbowL : r.life.elbowR;
			NiVector3 p = upperArm->m_transformWorld.translate;
			p = VectorAddScaled(p, forward, (wide ? kWideElbowForward : kBarElbowForward) + .3f * flex);
			p = VectorAddScaled(p, outward, (wide ? kWideElbowOut : kBarElbowOut) + flex);
			p = VectorAddScaled(p, up, (wide ? kWideElbowUp : kBarElbowUp) + .25f * flex);
			pole = ToIK(p);
		}
		float miss;
		return SolveRiderArm(upperArm, forearm, hand, target, FromIK(pole), outward,
				   handRotation, miss, &r)
			? miss
			: 999.0f;
	}
	//hands held together at the belly, the elbows hang out wide of the shoulders
	constexpr float kHeldElbowForward = -6.0f, kHeldElbowOut = 14.0f, kHeldElbowUp = -18.0f;
	//the grip socket is the wrist and carries the hand bone's rotation
	static float SolveHeldRiderArm(BicycleRider& r, NiAVObject* upperArm, NiAVObject* forearm,
		NiAVObject* hand, NiAVObject* grip, const NiVector3& forward,
		const NiVector3& up, const NiVector3& outward)
	{
		NiVector3 pole = upperArm->m_transformWorld.translate;
		pole = VectorAddScaled(pole, forward, kHeldElbowForward);
		pole = VectorAddScaled(pole, outward, kHeldElbowOut);
		pole = VectorAddScaled(pole, up, kHeldElbowUp);
		float miss;
		return SolveRiderArm(upperArm, forearm, hand, grip->m_transformWorld.translate, pole, outward,
				   &grip->m_transformWorld.rotate, miss, &r)
			? miss
			: 999.0f;
	}
	static void TraceMotorcycleAnimation(BicycleRider& r, Actor* actor)
	{
		if (!IsPlayerRider(actor)) return;
		auto data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		auto root = actor->GetRefNiNode();
		if (!data || !root || r.nodesRoot != root || data->nSceneRoot != root) return;
		if (auto ragdoll = actor->ragDollController)
			Log("motorcycle native foot: controller %08X available %u enabled %u active %u ease %u/%u pelvisOffset %.5f",
				ragdoll,ragdoll->footIKAvailable,ragdoll->footIKEnabled,ragdoll->footIKActive,
				ragdoll->footIKEasingOut,ragdoll->footIKPendingEaseOut,ragdoll->footIKPelvisOffset);
		//read the evaluated controller branches; never advance or reset them for a trace
		NiAVObject* branches[] = {r.motorcycleNonAccum,r.nodes.spine,
			r.legSceneRoot == root ? r.legNodes.pelvis : nullptr};
		for (unsigned branch=0;branch<3;++branch) {
			auto node = branches[branch];
			for (unsigned depth=0;node && node != r.visualPivot && depth<8;++depth,node=node->m_parent) {
				const auto& p = node->LocalTranslate();
				Log("motorcycle branch: %u/%u %.80s node %08X parent %08X controller %08X local %.3f/%.3f/%.3f worldZ %.3f scale %.3f",
					branch,depth,node->GetName() ? node->GetName() : "<unnamed>",node,node->m_parent,node->m_controller,
					p.x,p.y,p.z,node->WorldTranslate().z,node->m_transformLocal.scale);
			}
		}
		auto manager = data->controllerMngr;
		if (!manager) return;
		auto& active = manager->seqArray44;
		constexpr unsigned kTraceSequences = 64, kTraceBlocks = 256;
		Log("motorcycle animation: root %08X animRoot %08X manager %08X active %u capacity %u",
			root,data->nSceneRoot,manager,active.numItems,active.capacity);
		if (!active.data || active.numItems > active.capacity || active.numItems > kTraceSequences) return;
		for (unsigned i=0;i<active.numItems;++i) {
			auto seq = active.data[i];
			if (!seq || !seq->controlledBlocks || !seq->idTags || seq->numControlledBlocks > kTraceBlocks) continue;
			Log("motorcycle sequence: %08X %.120s state %u weight %.3f time %.3f blocks %u",
				seq,seq->sequenceName ? seq->sequenceName : "<unnamed>",seq->state,seq->weight,seq->lastScaledTime,seq->numControlledBlocks);
			for (unsigned b=0;b<seq->numControlledBlocks;++b) {
				const char* name = seq->idTags[b].m_kAVObjectName.Get();
				if (!name || (strcmp(name,"Bip01 NonAccum") && strcmp(name,"Bip01"))) continue;
				const auto& block = seq->controlledBlocks[b];
				auto blend = block.blendInterpolator;
				Log("motorcycle root source: %.80s block %u interp %08X controller %08X blend %08X slot %u priority %u",
					name,b,block.interpolator,block.controller,blend,block.blendIdx,block.priority);
				if (blend && blend->interpArray && block.blendIdx < blend->arraySize) {
					const auto& item = blend->interpArray[block.blendIdx];
					Log("motorcycle root weight: count %u single %08X flags %u interp %08X priority %u weight %.3f normalized %.3f ease %.3f time %.3f",
						blend->interpCount,blend->singleInterp,blend->flags,item.interpolator,item.priority,
						item.weight,item.normalizedWeight,item.easeSpinner,item.updateTime);
				}
				const NiQuatTransform* value = nullptr;
				UInt32 type = block.interpolator ? *(UInt32*)block.interpolator : 0;
				if (type == kVtbl_NiTransformInterpolator)
					value = &((NiTransformInterpolator*)block.interpolator)->transformValue;
				else if (type == kVtbl_NiBSplineTransformInterpolator || type == kVtbl_NiBSplineCompTransformInterpolator)
					value = &((NiBSplineTransformInterpolator*)block.interpolator)->transformValue;
				if (value) {
					Log("motorcycle root value: type %08X sampled %.5f translate %.5f/%.5f/%.5f rotate %.4g/%.4g/%.4g/%.4g scale %.4g",
						type,block.interpolator->flt08,value->translate.x,value->translate.y,value->translate.z,
						value->rotate.w,value->rotate.x,value->rotate.y,value->rotate.z,value->scale);
				}
			}
		}
	}
	constexpr float kMotorcycleStuntBack = 0.1047198f, kMotorcycleStuntForward = 0.08726646f;
	static bool ApplyMotorcycleGripPose(BicycleRider& r, Actor* actor)
	{
		RestoreMotorcycleGrip(r, actor);
		if (!r.bodyIdleActive || actor->GetDead()) return false;
		auto& n = r.nodes;
		NiAVObject* nodes[] = {n.clavicleL,n.upperArmL,n.forearmL,n.handL,
			n.clavicleR,n.upperArmR,n.forearmR,n.handR};
		NiAVObject* grips[] = {r.gripL,r.gripR};
		unsigned arms = IsPlayerRider(actor) && HorseGunPose::OwnsRightArm() ? 1 : 2;
		NiVector3 forward = {r.rotation.cr[0][1],r.rotation.cr[1][1],r.rotation.cr[2][1]};
		if (!NormalizeVector(forward)) return false;
		if (arms == 2 && n.spine && std::isfinite(r.stuntPitch) && fabsf(r.stuntPitch) > 0.0001f) {
			NiVector3 up = {r.rotation.cr[0][2],r.rotation.cr[1][2],r.rotation.cr[2][2]};
			if (NormalizeVector(up)) {
				float pitch = DrivingDynamics::Clamp(r.stuntPitch, -kMotorcycleStuntForward, kMotorcycleStuntBack);
				NiVector3 origin = n.spine->WorldTranslate();
				constexpr float axisLength = 32;
				NiVector3 from = VectorAddScaled(origin, up, axisLength);
				NiVector3 to = VectorAddScaled(origin, up, axisLength * cosf(pitch));
				to = VectorAddScaled(to, forward, -axisLength * sinf(pitch));
				r.stuntSpineBase = n.spine->LocalRotate();
				r.stuntSpineOwned = AimBicycleRiderNode(&r, n.spine, from, to);
				if (r.stuntSpineOwned) r.stuntSpineWritten = n.spine->LocalRotate();
			}
		}
		float bodyForward = VectorDot(VectorSub(n.upperArmL->WorldTranslate(),r.world),forward);
		r.gripArmCount = arms*kMotorcycleArmBones;
		for (unsigned i=0;i<r.gripArmCount;++i) r.gripBase[i] = nodes[i]->LocalRotate();
		float miss[2] = {};
		for (unsigned side=0;side<arms;++side) {
			unsigned i = side*kMotorcycleArmBones;
			NiVector3 outward = {r.rotation.cr[0][0],r.rotation.cr[1][0],r.rotation.cr[2][0]};
			if (!side) outward = VectorAddScaled(NiVector3(0, 0, 0),outward,-1);
			const NiVector3 target = grips[side]->WorldTranslate();
			NiVector3 shoulder = nodes[i+1]->WorldTranslate();
			float reach = VectorLength(VectorSub(nodes[i+2]->WorldTranslate(),shoulder))
				+ VectorLength(VectorSub(nodes[i+3]->WorldTranslate(),nodes[i+2]->WorldTranslate()));
			NiVector3 direction = VectorSub(nodes[i+3]->WorldTranslate(),shoulder);
			//use the clavicle only beyond the arm's reach, keeping the seated spine fixed
			if (VectorLength(VectorSub(target,shoulder)) > reach-RiderIK::kReachPad
				&& NormalizeVector(direction)) {
				RiderIK::TwoBone solve;
				NiVector3 extended = VectorAddScaled(shoulder,direction,reach-RiderIK::kReachPad);
				if (RiderIK::SolveTwoBone(ToIK(nodes[i]->WorldTranslate()),ToIK(shoulder),ToIK(extended),
					ToIK(target),ToIK(shoulder),ToIK(outward),solve))
					AimBicycleRiderNode(&r, nodes[i], shoulder, FromIK(solve.joint));
			}
			NiVector3 pole = nodes[i+2]->WorldTranslate();
			SolveRiderArm(nodes[i + 1], nodes[i + 2], nodes[i + 3], target,
				pole, outward, &grips[side]->WorldRotate(), miss[side], &r);
		}
		for (unsigned i=0;i<r.gripArmCount;++i) r.gripWritten[i] = nodes[i]->LocalRotate();
		if (!r.gripPoseLogged || s_riderPoseFrame-r.poseDiagFrame >= 120) {
			r.gripPoseLogged = true;
			r.poseDiagFrame = s_riderPoseFrame;
			TraceMotorcycleAnimation(r,actor);
			Log("motorcycle limb pose: bodyForward %.2f spineLocal %.3f/%.3f/%.3f residual %.3f/%.3f",
				bodyForward,
				n.spine->LocalTranslate().x,n.spine->LocalTranslate().y,n.spine->LocalTranslate().z,miss[0],miss[1]);
			Log("motorcycle contact: targetForward %.2f/%.2f wristForward %.2f/%.2f",
				VectorDot(VectorSub(r.gripL->WorldTranslate(),r.world),forward),
				VectorDot(VectorSub(r.gripR->WorldTranslate(),r.world),forward),
				VectorDot(VectorSub(n.handL->WorldTranslate(),r.world),forward),
				VectorDot(VectorSub(n.handR->WorldTranslate(),r.world),forward));
			if (r.motorcycleNonAccum && r.motorcycleNonAccum->m_parent == r.visualPivot) {
				const auto& local = r.motorcycleNonAccum->LocalTranslate();
				NiVector3 relative = VectorSub(r.motorcycleNonAccum->WorldTranslate(),r.world);
				Log("motorcycle root: native %.3f/%.3f/%.3f relative %.3f/%.3f/%.3f",
					local.x,local.y,local.z,relative.x,relative.y,relative.z);
			}
		}
		return miss[0] < .25f && miss[1] < .25f;
	}
	//beyond the arm's reach the clavicle rolls the shoulder toward the bar, the motorcycle's
	//rule, slack keeps the shoulder coming until the elbow has room to bend
	static void ReachWithClavicle(BicycleRider& r, NiAVObject* clavicle, NiAVObject* upperArm, NiAVObject* forearm,
		NiAVObject* hand, const NiVector3& target, const NiVector3& outward, float slack)
	{
		NiVector3 shoulder = upperArm->WorldTranslate();
		float reach = VectorLength(VectorSub(forearm->WorldTranslate(),shoulder))
			+ VectorLength(VectorSub(hand->WorldTranslate(),forearm->WorldTranslate()));
		NiVector3 direction = VectorSub(hand->WorldTranslate(),shoulder);
		if (VectorLength(VectorSub(target,shoulder)) <= reach-slack
			|| !NormalizeVector(direction)) return;
		RiderIK::TwoBone solve;
		NiVector3 extended = VectorAddScaled(shoulder,direction,reach-slack);
		if (RiderIK::SolveTwoBone(ToIK(clavicle->WorldTranslate()),ToIK(shoulder),ToIK(extended),
			ToIK(target),ToIK(shoulder),ToIK(outward),solve))
			AimBicycleRiderNode(&r, clavicle, shoulder, FromIK(solve.joint));
	}
	static void ApplyRiderWorldDelta(BicycleRider& r, NiAVObject* node, const NiMatrix33& delta);
	static void BuildAxisAngle(const NiVector3& axis, float radians, NiMatrix33& out);
	constexpr float kBicycleElbowSlack = 4.0f;
	//collar bones that already share the reach keep rolling only for a grip the straight arm cannot touch
	constexpr float kBicycleSharedSlack = 0.5f;
	//the grip socket is the bar centre, the wrist sits behind and above it so the bar runs through the fist
	constexpr float kBicycleWristBack = 5.0f, kBicycleWristUp = 2.5f;
	static NiVector3 BicycleWristTarget(NiAVObject* forearm, const NiVector3& grip, const NiVector3& up)
	{
		NiVector3 along = VectorSub(grip, forearm->m_transformWorld.translate);
		if (!NormalizeVector(along)) return grip;
		NiVector3 target = VectorAddScaled(grip, along, -kBicycleWristBack);
		return VectorAddScaled(target, up, kBicycleWristUp);
	}
	//the forearm's twist bone turns half as far about the forearm as the hand has, the skin between them shares the turn
	static void FollowForeTwist(BicycleRider& r, NiAVObject* twist, NiAVObject* hand)
	{
		if (!twist || !hand) return;
		const NiMatrix33& m = hand->m_transformLocal.rotate;
		float w = sqrtf(fmaxf(0, 1 + m.cr[0][0] + m.cr[1][1] + m.cr[2][2]));
		if (w < 0.1f) return;
		float half = atan2f((m.cr[2][1] - m.cr[1][2]) / (2 * w), w * 0.5f), c = cosf(half), s = sinf(half);
		ClaimRiderBone(r, twist);
		twist->m_transformLocal.rotate = {1, 0, 0, 0, c, -s, 0, s, c};
		CommitRiderBone(r, twist);
		UpdateSceneObject((UInt8*)twist);
	}
	static void TraceBicycleShoulders(BicycleRider& r, Actor* actor, NiNode* root, const char* phase)
	{
		AnimData* data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		BSAnimGroupSequence* sequence = data && data->nSceneRoot == root
			? data->animSequence[AnimData::kSequence_SpecialIdle] : nullptr;
		Log("bicycle shoulder probe: pass %u frame %u %s root %p animroot %p seq %s state %u weight %.3f time %.3f lean %.1f head %.1f",
			r.shoulderProbePass, s_riderPoseFrame, phase, root, data ? data->nSceneRoot : nullptr,
			sequence && sequence->sequenceName ? sequence->sequenceName : "none",
			sequence ? sequence->state : ~0u, sequence ? sequence->weight : 0,
			sequence ? sequence->lastScaledTime : 0, s_cfg.bicycleAnimLean, s_cfg.bicycleAnimHeadUp);
		Log("bicycle road response: brace %.3f bump %.3f vertical %.3f sampled %u",
			r.life.response.braking, r.life.response.bump, r.life.response.previousVertical, r.life.response.sampled);
		static const char* const names[] = {
			"Bip01 NonAccum", "Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
			"Bip01 Neck", "Bip01 Neck1", "Bip01 Head",
			"Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 LUpArmTwistBone",
			"Bip01 L Forearm", "Bip01 L ForeTwist", "Bip01 L Hand",
			"Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 RUpArmTwistBone",
			"Bip01 R Forearm", "Bip01 R ForeTwist", "Bip01 R Hand"
		};
		for (const char* name : names) {
			NiFixedString key = NiFixedString::Intern(name);
			NiAVObject* node = root->GetObjectByName(&key);
			if (!node) {
				Log("bicycle shoulder bone: %s missing", name);
				continue;
			}
			const auto& local = node->m_transformLocal;
			const auto& world = node->m_transformWorld;
			NiVector3 relative = VectorSub(world.translate, root->m_transformWorld.translate);
			Log("bicycle shoulder bone: %s local %.4f %.4f %.4f scale %.4f rot %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f world %.4f %.4f %.4f scale %.4f rot %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f",
				name, local.translate.x, local.translate.y, local.translate.z, local.scale,
				local.rotate.cr[0][0], local.rotate.cr[0][1], local.rotate.cr[0][2],
				local.rotate.cr[1][0], local.rotate.cr[1][1], local.rotate.cr[1][2],
				local.rotate.cr[2][0], local.rotate.cr[2][1], local.rotate.cr[2][2],
				relative.x, relative.y, relative.z, world.scale,
				world.rotate.cr[0][0], world.rotate.cr[0][1], world.rotate.cr[0][2],
				world.rotate.cr[1][0], world.rotate.cr[1][1], world.rotate.cr[1][2],
				world.rotate.cr[2][0], world.rotate.cr[2][1], world.rotate.cr[2][2]);
		}
	}
	static void ApplyBicycleLifePose(BicycleRider& r)
	{
		BicycleRiderNodes& n = r.nodes;
		NiVector3 forward(r.rotation.cr[0][1], r.rotation.cr[1][1], r.rotation.cr[2][1]);
		NiVector3 side(r.rotation.cr[0][0], r.rotation.cr[1][0], r.rotation.cr[2][0]);
		NiVector3 up(r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2]);
		NiMatrix33 delta;
		if (NormalizeVector(forward)) {
			BuildAxisAngle(forward, r.life.sway, delta);
			ApplyRiderWorldDelta(r, n.spine, delta);
			BuildAxisAngle(forward, r.life.headRoll, delta);
			ApplyRiderWorldDelta(r, n.head, delta);
		}
		if (NormalizeVector(side)) {
			BuildAxisAngle(side, r.life.chest, delta);
			ApplyRiderWorldDelta(r, n.spine1, delta);
			BuildAxisAngle(side, r.life.head, delta);
			ApplyRiderWorldDelta(r, n.head, delta);
		}
		if (NormalizeVector(up)) {
			BuildAxisAngle(up, r.life.look * .65f, delta);
			ApplyRiderWorldDelta(r, n.neck, delta);
			BuildAxisAngle(up, r.life.look * .35f, delta);
			ApplyRiderWorldDelta(r, n.head, delta);
		}
	}

	bool ApplyBicycleGripPose(BicycleRider& r, Actor* actor)
	{
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		BeginRiderBonePass(r);
		RestoreBicycleHandGrip(r.handGrip, actor);
		if (r.motorcycle) RestoreMotorcycleGrip(r, actor);
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || !r.gripL || !r.gripR || !ResolveBicycleRiderNodes(r, root))
			return false;
		if (r.motorcycle) return ApplyMotorcycleGripPose(r,actor);
		//the first grip pass precedes clip activation; capture settled inputs and outputs too
		bool shoulderProbe = false;
		if (IsPlayerRider(actor)) {
			if (r.shoulderProbePass < 1800) {
				++r.shoulderProbePass;
				shoulderProbe = r.shoulderProbePass == 1 || r.shoulderProbePass == 120
					|| r.shoulderProbePass == 600 || r.shoulderProbePass == 1800;
			}
		}
		if (shoulderProbe) TraceBicycleShoulders(r, actor, root, "before");
		BicycleRiderNodes& n = r.nodes;
		float seated = CycleMountPose::SeatWeight(r, actor);
		//the donor torso is folded for bars 48 units out, ours sit 19 from the hips,
		//tip it back before the arms solve so the shoulders open toward the grips
		if (CyclePackActive(r) && s_cfg.bicycleAnimLean != 0) {
			NiVector3 seatFwd = { r.rotation.cr[0][1], r.rotation.cr[1][1], r.rotation.cr[2][1] };
			NiVector3 seatUp = { r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2] };
			NiVector3 axis = VectorCross(seatFwd, seatUp);
			if (NormalizeVector(axis)) {
				NiMatrix33 lean;
				BuildAxisAngle(axis, seated * s_cfg.bicycleAnimLean * 0.0174532925f / 3, lean);
				ApplyRiderWorldDelta(r, n.spine, lean);
				ApplyRiderWorldDelta(r, n.spine1, lean);
				ApplyRiderWorldDelta(r, n.spine2, lean);
			}
		}
		//the donor looked up the road from a low chest, sat up that neck bows the head at
		//the front wheel, bring it back so the rider looks down the road
		if (CyclePackActive(r) && s_cfg.bicycleAnimHeadUp != 0 && n.neck && n.head) {
			NiVector3 seatFwd = { r.rotation.cr[0][1], r.rotation.cr[1][1], r.rotation.cr[2][1] };
			NiVector3 seatUp = { r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2] };
			NiVector3 axis = VectorCross(seatFwd, seatUp);
			if (NormalizeVector(axis)) {
				NiMatrix33 back;
				BuildAxisAngle(axis, seated * s_cfg.bicycleAnimHeadUp * 0.0174532925f * 0.5f, back);
				ApplyRiderWorldDelta(r, n.neck, back);
				ApplyRiderWorldDelta(r, n.head, back);
			}
		}
		if (CyclePackActive(r) && !(r.cyclePack ? CycleAnim::FreeBody(*r.cyclePack) : CycleAnim::FreeBody())
			&& (!IsPlayerRider(actor) || !HorseGunPose::OwnsRightArm()) && !Dynamite::Busy(actor->refID))
			ApplyBicycleLifePose(r);
		NiVector3 leftGrip = r.gripL->m_transformWorld.translate;
		NiVector3 rightGrip = r.gripR->m_transformWorld.translate;
		NiVector3 gripMid = {
			(leftGrip.x + rightGrip.x) * 0.5f,
			(leftGrip.y + rightGrip.y) * 0.5f,
			(leftGrip.z + rightGrip.z) * 0.5f
		};
		NiVector3 side = VectorSub(leftGrip, rightGrip);
		NiVector3 up = {
			r.rotation.cr[0][2],
			r.rotation.cr[1][2],
			r.rotation.cr[2][2]
		};
		if (!NormalizeVector(up)) up = { 0,0,1 };
		side = VectorAddScaled(side, up, -VectorDot(side, up));
		if (!NormalizeVector(side)) return false;
		//the animation owns the torso, ik owns only the limbs with pinned ends,
		//aiming the spine chain at bar geometry posed the body like a puppet
		NiVector3 spineRoot = n.spine->m_transformWorld.translate;
		NiVector3 forward = VectorSub(gripMid, spineRoot);
		forward = VectorAddScaled(forward, up, -VectorDot(forward, up));
		forward = VectorAddScaled(forward, side, -VectorDot(forward, side));
		if (!NormalizeVector(forward)) return false;
		RaceCore::Point throwOffset; float throwWeight=0;
		bool throwing=Dynamite::ArmPose(actor->refID,throwOffset,throwWeight);
		bool wrists = s_cfg.bicycleWristGrips != 0;
		bool weaponArm = IsPlayerRider(actor) && HorseGunPose::OwnsRightArm();
		bool posture = s_cfg.bicycleBarPosture != 0;
		if (posture && !throwing && !weaponArm)
			BarPosture::SquareChest(r, leftGrip, rightGrip, up,
				fminf(CycleMountPose::HandWeight(r, actor, true), CycleMountPose::HandWeight(r, actor, false)));
		NiVector3 leftTarget = wrists ? leftGrip : BicycleWristTarget(n.forearmL, leftGrip, up);
		if (throwing) {
			float armScale=(VectorLength(VectorSub(n.forearmL->m_transformWorld.translate,n.upperArmL->m_transformWorld.translate))
				+VectorLength(VectorSub(n.handL->m_transformWorld.translate,n.forearmL->m_transformWorld.translate)))/35.5f;
			throwOffset=throwOffset*armScale;
			NiVector3 target=VectorAddScaled(n.upperArmL->m_transformWorld.translate,side,throwOffset.x);
			target=VectorAddScaled(target,forward,throwOffset.y);
			target=VectorAddScaled(target,up,throwOffset.z);
			leftTarget=VectorAddScaled(leftTarget,VectorSub(target,leftTarget),throwWeight);
		}
		NiFixedString neckKey = NiFixedString::Intern("Bip01 Neck"), headKey = NiFixedString::Intern("Bip01 Head");
		NiAVObject* neck = r.gripPoseLogged ? nullptr : root->GetObjectByName(&neckKey);
		float neckZ = neck ? neck->m_transformWorld.translate.z : 0;
		float shoulderBeforeL = n.upperArmL->m_transformWorld.translate.z - neckZ;
		float shoulderBeforeR = n.upperArmR->m_transformWorld.translate.z - neckZ;
		bool postureL = posture && !throwing;
		if (postureL) BarPosture::ShareCollar(r, true, leftTarget);
		if (s_cfg.bicycleClavicleReach)
			ReachWithClavicle(r, n.clavicleL, n.upperArmL, n.forearmL, n.handL, leftTarget, side,
				postureL ? kBicycleSharedSlack : kBicycleElbowSlack);
		float residualL = SolveBicycleRiderArm(r,
			n.upperArmL, n.forearmL, n.handL, leftTarget, forward, up, side, true,
			wrists && !throwing ? &r.gripL->m_transformWorld.rotate : nullptr, postureL);
		if (postureL) BarPosture::SeatArm(r, true, wrists ? &r.gripL->m_transformWorld.rotate : nullptr);
		if (wrists && !throwing) FollowForeTwist(r, n.foreTwistL, n.handL);
		if (throwing && residualL<5) Dynamite::Posed(actor->refID,n.handL->GetNiNode());
		float residualR = 0;
		if (!weaponArm) {
			NiVector3 right = { -side.x, -side.y, -side.z };
			NiVector3 rightTarget = wrists ? rightGrip : BicycleWristTarget(n.forearmR, rightGrip, up);
			if (posture) BarPosture::ShareCollar(r, false, rightTarget);
			if (s_cfg.bicycleClavicleReach)
				ReachWithClavicle(r, n.clavicleR, n.upperArmR, n.forearmR, n.handR, rightTarget, right,
					posture ? kBicycleSharedSlack : kBicycleElbowSlack);
			residualR = SolveBicycleRiderArm(r,
				n.upperArmR, n.forearmR, n.handR, rightTarget, forward, up, right, true,
				wrists ? &r.gripR->m_transformWorld.rotate : nullptr, posture);
			if (posture) BarPosture::SeatArm(r, false, wrists ? &r.gripR->m_transformWorld.rotate : nullptr);
			if (wrists) FollowForeTwist(r, n.foreTwistR, n.handR);
		}
		ApplyBicycleHandGrip(r.handGrip, actor, root,
			!throwing && residualL < 0.25f && CycleMountPose::HandWeight(r, actor, true) >= .95f,
			!weaponArm && residualR < 0.25f && CycleMountPose::HandWeight(r, actor, false) >= .95f);
		CycleMountPose::Arms(r, actor);
		if (!r.gripPoseLogged) {
			r.gripPoseLogged = true;
			Log("bicycle grip pose active residual %.3f/%.3f targets %.1f/%.1f/%.1f %.1f/%.1f/%.1f",
				residualL, residualR,
				leftGrip.x, leftGrip.y, leftGrip.z,
				rightGrip.x, rightGrip.y, rightGrip.z);
			//shoulder height against the neck before and after the arms solved, and how the
			//neck and head lean against the seat up axis, the numbers behind a shrug
			NiAVObject* head = root->GetObjectByName(&headKey);
			if (neck && head && r.nodes.spine2) {
				NiVector3 neckDir = VectorSub(neck->m_transformWorld.translate, r.nodes.spine2->m_transformWorld.translate);
				NiVector3 headDir = VectorSub(head->m_transformWorld.translate, neck->m_transformWorld.translate);
				float neckLean = NormalizeVector(neckDir) ? VectorDot(neckDir, forward) : 0;
				float headLean = NormalizeVector(headDir) ? VectorDot(headDir, forward) : 0;
				NiVector3 elbowL = VectorSub(n.forearmL->m_transformWorld.translate, n.upperArmL->m_transformWorld.translate);
				NiVector3 elbowR = VectorSub(n.forearmR->m_transformWorld.translate, n.upperArmR->m_transformWorld.translate);
				Log("bicycle shoulders: L %.1f -> %.1f R %.1f -> %.1f against the neck, neck lean %.2f head lean %.2f, clavicle reach %u, elbows out/down/fwd L %.1f/%.1f/%.1f R %.1f/%.1f/%.1f",
					shoulderBeforeL, n.upperArmL->m_transformWorld.translate.z - neckZ,
					shoulderBeforeR, n.upperArmR->m_transformWorld.translate.z - neckZ,
					neckLean, headLean, s_cfg.bicycleClavicleReach,
					VectorDot(elbowL, side), -VectorDot(elbowL, up), VectorDot(elbowL, forward),
					-VectorDot(elbowR, side), -VectorDot(elbowR, up), VectorDot(elbowR, forward));
			}
			NiFixedString pelvisKey = NiFixedString::Intern("Bip01 Pelvis");
			NiAVObject* pelvis = root->GetObjectByName(&pelvisKey);
			bhkRagdollController* ragdoll = actor->ragDollController;
			NiAVObject* bip = r.visualPivot ? r.visualPivot->m_parent : nullptr;
			if (pelvis && r.vehicleFrame)
				Log("bicycle rider pelvis %.1f above the seat frame, grips %.1f, pivot parent %s local z %.1f, nonaccum local z %.1f, pivot local z %.1f, foot ik active %u pelvis offset %.2f, dab %.2f",
					pelvis->m_transformWorld.translate.z - r.vehicleFrame->m_transformWorld.translate.z,
					leftGrip.z - r.vehicleFrame->m_transformWorld.translate.z,
					bip && *(const char**)((UInt8*)bip + 0x8) ? *(const char**)((UInt8*)bip + 0x8) : "?",
					bip ? bip->m_transformLocal.translate.z : 0,
					r.motorcycleNonAccum ? r.motorcycleNonAccum->m_transformLocal.translate.z : 0,
					r.visualPivot ? r.visualPivot->m_transformLocal.translate.z : 0,
					ragdoll ? ragdoll->footIKActive : 0u, ragdoll ? ragdoll->footIKPelvisOffset : 0,
					r.dabWeight);
		}
		if (shoulderProbe) TraceBicycleShoulders(r, actor, root, "after");
		if (shoulderProbe && posture) BarPosture::Trace();
		return residualL < 0.25f && (weaponArm || residualR < 0.25f);
	}
	bool ApplyBicycleGripPose(PlayerCharacter* pc)
	{
		return ApplyBicycleGripPose(s_player, (Actor*)pc);
	}
	static bool BicycleLegNodesReady(const BicycleRider& r)
	{
		const BicycleLegNodes& n = r.legNodes;
		return n.thighL && n.thighR && n.calfL && n.calfR
			&& n.footL && n.footR && n.toeL && n.toeR;
	}
	static BicycleLegNodes FindBicycleLegNodes(NiNode* root)
	{
		static const char* const s_names[] = {
			"Bip01 Pelvis",
			"Bip01 L Thigh", "Bip01 R Thigh",
			"Bip01 L Calf", "Bip01 R Calf",
			"Bip01 L Foot", "Bip01 R Foot",
			"Bip01 L Toe0", "Bip01 R Toe0"
		};
		constexpr UInt32 kCount = sizeof s_names / sizeof s_names[0];
		static_assert(sizeof(BicycleLegNodes) == kCount * sizeof(NiAVObject*));
		static const char* s_keys[kCount] = {};
		BicycleLegNodes nodes;
		FindNodes(root, s_names, s_keys, kCount, (NiAVObject**)&nodes);
		return nodes;
	}
	static bool ResolveBicycleLegNodes(BicycleRider& r, NiNode* root)
	{
		if (root != r.legSceneRoot) {
			r.legSceneRoot = root;
			r.legNodesResolved = false;
		}
		if (r.legNodesResolved)
			return BicycleLegNodesReady(r);
		r.legNodesResolved = true;
		r.legEpoch = SeatNodeEpoch::g_current;
		r.legNodes = FindBicycleLegNodes(root);
		bool ready = BicycleLegNodesReady(r);
		Log("bicycle pedal leg nodes %s", ready ? "ready" : "missing");
		return ready;
	}
	static void RefreshBicycleRiderNodes(BicycleRider& r, NiNode* root)
	{
		RefreshBicycleVehicleNodes(r, nullptr);
		if (!root) return;
		if ((r.visualPivot || r.motorcycleNonAccum) && root == r.sceneRoot && SeatNodeEpoch::Stale(r.pivotEpoch)) {
			static const char* const s_names[2] = { "Bip01 NonAccum", kRiderPivotName };
			static const char* s_keys[2] = {};
			NiAVObject* nodes[2];
			FindNodes(root, s_names, s_keys, 2, nodes);
			r.motorcycleNonAccum = nodes[0];
			r.visualPivot = (NiNode*)nodes[1];
		}
		if (r.nodesResolved && root == r.nodesRoot && SeatNodeEpoch::Stale(r.nodesEpoch))
			r.nodes = FindBicycleRiderNodes(root);
		if (r.legNodesResolved && root == r.legSceneRoot && SeatNodeEpoch::Stale(r.legEpoch))
			r.legNodes = FindBicycleLegNodes(root);
		RefreshBicycleHandGrip(r.handGrip, root);
	}
	static void RefreshBicycleVehicleNodes(BicycleRider& r, TESObjectREFR* veh)
	{
		if ((!r.vehicleFrame && !r.gripNodesResolved) || !SeatNodeEpoch::Stale(r.vehicleEpoch)) return;
		if (!veh) veh = ResolveVehicleRef(r.vehicleRefID);
		NiNode* root = veh ? (NiNode*)GetVehicleNode(veh) : nullptr;
		if (root != r.vehicleSceneRoot) root = nullptr;
		auto find = [root](const char* name) { return root ? FindNode(root, name) : nullptr; };
		if (r.vehicleFrame) r.vehicleFrame = find("RotControl");
		if (r.gripNodesResolved) {
			r.gripL = find("BicycleGripL");
			r.gripR = find("BicycleGripR");
			r.pedalL = find("BicyclePedalL");
			r.pedalR = find("BicyclePedalR");
		}
	}
	static float SolveBicycleRiderLeg(BicycleRider& r, NiAVObject* thigh, NiAVObject* calf,
		NiAVObject* foot, NiAVObject* toe, const NiVector3& target,
		const NiVector3& forward, const NiVector3& up, const NiVector3& outward,
		const CycleContact::Foot* contact = nullptr)
	{
		NiVector3 hip = thigh->m_transformWorld.translate;
		NiVector3 knee = calf->m_transformWorld.translate;
		NiVector3 ankle = foot->m_transformWorld.translate;
		RiderIK::TwoBone solve;
		if (!RiderIK::SolveTwoBone(ToIK(hip), ToIK(knee), ToIK(ankle), ToIK(target),
			RiderIK::LegPole(ToIK(hip), ToIK(forward), ToIK(up), ToIK(outward)),
			ToIK(forward), solve))
			return 999.0f;
		AimBicycleRiderNode(&r, thigh, knee, FromIK(solve.joint));
		AimBicycleRiderNode(&r, calf, foot->m_transformWorld.translate, target);
		//level the foot, toe kept forward on the pedal platform
		NiVector3 footWorld = foot->m_transformWorld.translate;
		NiVector3 toeDir = VectorSub(toe->m_transformWorld.translate, footWorld);
		float toeLength = VectorLength(toeDir);
		NiVector3 flat = VectorAddScaled(toeDir, up, -VectorDot(toeDir, up));
		if (contact) {
			flat = VectorAddScaled(NiVector3(0, 0, 0), forward, contact->forward);
			flat = VectorAddScaled(flat, up, -contact->down);
			flat = VectorAddScaled(flat, outward, CycleContact::kToeOut);
		}
		if (NormalizeVector(flat) && toeLength > 0.1f)
			AimBicycleRiderNode(&r, foot, toe->m_transformWorld.translate,
				VectorAddScaled(footWorld, flat, toeLength));
		return VectorLength(VectorSub(foot->m_transformWorld.translate, target));
	}
	float SolveRiderLeg(BicycleRider& rider, bool left, const NiVector3& target,
		const NiVector3& forward, const NiVector3& up, const NiVector3& outward)
	{
		const auto& n = rider.legNodes;
		return SolveBicycleRiderLeg(rider, left ? n.thighL : n.thighR, left ? n.calfL : n.calfR,
			left ? n.footL : n.footR, left ? n.toeL : n.toeR, target, forward, up, outward);
	}

	static void ApplyRiderWorldDelta(BicycleRider& r, NiAVObject* node, const NiMatrix33& delta)
	{
		if (!node || !node->m_parent) return;
		auto mul = (void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply;
		ClaimRiderBone(r, node);
		//world recomputed from the parent, the cached world is stale after a restore
		NiMatrix33 curWorld;
		mul(&node->m_parent->m_transformWorld.rotate, &curWorld, &node->m_transformLocal.rotate);
		NiMatrix33 world;
		mul((NiMatrix33*)&delta, &world, &curWorld);
		NiMatrix33 parentInverse;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 3; ++col)
				parentInverse.cr[row][col] = node->m_parent->m_transformWorld.rotate.cr[col][row];
		mul(&parentInverse, &node->m_transformLocal.rotate, &world);
		SquareRotation(node->m_transformLocal.rotate);
		CommitRiderBone(r, node);
		UpdateSceneObject((UInt8*)node);
	}
	static void BuildAxisAngle(const NiVector3& axis, float radians, NiMatrix33& out)
	{
		float sine = sinf(radians), cosine = cosf(radians);
		float oneMinusCosine = 1.0f - cosine;
		float x = axis.x, y = axis.y, z = axis.z;
		out = {
			cosine + x*x*oneMinusCosine, x*y*oneMinusCosine - z*sine, x*z*oneMinusCosine + y*sine,
			y*x*oneMinusCosine + z*sine, cosine + y*y*oneMinusCosine, y*z*oneMinusCosine - x*sine,
			z*x*oneMinusCosine - y*sine, z*y*oneMinusCosine + x*sine, cosine + z*z*oneMinusCosine
		};
	}
	//how the riding stance holds the upper body within the rider's frame, taken from the player's own settled stance
	struct DeckStance {
		bool held = false;
		float chest[9], head[9], armL[9], armR[9], foreL[9], foreR[9];
	};
	static DeckStance s_deckStance;

	static void RotationRows(const NiMatrix33& rotation, float out[9])
	{
		for (int row = 0; row < 3; row++)
			for (int col = 0; col < 3; col++) out[row * 3 + col] = rotation.cr[row][col];
	}

	//measured is the bone read against the stance, turned the bone that takes the turn back
	static void CalmDeckBone(BicycleRider& r, const float frame[9], NiAVObject* measured, NiAVObject* turned, const float stance[9], float share)
	{
		float world[9], want[9], axis[3], radians = 0;
		RotationRows(measured->m_transformWorld.rotate, world);
		DeckCalm::Out(frame, stance, want);
		if (!DeckCalm::Turn(world, want, axis, radians)) return;
		NiMatrix33 delta;
		BuildAxisAngle({axis[0], axis[1], axis[2]}, radians * share, delta);
		ApplyRiderWorldDelta(r, turned, delta);
	}

	//the pack clip's torso, head and arms drawn part of the way back to the riding stance, parents before children
	static void CalmDeckPose(BicycleRider& r)
	{
		const BicycleRiderNodes& n = r.nodes;
		if (!n.head) return;
		float frame[9];
		RotationRows(r.visualPivot->m_transformWorld.rotate, frame);
		struct Bone {
			NiAVObject *measured, *turned;
			float* stance;
		};
		DeckStance& s = s_deckStance;
		const Bone bones[] = {{n.spine2, n.spine, s.chest}, {n.head, n.head, s.head}, {n.upperArmL, n.upperArmL, s.armL},
			{n.forearmL, n.forearmL, s.foreL}, {n.upperArmR, n.upperArmR, s.armR}, {n.forearmR, n.forearmR, s.foreR}};
		if (&r == &s_player && DeckAnim::RiderInStance()) {
			for (const Bone& bone : bones) {
				float world[9];
				RotationRows(bone.measured->m_transformWorld.rotate, world);
				DeckCalm::Within(frame, world, bone.stance);
			}
			if (!s.held) Log("deck calm: riding stance taken, upper body drawn back by %.0f%% of each clip's share", s_cfg.deckAnimCalm * 100.0f);
			s.held = true;
		}
		float share = (r.deckPack ? DeckAnim::RiderCalm(*r.deckPack) : DeckAnim::RiderCalm()) * s_cfg.deckAnimCalm;
		if (!s.held || !(share > 0.01f)) return;
		if (share > 1.0f) share = 1.0f;
		for (const Bone& bone : bones) CalmDeckBone(r, frame, bone.measured, bone.turned, bone.stance, share);
	}

	//a player riding switch turns the chest and the head down the travel, the spine shares the chest's turn and the neck
	//and the head the rest
	static void TurnDeckSwitch(BicycleRider& r, const NiVector3& forward)
	{
		const BicycleRiderNodes& n = r.nodes;
		float share = &r == &s_player ? DeckSwitch::Share(DeckLeanSign(r), DeckAnim::RiderFacing(), DeckPolicy::kQuarter) * s_cfg.deckSwitchTurn : 0;
		if (!n.spine || !n.spine1 || !n.spine2 || !n.neck || !n.head || !(share > 0.01f)) return;
		if (share > 1.0f) share = 1.0f;
		const NiMatrix33& chest = n.spine2->m_transformWorld.rotate;
		const NiMatrix33& head = n.head->m_transformWorld.rotate;
		float up[3] = {r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2]};
		float nose[3] = {forward.x, forward.y, forward.z};
		//a bone faces along its own y
		float chestLook[3] = {chest.cr[0][1], chest.cr[1][1], chest.cr[2][1]};
		float headLook[3] = {head.cr[0][1], head.cr[1][1], head.cr[2][1]};
		DeckSwitch::Turns turns = DeckSwitch::Mirror(up, nose, chestLook, headLook);
		NiVector3 axis = {up[0], up[1], up[2]};
		const struct {
			NiAVObject* bone;
			float turn;
		} parts[] = {{n.spine, turns.chest * 0.4f}, {n.spine1, turns.chest * 0.3f}, {n.spine2, turns.chest * 0.3f},
			{n.neck, (turns.head - turns.chest) * 0.5f}, {n.head, (turns.head - turns.chest) * 0.5f}};
		for (const auto& part : parts) {
			if (part.turn == 0) continue;
			NiMatrix33 delta;
			BuildAxisAngle(axis, part.turn * share, delta);
			ApplyRiderWorldDelta(r, part.bone, delta);
		}
	}

	void ApplyRiderAmbientMotion(BicycleRider& r, Actor* actor)
	{
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		BeginRiderBonePass(r);
		//free-arm standing riders only, grip-armed poses keep their hands on the bars
		if (r.gripL || !r.pedalL || !actor || !r.visualPivot) return;
		if (!ResolveBicycleRiderNodes(r, actor->GetRefNiNode())) return;
		r.ambientPhase += *(float*)0x11F63A0;	//frame delta seconds
		if (r.ambientPhase > 3600.0f) r.ambientPhase -= 3600.0f;
		float p = r.ambientPhase;
		//the kf pack carries its own bob and sway, layering ours doubles the motion
		bool packAnims = DeckPackActive(r) || CyclePackActive(r);
		if (!packAnims) {
			float bob = 1.1f * (0.5f + 0.5f * sinf(p * 1.85f))
				+ 0.35f * sinf(p * 3.7f + 1.3f);
			r.visualPivot->m_transformLocal.translate.z -= bob;
			UpdateSceneObject((UInt8*)r.visualPivot);
		}
		NiVector3 forward = {
			r.rotation.cr[0][1],
			r.rotation.cr[1][1],
			r.rotation.cr[2][1]
		};
		if (!NormalizeVector(forward)) return;
		if (!packAnims) {
			float swayL = 0.085f * sinf(p * 1.6f) + 0.035f * sinf(p * 2.9f);
			float swayR = 0.085f * sinf(p * 1.6f + 2.4f) + 0.035f * sinf(p * 3.3f + 0.7f);
			NiMatrix33 delta;
			BuildAxisAngle(forward, swayL, delta);
			ApplyRiderWorldDelta(r, r.nodes.upperArmL, delta);
			if (!IsPlayerRider(actor) || !HorseGunPose::OwnsRightArm()) {
				BuildAxisAngle(forward, -swayR, delta);
				ApplyRiderWorldDelta(r, r.nodes.upperArmR, delta);
			}
		}
		if (DeckPackActive(r)) {
			CalmDeckPose(r);
			TurnDeckSwitch(r, forward);
		}
		//carve lean, body english into the turn as the travel line bends
		float carveLean = CarveLean::Step(r.carve, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, *(float*)0x11F63A0) * DeckLeanSign(r);
		if (carveLean != 0 && r.nodes.spine && (!packAnims || s_cfg.deckAnimCarveLean)) {
			NiMatrix33 delta;
			BuildAxisAngle(forward, carveLean, delta);
			ApplyRiderWorldDelta(r, r.nodes.spine, delta);
			//arms level out against the lean for balance
			BuildAxisAngle(forward, carveLean * -0.45f, delta);
			ApplyRiderWorldDelta(r, r.nodes.upperArmL, delta);
			ApplyRiderWorldDelta(r, r.nodes.upperArmR, delta);
		}
	}
	void ApplyRiderAmbientMotion(PlayerCharacter* pc)
	{
		ApplyRiderAmbientMotion(s_player, (Actor*)pc);
	}
	//the dab window, speeds in game units a second and lean as the sine of the roll
	constexpr float kDabEnterSpeed = 2.5f * 70.0f, kDabExitSpeed = 3.2f * 70.0f;
	constexpr float kDabLeanEnter = 0.06f, kDabLeanExit = 0.035f;
	//a stopped rider always has a foot down, no lean needed, lifted once rolling again
	constexpr float kDabStopEnter = 0.5f * 70.0f, kDabStopExit = 1.2f * 70.0f;
	constexpr float kDabSide = 12.0f;
	constexpr float kDabTurnWeight = 0.6f;	//sine of the steering angle folded into the lean signal
	constexpr float kDabReachSlack = 3.0f;	//units of knee bend the planted leg must keep
	constexpr float kDabMaxSlide = 3.0f;
	constexpr float kDabFootFwd = 6.0f; //units ahead of the hip, a dirt bike foot goes out and forward
	constexpr float kDabMaxShort = 8.0f; //units the plant may lift toward the hip when the leg falls short
	//the leg thrown out at speed, further out, well forward and skimming above the road
	constexpr float kLegOutExtra = 10.0f, kLegOutFwd = 24.0f, kLegOutHover = 6.0f;
	static NiVector3 RiderFrameToWorld(const BicycleRider& r, const NiVector3& local)
	{
		NiVector3 out = r.world;
		for (int a = 0; a < 3; ++a)
			(&out.x)[a] += r.rotation.cr[a][0] * local.x + r.rotation.cr[a][1] * local.y + r.rotation.cr[a][2] * local.z;
		return out;
	}
	static NiVector3 RiderFrameDirToWorld(const BicycleRider& r, const NiVector3& local)
	{
		NiVector3 out;
		for (int a = 0; a < 3; ++a)
			(&out.x)[a] = r.rotation.cr[a][0] * local.x + r.rotation.cr[a][1] * local.y + r.rotation.cr[a][2] * local.z;
		return out;
	}
	static NiVector3 WorldToRiderFrame(const BicycleRider& r, const NiVector3& world)
	{
		NiVector3 delta = VectorSub(world, r.world), out;
		for (int a = 0; a < 3; ++a)
			(&out.x)[a] = r.rotation.cr[0][a] * delta.x + r.rotation.cr[1][a] * delta.y + r.rotation.cr[2][a] * delta.z;
		return out;
	}
	//the inside foot leaves its peg for the ground through a slow turn, either foot at a
	//standstill, the other leg and the seat stay as the clip authored them
	//the boot turns from the clip's peg pose to toe forward and sole on the ground with the
	//ease, the leg solve alone snaps it level and leaves the sole where the calf put it
	static void OrientMotorcycleBoot(BicycleRider& r, int index, NiAVObject* foot, NiAVObject* toe,
		const NiVector3& forward, const NiVector3& up, float ease)
	{
		NiVector3 authoredToe = RiderFrameDirToWorld(r, r.dabToe[index]);
		NiVector3 authoredSole = RiderFrameDirToWorld(r, r.dabSole[index]);
		const NiVector3& footWorld = foot->m_transformWorld.translate;
		NiVector3 toeDir = VectorSub(toe->m_transformWorld.translate, footWorld);
		float toeLength = VectorLength(toeDir);
		NiVector3 flat = VectorAddScaled(forward, up, -VectorDot(forward, up));
		if (toeLength > 0.1f && NormalizeVector(authoredToe) && NormalizeVector(flat)) {
			NiVector3 want = VectorAddScaled(authoredToe, VectorSub(flat, authoredToe), ease);
			if (NormalizeVector(want))
				AimBicycleRiderNode(&r, foot, toe->m_transformWorld.translate, VectorAddScaled(footWorld, want, toeLength));
		}
		toeDir = VectorSub(toe->m_transformWorld.translate, footWorld);
		if (NormalizeVector(toeDir) && NormalizeVector(authoredSole)) {
			NiVector3 down = {-up.x, -up.y, -up.z};
			NiVector3 want = VectorAddScaled(authoredSole, VectorSub(down, authoredSole), ease);
			const NiMatrix33& m = foot->m_transformWorld.rotate;
			NiVector3 sole = {m.cr[0][0], m.cr[1][0], m.cr[2][0]};
			//both taken square to the toe so the turn is a roll about it
			want = VectorAddScaled(want, toeDir, -VectorDot(want, toeDir));
			sole = VectorAddScaled(sole, toeDir, -VectorDot(sole, toeDir));
			if (NormalizeVector(want) && NormalizeVector(sole))
				AimBicycleRiderNode(&r, foot, VectorAddScaled(footWorld, sole, 1.0f), VectorAddScaled(footWorld, want, 1.0f));
		}
	}

	constexpr float kKickBlendIn = 10.0f; //1/s the kicking leg takes over from the pose it found
	constexpr float kKickBlendOut = 5.0f; //1/s it hands the leg back

	//the right boot leaves its peg for the lever, lifts to the top, drives through the stroke
	//and comes back, the dab's anchors give it the peg and the clip's boot pose
	static void QuaternionFromMatrix(const NiMatrix33& m, float q[4])
	{
		float trace = m.cr[0][0] + m.cr[1][1] + m.cr[2][2];
		if (trace > 0) {
			float s = sqrtf(trace + 1.0f) * 2;
			q[0] = 0.25f * s;
			q[1] = (m.cr[2][1] - m.cr[1][2]) / s;
			q[2] = (m.cr[0][2] - m.cr[2][0]) / s;
			q[3] = (m.cr[1][0] - m.cr[0][1]) / s;
		} else if (m.cr[0][0] > m.cr[1][1] && m.cr[0][0] > m.cr[2][2]) {
			float s = sqrtf(1.0f + m.cr[0][0] - m.cr[1][1] - m.cr[2][2]) * 2;
			q[0] = (m.cr[2][1] - m.cr[1][2]) / s;
			q[1] = 0.25f * s;
			q[2] = (m.cr[0][1] + m.cr[1][0]) / s;
			q[3] = (m.cr[0][2] + m.cr[2][0]) / s;
		} else if (m.cr[1][1] > m.cr[2][2]) {
			float s = sqrtf(1.0f + m.cr[1][1] - m.cr[0][0] - m.cr[2][2]) * 2;
			q[0] = (m.cr[0][2] - m.cr[2][0]) / s;
			q[1] = (m.cr[0][1] + m.cr[1][0]) / s;
			q[2] = 0.25f * s;
			q[3] = (m.cr[1][2] + m.cr[2][1]) / s;
		} else {
			float s = sqrtf(1.0f + m.cr[2][2] - m.cr[0][0] - m.cr[1][1]) * 2;
			q[0] = (m.cr[1][0] - m.cr[0][1]) / s;
			q[1] = (m.cr[0][2] + m.cr[2][0]) / s;
			q[2] = (m.cr[1][2] + m.cr[2][1]) / s;
			q[3] = 0.25f * s;
		}
	}

	static void MatrixFromQuaternion(const float q[4], NiMatrix33& m)
	{
		float w = q[0], x = q[1], y = q[2], z = q[3];
		m.cr[0][0] = 1 - 2 * (y * y + z * z);
		m.cr[0][1] = 2 * (x * y - z * w);
		m.cr[0][2] = 2 * (x * z + y * w);
		m.cr[1][0] = 2 * (x * y + z * w);
		m.cr[1][1] = 1 - 2 * (x * x + z * z);
		m.cr[1][2] = 2 * (y * z - x * w);
		m.cr[2][0] = 2 * (x * z - y * w);
		m.cr[2][1] = 2 * (y * z + x * w);
		m.cr[2][2] = 1 - 2 * (x * x + y * y);
	}

	//the node keeps the pose it was found in blended toward the one the solver gave it
	static void BlendLocalRotation(BicycleRider& r, NiAVObject* node, const NiMatrix33& found, float weight)
	{
		if (!node) return;
		if (weight >= 0.999f) return;
		float a[4], b[4], q[4];
		QuaternionFromMatrix(found, a);
		QuaternionFromMatrix(node->m_transformLocal.rotate, b);
		float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
		float sign = dot < 0 ? -1.0f : 1.0f;
		float length = 0;
		for (int i = 0; i < 4; ++i) {
			q[i] = a[i] + (b[i] * sign - a[i]) * weight;
			length += q[i] * q[i];
		}
		if (!(length > 1e-8f) || !std::isfinite(length)) return;
		length = sqrtf(length);
		for (int i = 0; i < 4; ++i) q[i] /= length;
		ClaimRiderBone(r, node);
		MatrixFromQuaternion(q, node->m_transformLocal.rotate);
		CommitRiderBone(r, node);
		UpdateSceneObject((UInt8*)node);
	}

	static bool ApplyMotorcycleKick(BicycleRider& r, Actor* actor, bool allowed)
	{
		unsigned index = 0;
		float t = 1;
		float dt = *(float*)0x11F63A0;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		bool stroke = allowed && IsPlayerRider(actor) && r.worldValid && Kickstart::Stroke(s_cur->engineDemand, index, t);
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || r.dabPegRoot != root || !ResolveBicycleLegNodes(r, root)) stroke = false;
		//the leg always blends in and out, whatever ends the stroke
		r.kickWeight += (stroke ? kKickBlendIn : -kKickBlendOut) * dt;
		if (r.kickWeight > 1) r.kickWeight = 1;
		if (r.kickWeight <= 0.001f) {
			r.kickWeight = 0;
			r.kickActive = false;
			return false;
		}
		if (!root || r.dabPegRoot != root || !ResolveBicycleLegNodes(r, root)) return false;
		if (!stroke) t = 1;
		BicycleLegNodes& n = r.legNodes;
		NiMatrix33 found[3];
		memcpy(&found[0], &n.thighR->m_transformLocal.rotate, sizeof(NiMatrix33));
		memcpy(&found[1], &n.calfR->m_transformLocal.rotate, sizeof(NiMatrix33));
		memcpy(&found[2], &n.footR->m_transformLocal.rotate, sizeof(NiMatrix33));
		NiVector3 up = {r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2]};
		if (!NormalizeVector(up)) up = {0, 0, 1};
		NiVector3 forward = {r.rotation.cr[0][1], r.rotation.cr[1][1], r.rotation.cr[2][1]};
		forward = VectorAddScaled(forward, up, -VectorDot(forward, up));
		if (!NormalizeVector(forward)) return false;
		NiVector3 side = VectorCross(up, forward);
		if (!NormalizeVector(side)) return false;
		bool leftIsPlus = VectorDot(VectorSub(n.thighL->m_transformWorld.translate, n.thighR->m_transformWorld.translate), side) > 0;
		NiVector3 outward = leftIsPlus ? NiVector3(-side.x, -side.y, -side.z) : side;
		float lift, ahead, out;
		KickstartPolicy::FootPath(t, lift, ahead, out);
		NiVector3 target = RiderFrameToWorld(r, r.dabPeg[1]);
		target = VectorAddScaled(target, up, lift);
		target = VectorAddScaled(target, forward, ahead);
		target = VectorAddScaled(target, outward, out);
		float residual = SolveBicycleRiderLeg(r, n.thighR, n.calfR, n.footR, n.toeR, target, forward, up, outward);
		OrientMotorcycleBoot(r, 1, n.footR, n.toeR, forward, up, 0);
		float ease = r.kickWeight * r.kickWeight * (3.0f - 2.0f * r.kickWeight);
		BlendLocalRotation(r, n.thighR, found[0], ease);
		BlendLocalRotation(r, n.calfR, found[1], ease);
		BlendLocalRotation(r, n.footR, found[2], ease);
		if (!r.kickActive) {
			r.kickActive = true;
			Log("kickstart: stroke %u under way, foot residual %.2f", index, residual);
		}
		return true;
	}

	//a bike with no reverse gear backs up on the rider's feet, both plant on the ground and take
	//turns under the hips as the bike moves back, the dab's anchors give the pegs and boot poses
	static bool ApplyMotorcyclePaddle(BicycleRider& r, Actor* actor)
	{
		if (!IsPlayerRider(actor) || !r.worldValid || !s_cfg.paddleReverse) return false;
		float dt = *(float*)0x11F63A0;
		float backward = -s_cur->planarMotion.speed;
		bool want = s_actions.reverse > 0.1f && !s_airborne && s_dynamics.direction < 0
			&& backward < s_cfg.paddleSpeed * 70.0f * 1.5f && backward > -0.3f * 70.0f;
		bool wasDown = r.paddleWeight > 0;
		r.paddleWeight = PaddleReverse::Weight(r.paddleWeight, want, dt);
		if (r.paddleWeight <= 0.001f) {
			r.paddleLogged = false;
			return false;
		}
		NiNode* root = actor->GetRefNiNode();
		if (!root || r.dabPegRoot != root || !ResolveBicycleLegNodes(r, root)) return false;
		BicycleLegNodes& n = r.legNodes;
		NiVector3 up = {r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2]};
		if (!NormalizeVector(up)) up = {0, 0, 1};
		NiVector3 forward = {r.rotation.cr[0][1], r.rotation.cr[1][1], r.rotation.cr[2][1]};
		forward = VectorAddScaled(forward, up, -VectorDot(forward, up));
		if (!NormalizeVector(forward)) return false;
		NiVector3 side = VectorCross(up, forward);
		if (!NormalizeVector(side)) return false;
		bool leftIsPlus = VectorDot(VectorSub(n.thighL->m_transformWorld.translate, n.thighR->m_transformWorld.translate), side) > 0;
		if (!wasDown) PaddleReverse::Begin(r.paddleFoot[0], r.paddleFoot[1]);
		float floorZ;
		bool grounded = RiderIK::AnkleFloor(RiderGroundZ(), floorZ);
		TESObjectREFR* veh = ResolveVehicleRef();
		float ease = r.paddleWeight * r.paddleWeight * (3.0f - 2.0f * r.paddleWeight);
		NiAVObject* thighs[2] = {n.thighL, n.thighR};
		NiAVObject* calves[2] = {n.calfL, n.calfR};
		NiAVObject* feet[2] = {n.footL, n.footR};
		NiAVObject* toes[2] = {n.toeL, n.toeR};
		float residual = 0;
		for (int i = 0; i < 2; ++i) {
			bool left = i == 0;
			NiVector3 outward = left == leftIsPlus ? side : NiVector3(-side.x, -side.y, -side.z);
			float rel, lift;
			PaddleReverse::Step(r.paddleFoot[i], backward > 0 ? backward : 0, dt, rel, lift);
			const NiVector3& hip = thighs[i]->m_transformWorld.translate;
			NiVector3 plant = VectorAddScaled(hip, forward, rel);
			plant = VectorAddScaled(plant, outward, PaddleReverse::kFootOut);
			float footFloor = floorZ, ground;
			int material = -1;
			if (veh && ProbeGround(plant.x, plant.y, hip.z, VehicleFilterInfo(veh, 37), &ground, &material, nullptr, veh, actor)
				&& std::isfinite(ground) && ground < hip.z && ground > hip.z - 100.0f)
				RiderIK::AnkleFloor(ground, footFloor);
			plant.z = footFloor + lift;
			float reach = VectorLength(VectorSub(calves[i]->m_transformWorld.translate, hip))
				+ VectorLength(VectorSub(feet[i]->m_transformWorld.translate, calves[i]->m_transformWorld.translate));
			NiVector3 toward = VectorSub(plant, hip);
			float distance = VectorLength(toward);
			float shortfall = distance - (reach - kDabReachSlack);
			if (shortfall > 0 && distance > 0.1f) plant = VectorAddScaled(hip, toward, (distance - shortfall) / distance);
			NiVector3 peg = RiderFrameToWorld(r, r.dabPeg[i]);
			NiVector3 target = grounded ? VectorAddScaled(peg, VectorSub(plant, peg), ease) : peg;
			float foot = SolveBicycleRiderLeg(r, thighs[i], calves[i], feet[i], toes[i], target, forward, up, outward);
			if (foot > residual) residual = foot;
			OrientMotorcycleBoot(r, i, feet[i], toes[i], forward, up, grounded ? ease : 0);
		}
		if (!r.paddleLogged) {
			r.paddleLogged = true;
			Log("motorcycle paddle: both feet down, backward %.2f m/s residual %.2f", backward / 70.0f, residual);
		}
		return true;
	}

	static float s_dabDiagBudget = 4;

	static void DabDiag(BicycleRider& r, const char* what, float a = 0, float b = 0, float c = 0)
	{
		s_dabDiagBudget += *(float*)0x11F63A0 * 4;
		if (s_dabDiagBudget > 4) s_dabDiagBudget = 4;
		if (s_dabDiagBudget < 1) return;
		s_dabDiagBudget -= 1;
		Log("motorcycle dab diag: %s (%.2f %.2f %.2f) side %d weight %.2f speed %.1f", what, a, b, c, r.dabSide, r.dabWeight,
			s_cur->planarMotion.speed / 70.0f);
	}

	void NoteMotorcycleDabSkipped(const char* reason)
	{
		if (s_player.dabDiagWeight > 0.1f) DabDiag(s_player, reason);
		s_player.dabDiagWeight = 0;
	}

	static bool ApplyMotorcycleDab(BicycleRider& r, Actor* actor)
	{
		if (!IsPlayerRider(actor) || !r.worldValid) {
			if (r.dabDiagWeight > 0.1f) DabDiag(r, "released, rider world invalid");
			r.dabDiagWeight = 0;
			return false;
		}
		MotorcycleDab::Tuning tuning;
		tuning.enterSpeed = s_cfg.dabEnterSpeed * 70.0f;
		tuning.exitSpeed = s_cfg.dabExitSpeed * 70.0f;
		tuning.pivot = s_cfg.dabPivot;
		tuning.legOutSpeed = s_cfg.dabLegOutSpeed * 70.0f;
		tuning.grip = s_cfg.dabGrip;
		if (!MotorcycleDab::Enabled(tuning)) return false;
		NiNode* root = actor->GetRefNiNode();
		RefreshBicycleRiderNodes(r, root);
		if (!root || !ResolveBicycleLegNodes(r, root)) {
			if (r.dabDiagWeight > 0.1f) DabDiag(r, "released, leg nodes unresolved");
			r.dabDiagWeight = 0;
			return false;
		}
		BicycleLegNodes& n = r.legNodes;
		NiVector3 up = {r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2]};
		if (!NormalizeVector(up)) up = {0, 0, 1};
		NiVector3 forward = {r.rotation.cr[0][1], r.rotation.cr[1][1], r.rotation.cr[2][1]};
		forward = VectorAddScaled(forward, up, -VectorDot(forward, up));
		if (!NormalizeVector(forward)) return false;
		NiVector3 side = VectorCross(up, forward);
		if (!NormalizeVector(side)) return false;
		//the authored feet, taken every frame both sit on the pegs so a planted leg returns
		//there, a skeleton rebuilt under the same root address refreshes them the same way
		if (r.dabWeight <= 0) {
			r.dabPeg[0] = WorldToRiderFrame(r, n.footL->m_transformWorld.translate);
			r.dabPeg[1] = WorldToRiderFrame(r, n.footR->m_transformWorld.translate);
			NiAVObject* feet[2] = {n.footL, n.footR};
			NiAVObject* toes[2] = {n.toeL, n.toeR};
			for (int i = 0; i < 2; ++i) {
				//directions only, the frame origin is removed again by the same transform
				r.dabToe[i] = VectorSub(WorldToRiderFrame(r, toes[i]->m_transformWorld.translate), r.dabPeg[i]);
				const NiMatrix33& m = feet[i]->m_transformWorld.rotate;
				//the boot's local x points down through the sole
				r.dabSole[i] = VectorSub(WorldToRiderFrame(r, VectorAddScaled(feet[i]->m_transformWorld.translate, NiVector3(m.cr[0][0], m.cr[1][0], m.cr[2][0]), 1.0f)), r.dabPeg[i]);
			}
			r.dabPegRoot = root;
		}
		if (r.dabPegRoot != root) {
			if (r.dabDiagWeight > 0.1f) DabDiag(r, "released, skeleton root changed");
			r.dabDiagWeight = 0;
			return false;
		}
		NiVector3 sideFlat = {side.x, side.y, 0};
		float lean = NormalizeVector(sideFlat) ? VectorDot(up, sideFlat) : 0;
		if (r.gripL && r.gripL->m_parent) {
			NiMatrix33 fork;
			((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
				&r.gripL->m_parent->m_transformWorld.rotate, &fork, &r.axisCorrection);
			NiVector3 forkForward = {fork.cr[0][1], fork.cr[1][1], fork.cr[2][1]};
			float turn = VectorDot(forkForward, sideFlat);
			if (std::isfinite(turn)) lean += turn * tuning.turnWeight;
		}
		bool leftIsPlus = VectorDot(VectorSub(n.thighL->m_transformWorld.translate,
										n.thighR->m_transformWorld.translate),
							  side)
			> 0;
		MotorcycleDab::Signals in;
		in.dt = *(float*)0x11F63A0;
		in.speed = fabsf(s_cur->planarMotion.speed);
		in.lean = lean;
		in.leanSide = leftIsPlus ? -1 : 1;
		float floorZ = 0;
		MotorcycleDab::State state = {r.dabSide, r.dabWeight, r.dabLean, r.dabHeld, r.dabGroundLoss};
		MotorcycleDab::Filter(state, tuning, in);
		bool rawGrounded = !s_airborne && RiderIK::AnkleFloor(RiderGroundZ(), floorZ);
		in.grounded = MotorcycleDab::HoldGround(state, tuning, rawGrounded, in.dt) || rawGrounded;
		//a probe dropout keeps the planted foot on the floor it last stood on
		if (!rawGrounded && in.grounded && r.dabFloorValid) floorZ = r.dabFloor;
		if (r.dabDiagWeight > 0.1f && r.dabDiagGrounded && !in.grounded)
			DabDiag(r, "lost the ground, airborne / ground z", s_airborne ? 1.0f : 0, RiderGroundZ());
		bool probed = false;
		int want = MotorcycleDab::Want(state, tuning, in);
		int footSide = want ? want : r.dabSide;
		bool left = footSide < 0;
		NiAVObject* thigh = left ? n.thighL : n.thighR;
		NiAVObject* calf = left ? n.calfL : n.calfR;
		NiAVObject* foot = left ? n.footL : n.footR;
		NiAVObject* toe = left ? n.toeL : n.toeR;
		NiVector3 outward = left == leftIsPlus ? side : NiVector3(-side.x, -side.y, -side.z);
		NiVector3 plant = NiVector3(0, 0, 0);
		float shortfall = 0;
		float legOut = MotorcycleDab::LegOut(tuning, in.speed);
		//a leg thrown out at speed skims whatever is there, only a planted foot needs the ground in reach
		float maxShort = kDabMaxShort + kDabMaxShort * 4 * legOut;
		if (footSide && in.grounded) {
			const NiVector3& hip = thigh->m_transformWorld.translate;
			plant = VectorAddScaled(hip, outward, s_cfg.dabFootOut + kLegOutExtra * legOut);
			plant = VectorAddScaled(plant, forward, kDabFootFwd + (kLegOutFwd - kDabFootFwd) * legOut);
			//the ground under the foot itself, the wheel probes read the lowest contact and a
			//leaned bike on rough ground puts that well below where the boot lands
			TESObjectREFR* veh = ResolveVehicleRef();
			float ground;
			int material = -1;
			if (veh && ProbeGround(plant.x, plant.y, hip.z, VehicleFilterInfo(veh, 37), &ground, &material, nullptr, veh, actor)
				&& std::isfinite(ground) && ground < hip.z && ground > hip.z - 100.0f)
				RiderIK::AnkleFloor(ground, floorZ), probed = true;
			if (rawGrounded) {
				r.dabFloor = floorZ;
				r.dabFloorValid = true;
			}
			plant.z = floorZ + kLegOutHover * legOut;
			if (r.dabDiagValid && r.dabDiagWeight > 0.1f && fabsf(floorZ - r.dabDiagFloor) > 6.0f)
				DabDiag(r, probed ? "floor jumped under the boot probe" : "floor jumped on the wheel floor", r.dabDiagFloor, floorZ);
			float planted = VectorLength(NiVector3(plant.x - r.dabDiagPlant.x, plant.y - r.dabDiagPlant.y, 0));
			if (r.dabDiagValid && r.dabDiagWeight > 0.1f && r.dabDiagGrounded && planted > 15.0f)
				DabDiag(r, "plant point jumped across the ground", planted);
			float reach = VectorLength(VectorSub(calf->m_transformWorld.translate, hip))
				+ VectorLength(VectorSub(foot->m_transformWorld.translate, calf->m_transformWorld.translate));
			r.dabDiagPlant = plant;
			NiVector3 toward = VectorSub(plant, hip);
			float distance = VectorLength(toward);
			shortfall = distance - (reach - kDabReachSlack);
			//a floor beyond reach still gets the foot held at full stretch above it, the lift follows
			if (shortfall > 0 && distance > 0.1f)
				plant = VectorAddScaled(hip, toward, (distance - shortfall) / distance);
		}
		in.reachable = shortfall <= maxShort;
		if (want && !in.reachable && !r.dabRefusedLogged) {
			r.dabRefusedLogged = true;
			Log("motorcycle dab refused: %s foot short by %.1f, speed %.1f lean %.2f",
				left ? "left" : "right", shortfall, in.speed / 70.0f, lean);
		}
		if (in.reachable) r.dabRefusedLogged = false;
		MotorcycleDab::Step(state, tuning, in);
		if (r.dabDiagWeight > 0.1f && state.side != r.dabSide) DabDiag(r, "side switched", (float)r.dabSide, (float)state.side);
		if (r.dabDiagWeight > 0.1f && !want && !in.reachable) DabDiag(r, "out of reach, short by", shortfall, maxShort);
		r.dabDiagWeight = state.weight;
		r.dabDiagGrounded = in.grounded;
		r.dabDiagFloor = floorZ;
		r.dabDiagSide = state.side;
		r.dabDiagValid = true;
		r.dabSide = state.side;
		r.dabWeight = state.weight;
		r.dabLean = state.lean;
		r.dabHeld = state.held;
		r.dabGroundLoss = state.groundLoss;
		r.dabLegOut = legOut;
		if (!r.dabSide || r.dabWeight <= 0.01f) {
			r.dabLogged = false;
			return false;
		}
		NiVector3 peg = RiderFrameToWorld(r, r.dabPeg[r.dabSide < 0 ? 0 : 1]);
		if (!in.grounded) {
			if (r.dabWeight > 0.1f) DabDiag(r, "target snapped to the peg, no ground");
			plant = peg;
		}
		float ease = r.dabWeight * r.dabWeight * (3.0f - 2.0f * r.dabWeight);
		//the leg is solved onto the ground and the bones blend from the pose they were found in,
		//so the foot swings down an arc and nothing it passes through can snap it
		NiMatrix33 found[3];
		memcpy(&found[0], &thigh->m_transformLocal.rotate, sizeof(NiMatrix33));
		memcpy(&found[1], &calf->m_transformLocal.rotate, sizeof(NiMatrix33));
		memcpy(&found[2], &foot->m_transformLocal.rotate, sizeof(NiMatrix33));
		float residual = SolveBicycleRiderLeg(r, thigh, calf, foot, toe, plant, forward, up, outward);
		OrientMotorcycleBoot(r, r.dabSide < 0 ? 0 : 1, foot, toe, forward, up, 1);
		BlendLocalRotation(r, thigh, found[0], ease);
		BlendLocalRotation(r, calf, found[1], ease);
		BlendLocalRotation(r, foot, found[2], ease);
		if (!r.dabLogged) {
			r.dabLogged = true;
			Log("motorcycle dab: %s foot %s, speed %.1f lean %.2f short %.1f residual %.2f",
				r.dabSide < 0 ? "left" : "right", legOut > 0.5f ? "out" : "down", in.speed / 70.0f, lean, shortfall, residual);
		}
		return residual < 0.5f;
	}
	struct DeckFeetTrace {
		float seconds = 0, moved[2] = {}, most[2] = {}, held[2] = {};
		unsigned frames = 0;
	};
	static DeckFeetTrace s_deckFeetTrace;

	//planted is the ankle's height over the deck when the foot stands on it, centre the rider's place across the deck,
	//tuck the units the body has sunk under its clip's height
	static void PlantDeckFoot(BicycleRider& r, bool left, const NiVector3& deck, const NiVector3& deckUp,
		const NiVector3& deckSide, const NiVector3& riderUp, const NiVector3& forward, float planted, float centre, float tuck)
	{
		BicycleLegNodes& n = r.legNodes;
		NiAVObject* thigh = left ? n.thighL : n.thighR;
		NiAVObject* calf = left ? n.calfL : n.calfR;
		NiAVObject* foot = left ? n.footL : n.footR;
		NiAVObject* toe = left ? n.toeL : n.toeR;
		if (!thigh || !calf || !foot || !toe) return;
		NiVector3 hip = thigh->m_transformWorld.translate;
		NiVector3 knee = calf->m_transformWorld.translate;
		NiVector3 ankle = foot->m_transformWorld.translate;
		NiVector3 toeReach = VectorSub(toe->m_transformWorld.translate, ankle);
		NiVector3 fromDeck = VectorSub(ankle, deck);
		//the foot is judged where its clip stands it, a sunk body takes every foot back up with it
		float excess = VectorDot(fromDeck, deckUp) - planted + tuck;
		float weight = DeckFootPlant::Weight(excess, VectorDot(fromDeck, deckSide) - centre);
		if constexpr (Drivables::BuildMode::Developer)
			if (&r == &s_player) {
				DeckFeetTrace& t = s_deckFeetTrace;
				int i = left ? 0 : 1;
				t.moved[i] -= excess * weight;
				if (fabsf(excess * weight) > t.most[i]) t.most[i] = fabsf(excess * weight);
				t.held[i] += weight;
			}
		if (weight < 0.01f && !(tuck > 0)) return;
		NiVector3 target = VectorAddScaled(ankle, deckUp, tuck - excess * weight);
		RiderIK::TwoBone solve;
		//the knee keeps the side of the leg its clip bent it to
		if (!RiderIK::SolveTwoBone(ToIK(hip), ToIK(knee), ToIK(ankle), ToIK(target), ToIK(knee), ToIK(forward), solve)) return;
		AimBicycleRiderNode(&r, thigh, knee, FromIK(solve.joint));
		AimBicycleRiderNode(&r, calf, foot->m_transformWorld.translate, target);
		//the sole keeps its clip's set against the rider's frame, taken against the deck as far as the foot is held
		NiVector3 reach = VectorAddScaled(toeReach, deckUp, (VectorDot(toeReach, riderUp) - VectorDot(toeReach, deckUp)) * weight);
		AimBicycleRiderNode(&r, foot, toe->m_transformWorld.translate, VectorAddScaled(foot->m_transformWorld.translate, reach, 1.0f));
	}

	static DeckGrab::Vec ToGrab(const NiVector3& v) { return {v.x, v.y, v.z}; }

	//the player's grab: the body sinks until the hips squat over the deck, the torso bends toward the deck's edge between
	//the feet and the nearer hand takes it. returns the units the body sank
	static float ReachDeckGrab(BicycleRider& r, NiNode* root)
	{
		static bool s_reaching = false, s_left = false, s_told = false;
		static float s_edge = 1.0f;
		float reach = DeckGrab::Ease(DeckGrabRuntime::Reach());
		BicycleLegNodes& legs = r.legNodes;
		if (!(reach > 0.001f) || !r.visualPivot || !r.vehicleFrameLive || !r.vehicleFrame || s_cur->deckRide.flipTime > 0
			|| !legs.thighL || !legs.thighR || !legs.footL || !legs.footR || !ResolveBicycleRiderNodes(r, root)) {
			s_reaching = s_told = false;
			return 0;
		}
		NiMatrix33 deckRotation;
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&r.vehicleFrame->m_transformWorld.rotate, &deckRotation, &r.axisCorrection);
		NiVector3 deckUp = {deckRotation.cr[0][2], deckRotation.cr[1][2], deckRotation.cr[2][2]};
		NiVector3 deckSide = {deckRotation.cr[0][0], deckRotation.cr[1][0], deckRotation.cr[2][0]};
		if (!NormalizeVector(deckUp) || !NormalizeVector(deckSide)) return 0;
		const NiVector3& deck = r.vehicleFrame->m_transformWorld.translate;
		float top = s_cfg.riderZOffset + s_cfg.deckAnimZOff;
		NiVector3 hips = VectorAddScaled(legs.thighL->m_transformWorld.translate,
			VectorSub(legs.thighR->m_transformWorld.translate, legs.thighL->m_transformWorld.translate), 0.5f);
		float tuck = DeckGrab::Tuck(VectorDot(VectorSub(hips, deck), deckUp) - top) * reach;
		if (tuck > 0) {
			r.visualPivot->m_transformLocal.translate.z -= tuck;
			UpdateSceneObject((UInt8*)r.visualPivot);
		}
		//the deck's top on its centre line between the feet
		NiVector3 between = VectorAddScaled(legs.footL->m_transformWorld.translate,
			VectorSub(legs.footR->m_transformWorld.translate, legs.footL->m_transformWorld.translate), 0.5f);
		NiVector3 fromDeck = VectorSub(between, deck);
		NiVector3 centre = VectorAddScaled(between, deckUp, top + DeckGrab::kWrist - VectorDot(fromDeck, deckUp));
		centre = VectorAddScaled(centre, deckSide, s_cfg.riderSideOffset - VectorDot(fromDeck, deckSide));
		const BicycleRiderNodes& n = r.nodes;
		if (!s_reaching) {
			//the hand and the edge nearest each other when the reach begins hold for the whole grab
			float nearest = 1e9f;
			for (int hand = 0; hand < 2; hand++)
				for (float edge : {-1.0f, 1.0f}) {
					NiVector3 shoulder = (hand ? n.upperArmR : n.upperArmL)->m_transformWorld.translate;
					float gap = VectorLength(VectorSub(VectorAddScaled(centre, deckSide, edge * DeckGrab::kEdge), shoulder));
					if (gap < nearest) {
						nearest = gap;
						s_left = !hand;
						s_edge = edge;
					}
				}
			s_reaching = true;
		}
		NiVector3 point = VectorAddScaled(centre, deckSide, s_edge * DeckGrab::kEdge);
		NiAVObject* upperArm = s_left ? n.upperArmL : n.upperArmR;
		NiAVObject* forearm = s_left ? n.forearmL : n.forearmR;
		NiAVObject* hand = s_left ? n.handL : n.handR;
		float arm = VectorLength(VectorSub(forearm->m_transformWorld.translate, upperArm->m_transformWorld.translate))
			+ VectorLength(VectorSub(hand->m_transformWorld.translate, forearm->m_transformWorld.translate));
		NiVector3 hinge = n.spine->m_transformWorld.translate;
		DeckGrab::Vec axis;
		float lean = 0;
		if (DeckGrab::BendAxis(ToGrab(hinge), ToGrab(deckUp), ToGrab(point), axis)) {
			lean = DeckGrab::Lean(ToGrab(hinge), ToGrab(upperArm->m_transformWorld.translate), ToGrab(point), axis, arm) * reach;
			if (lean > 0.001f) {
				NiMatrix33 delta;
				BuildAxisAngle({axis.x, axis.y, axis.z}, lean, delta);
				ApplyRiderWorldDelta(r, n.spine, delta);
			}
		}
		NiVector3 wrist = hand->m_transformWorld.translate;
		NiVector3 target = VectorAddScaled(wrist, VectorSub(point, wrist), reach);
		float miss = 0;
		bool solved = SolveRiderArm(upperArm, forearm, hand, target, forearm->m_transformWorld.translate, hinge, nullptr, miss, &r);
		if constexpr (Drivables::BuildMode::Developer)
			if (reach >= 1.0f && !s_told) {
				s_told = true;
				Log("deck grab: %s hand to the %s edge, body sunk %.1f units, torso bent %.0f deg, arm %.1f units, hand %.1f off the edge%s",
					s_left ? "left" : "right", s_edge > 0 ? "right" : "left", tuck, lean * 57.2958f, arm, miss, solved ? "" : ", arm not solved");
			}
		return tuck;
	}

	//a pack clip's feet set onto the deck itself. the rider's frame gives against the deck's height and tilt and each clip
	//stands its feet a little differently, a foot standing on the board is moved the rest of the way along the deck's up
	static void PlantDeckFeet(BicycleRider& r, const NiVector3& forward, float tuck)
	{
		//a kickflip turns the board under feet that hold their level
		if (!r.vehicleFrameLive || !r.vehicleFrame || s_cur->deckRide.flipTime > 0) return;
		NiMatrix33 deckRotation;
		((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
			&r.vehicleFrame->m_transformWorld.rotate, &deckRotation, &r.axisCorrection);
		NiVector3 deckUp = {deckRotation.cr[0][2], deckRotation.cr[1][2], deckRotation.cr[2][2]};
		NiVector3 deckSide = {deckRotation.cr[0][0], deckRotation.cr[1][0], deckRotation.cr[2][0]};
		NiVector3 riderUp = {r.rotation.cr[0][2], r.rotation.cr[1][2], r.rotation.cr[2][2]};
		if (!NormalizeVector(deckUp) || !NormalizeVector(deckSide) || !NormalizeVector(riderUp) || VectorDot(deckUp, riderUp) < 0.7f)
			return;
		const NiVector3& deck = r.vehicleFrame->m_transformWorld.translate;
		float base = s_cfg.riderZOffset + s_cfg.deckAnimZOff;
		PlantDeckFoot(r, true, deck, deckUp, deckSide, riderUp, forward, base + DeckFootPlant::kStandAnkleL, s_cfg.riderSideOffset, tuck);
		PlantDeckFoot(r, false, deck, deckUp, deckSide, riderUp, forward, base + DeckFootPlant::kStandAnkleR, s_cfg.riderSideOffset, tuck);
		if constexpr (Drivables::BuildMode::Developer)
			if (&r == &s_player) {
				DeckFeetTrace& t = s_deckFeetTrace;
				t.frames++;
				t.seconds += *(float*)0x11F63A0;
				if (t.seconds >= 1.0f) {
					float frames = (float)t.frames;
					Log("deck feet: left moved %+.1f units a frame, most %.1f, held %.0f%% | right %+.1f, most %.1f, held %.0f%% | %u frames",
						t.moved[0] / frames, t.most[0], t.held[0] / frames * 100.0f, t.moved[1] / frames, t.most[1],
						t.held[1] / frames * 100.0f, t.frames);
					t = DeckFeetTrace();
				}
			}
	}

	bool ApplyBicyclePedalPose(BicycleRider& r, Actor* actor)
	{
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		BeginRiderBonePass(r);
		if (CycleMountPose::SeatWeight(r, actor) <= 0) return true;
		if (r.motorcycle) {
			if (ApplyMotorcyclePaddle(r, actor)) {
				if (r.dabWeight > 0.1f) DabDiag(r, "released, paddle took both feet");
				r.dabSide = 0;
				r.dabWeight = 0;
				r.kickWeight = 0;
				return true;
			}
			bool dab = ApplyMotorcycleDab(r, actor);
			bool kick = ApplyMotorcycleKick(r, actor, r.dabSide <= 0 || r.dabWeight <= 0.01f);
			return dab || kick;
		}
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		RefreshBicycleRiderNodes(r, root);
		if (!root || !r.pedalL || !r.pedalR || !ResolveBicycleLegNodes(r, root))
			return false;
		float crank = 0;
		bool cyclePedals = !r.deckStance && r.vehicleFrameLive && r.vehicleSceneRoot
			&& !SeatNodeEpoch::Stale(r.vehicleEpoch)
			&& (r.cyclePack ? CycleAnim::Crank(*r.cyclePack, actor, crank)
							: IsPlayerRider(actor) && CycleAnim::Crank(actor, crank));
		if (cyclePedals) {
			s_crankAng = crank;
			SetNodeAxisRot((UInt8*)r.vehicleSceneRoot, "Crank", 1, crank);
			if (s_cfg.stokerCrank) SetNodeAxisRot((UInt8*)r.vehicleSceneRoot, "StokerCrank", 1, crank);
		}
		BicycleLegNodes& n = r.legNodes;
		NiVector3 up = {
			r.rotation.cr[0][2],
			r.rotation.cr[1][2],
			r.rotation.cr[2][2]
		};
		if (!NormalizeVector(up)) up = { 0,0,1 };
		NiVector3 forward = {
			r.rotation.cr[0][1],
			r.rotation.cr[1][1],
			r.rotation.cr[2][1]
		};
		forward = VectorAddScaled(forward, up, -VectorDot(forward, up));
		if (!NormalizeVector(forward)) return false;
		NiVector3 side = VectorCross(up, forward);
		if (!NormalizeVector(side)) return false;
		CycleContact::Foot contactL = CycleContact::Sample(crank, true, r.dabSide < 0 ? 1 - r.dabWeight : 1);
		CycleContact::Foot contactR = CycleContact::Sample(crank, false, r.dabSide > 0 ? 1 - r.dabWeight : 1);
		NiVector3 targetL = r.pedalL->m_transformWorld.translate;
		targetL = VectorAddScaled(targetL, up, cyclePedals ? contactL.up : RiderIK::kPedalAnkleUp);
		targetL = VectorAddScaled(targetL, forward, cyclePedals ? -contactL.back : RiderIK::kPedalAnkleForward);
		NiVector3 targetR = r.pedalR->m_transformWorld.translate;
		targetR = VectorAddScaled(targetR, up, cyclePedals ? contactR.up : RiderIK::kPedalAnkleUp);
		targetR = VectorAddScaled(targetR, forward, cyclePedals ? -contactR.back : RiderIK::kPedalAnkleForward);
		bool rearIsR = false;
		if (r.deckStance) {
			//the player reads the keys, an npc rider reads its bank's actions
			bool player = IsPlayerRider(actor);
			//kick propulsion decks cycle from the model, legacy decks from the boost key
			bool kicking = s_cfg.deckPropulsion ? s_cur->deckRide.motion.kickActive
				: (s_cfg.boostOn && (player ? RideControls::Held(RideControls::Action::Boost) : s_actions.boost));
			float dt = *(float*)0x11F63A0;
			rearIsR = VectorDot(VectorSub(
				r.pedalR->m_transformWorld.translate,
				r.pedalL->m_transformWorld.translate), forward) < 0;
			if (dt > 0.001f && dt < 0.1f) {
				float k = dt * 3.0f;
				r.deckStanceWeight += (1.0f - r.deckStanceWeight) * (k > 1.0f ? 1.0f : k);
			}
			bool riderNodes = ResolveBicycleRiderNodes(r, root);
			//with the kf pack driving the body only the manual lean layers on top
			bool packAnims = DeckPackActive(r) || CyclePackActive(r);
			//a manual leans the rider back over the tail
			if (s_cur->deckRide.manualTime > 0 && riderNodes && r.nodes.spine) {
				float lean = s_cur->deckRide.manualTime / 0.25f;
				if (lean > 1.0f) lean = 1.0f;
				NiMatrix33 manualDelta;
				BuildAxisAngle(side, -0.30f * lean * DeckLeanSign(r), manualDelta);
				ApplyRiderWorldDelta(r, r.nodes.spine, manualDelta);
			}
			//skater stance, the hips twist to face across the board and the shoulders
			//open halfway back so the head still leads the travel
			if (!r.deckStanceLogged) {
				r.deckStanceLogged = true;
				Log("deck stance gates: pelvis %d rider %d spine1 %d",
					n.pelvis ? 1 : 0, riderNodes ? 1 : 0,
					r.nodes.spine1 ? 1 : 0);
			}
			if (!packAnims && r.deckStanceWeight > 0.02f && n.pelvis && riderNodes
				&& r.nodes.spine1) {
				float twist = (rearIsR ? -0.85f : 0.85f) * r.deckStanceWeight;
				NiMatrix33 delta;
				BuildAxisAngle(up, twist, delta);
				ApplyRiderWorldDelta(r, n.pelvis, delta);
				BuildAxisAngle(up, -twist * 0.35f, delta);
				ApplyRiderWorldDelta(r, r.nodes.spine1, delta);
			}
			if (!r.deckKickGateLogged) {
				r.deckKickGateLogged = true;
				Log("deck kick gate: boostOn %u", s_cfg.boostOn);
			}
			if (dt > 0.001f && dt < 0.1f) {
				if (r.deckKickPhase < 0 && kicking) {
					r.deckKickPhase = 0;
					Log("deck kick start");
				}
				else if (r.deckKickPhase >= 0) {
					r.deckKickPhase += dt / 0.85f;
					if (r.deckKickPhase >= 1.0f)
						r.deckKickPhase = kicking ? r.deckKickPhase - 1.0f : -1.0f;
				}
			}
			if (dt > 0.001f && dt < 0.1f) {
				float want = r.deckKickPhase >= 0 ? 1.0f : 0.0f;
				float rate = want > r.deckKickWeight ? 7.0f : 3.5f;
				r.deckKickWeight += (want - r.deckKickWeight) * (dt * rate > 1.0f ? 1.0f : dt * rate);
			}
			//an npc has no action key, its ollie arms from NotifyDeckJump alone
			bool actionKey = s_cfg.actionJump && player && RideControls::Held(RideControls::Action::Jump);
			if (actionKey && !r.prevActionKey) r.ollieTime = 0;
			r.prevActionKey = actionKey;
			if (r.ollieTime >= 0 && dt > 0.001f && dt < 0.1f) {
				r.ollieTime += dt;
				if (r.ollieTime > 0.55f) r.ollieTime = -1.0f;
			}
			//airborne tuck, body compresses over the board, deepest at the apex
			if (dt > 0.001f && dt < 0.1f) {
				float sockZ = (r.pedalL->m_transformWorld.translate.z
					+ r.pedalR->m_transformWorld.translate.z) * 0.5f;
				float vz = r.deckPrevSockValid ? (sockZ - r.deckPrevSockZ) / dt : 0;
				r.deckPrevSockZ = sockZ;
				r.deckPrevSockValid = true;
				float apex = 1.0f - fabsf(vz) / 315.0f;
				float want = s_airborne && apex > 0 ? 12.0f * apex : 0;
				float k = dt * 10.0f;
				r.deckAirTuck += (want - r.deckAirTuck) * (k > 1.0f ? 1.0f : k);
			}
			if (!packAnims && r.deckAirTuck > 0.2f && r.visualPivot) {
				r.visualPivot->m_transformLocal.translate.z -= r.deckAirTuck;
				UpdateSceneObject((UInt8*)r.visualPivot);
			}
			if (!packAnims && r.ollieTime >= 0) {
				//ollie pop, deep crouch snapping open with the jump, arms thrown up
				float t = r.ollieTime / 0.55f;
				float crouch = 12.0f * (1.0f - t) * (1.0f - t);
				float armUp = 0.30f * sinf(t * 3.14159f);
				if (r.visualPivot) {
					r.visualPivot->m_transformLocal.translate.z -= crouch;
					UpdateSceneObject((UInt8*)r.visualPivot);
				}
				if (ResolveBicycleRiderNodes(r, root) && r.nodes.upperArmL) {
					NiMatrix33 delta;
					BuildAxisAngle(forward, armUp, delta);
					ApplyRiderWorldDelta(r, r.nodes.upperArmL, delta);
					BuildAxisAngle(forward, -armUp, delta);
					ApplyRiderWorldDelta(r, r.nodes.upperArmR, delta);
				}
			}
			if (!packAnims && r.deckKickWeight > 0.02f) {
				//kick stance, crouch through the planted knee, stay upright, arms out for balance
				if (r.visualPivot) {
					r.visualPivot->m_transformLocal.translate.z -= 10.0f * r.deckKickWeight;
					UpdateSceneObject((UInt8*)r.visualPivot);
				}
				if (ResolveBicycleRiderNodes(r, root) && r.nodes.spine) {
					NiMatrix33 delta;
					BuildAxisAngle(side, -0.18f * r.deckKickWeight, delta);
					ApplyRiderWorldDelta(r, r.nodes.spine, delta);
					BuildAxisAngle(forward, 0.28f * r.deckKickWeight, delta);
					ApplyRiderWorldDelta(r, r.nodes.upperArmL, delta);
					BuildAxisAngle(forward, -0.28f * r.deckKickWeight, delta);
					ApplyRiderWorldDelta(r, r.nodes.upperArmR, delta);
				}
			}
			RiderIK::KickOffsets kick;
			if (!packAnims && RiderIK::KickFootOffsets(r.deckKickPhase, rearIsR, kick)) {
				NiVector3& kickTarget = rearIsR ? targetR : targetL;
				NiVector3 socket = rearIsR ? r.pedalR->m_transformWorld.translate
					: r.pedalL->m_transformWorld.translate;
				kickTarget = VectorAddScaled(socket, up, kick.up);
				kickTarget = VectorAddScaled(kickTarget, forward, kick.forward);
				kickTarget = VectorAddScaled(kickTarget, side, kick.side);
			}
		}
		//the kf pack owns legs and feet, only a foot standing on the board is set down onto the deck
		if (r.deckStance && DeckPackActive(r)) {
			PlantDeckFeet(r, forward, IsPlayerRider(actor) ? ReachDeckGrab(r, root) : 0);
			return true;
		}
		float ankleFloor;
		if (RiderIK::AnkleFloor(RiderGroundZ(), ankleFloor)) {
			targetL.z = RiderIK::ClampAnkleZ(targetL.z, ankleFloor);
			targetR.z = RiderIK::ClampAnkleZ(targetR.z, ankleFloor);
		}
		int kickSide = r.cyclePack ? CycleAnim::KickSide(*r.cyclePack)
			: IsPlayerRider(actor) ? CycleAnim::KickSide() : 0;
		//crawling through a lean the rider steadies with the inside foot on the ground,
		//that leg leaves its pedal and the other keeps the crank
		if (!r.deckStance && IsPlayerRider(actor)) {
			float dt = *(float*)0x11F63A0;
			NiVector3 sideFlat = { side.x, side.y, 0 };
			float lean = NormalizeVector(sideFlat) ? VectorDot(up, sideFlat) : 0;
			//at a crawl the frame barely leans, the fork's heading against the frame's says
			//which way the rider is turning, the grips hang off the steering node
			if (r.gripL && r.gripL->m_parent) {
				NiMatrix33 fork;
				((void(__thiscall*)(NiMatrix33*, NiMatrix33*, NiMatrix33*))kAddr_MatrixMultiply)(
					&r.gripL->m_parent->m_transformWorld.rotate, &fork, &r.axisCorrection);
				NiVector3 forkForward = { fork.cr[0][1], fork.cr[1][1], fork.cr[2][1] };
				float turn = VectorDot(forkForward, sideFlat);
				if (std::isfinite(turn)) lean += turn * kDabTurnWeight;
			}
			bool leftIsPlus = VectorDot(VectorSub(r.pedalL->m_transformWorld.translate,
				r.pedalR->m_transformWorld.translate), side) > 0;
			int leanSide = (lean > 0) == leftIsPlus ? -1 : 1;
			float speed = fabsf(s_cur->planarMotion.speed);
			bool slow = speed < (r.dabSide ? kDabExitSpeed : kDabEnterSpeed);
			bool leaning = fabsf(lean) > (r.dabSide ? kDabLeanExit : kDabLeanEnter);
			float floorZ;
			bool grounded = !s_airborne && RiderIK::AnkleFloor(RiderGroundZ(), floorZ);
			bool stopped = speed < (r.dabSide ? kDabStopExit : kDabStopEnter);
			int want = slow && leaning && grounded && !kickSide ? leanSide : 0;
			if (!want && stopped && grounded && !kickSide)
				want = r.dabSide ? r.dabSide : leanSide;
			//a dab the leg cannot reach locks it straight with the foot in the air, worse
			//than staying on the pedal, so the foot only goes down when the ground is in reach
			NiVector3 plant = NiVector3(0, 0, 0);
			if (want) {
				bool left = want < 0;
				NiAVObject* pedal = left ? r.pedalL : r.pedalR;
				NiAVObject* thigh = left ? n.thighL : n.thighR;
				NiAVObject* calf = left ? n.calfL : n.calfR;
				NiAVObject* foot = left ? n.footL : n.footR;
				float outward = left == leftIsPlus ? kDabSide : -kDabSide;
				plant = VectorAddScaled(pedal->m_transformWorld.translate, sideFlat, outward);
				plant.z = floorZ;
				float reach = VectorLength(VectorSub(calf->m_transformWorld.translate, thigh->m_transformWorld.translate))
					+ VectorLength(VectorSub(foot->m_transformWorld.translate, calf->m_transformWorld.translate));
				//the saddle is higher than the leg is long, the rider slides down toward the
				//foot by the shortfall, the pivot takes that next frame
				//measured from where the hip sits on the saddle, the slide the pivot took this frame taken back out
				NiVector3 hip = VectorSub(thigh->m_transformWorld.translate, r.dabApplied);
				float shortfall = VectorLength(VectorSub(plant, hip)) - (reach - kDabReachSlack);
				if (shortfall > kDabMaxSlide) {
					want = 0;
					if (!r.dabRefusedLogged) {
						r.dabRefusedLogged = true;
						Log("bicycle dab refused: %s foot short by %.1f, reach %.1f speed %.1f lean %.2f",
							left ? "left" : "right", shortfall, reach, speed / 70.0f, lean);
					}
				}
				else if (shortfall > 0) {
					r.dabRefusedLogged = false;
					NiVector3 toward = VectorSub(plant, hip);
					if (NormalizeVector(toward)) r.dabSlide = VectorAddScaled(NiVector3(0, 0, 0), toward, shortfall);
				}
				else {
					r.dabRefusedLogged = false;
					r.dabSlide = NiVector3(0, 0, 0);
				}
			}
			if (dt > 0.001f && dt < 0.1f) {
				if (want != r.dabSide && r.dabWeight < 0.05f) r.dabSide = want;
				float goal = want && want == r.dabSide ? 1.0f : 0;
				float rate = goal > r.dabWeight ? 6.0f : 4.0f;
				r.dabWeight += (goal - r.dabWeight) * (dt * rate > 1.0f ? 1.0f : dt * rate);
			}
			if (r.dabSide && r.dabWeight > 0.01f && grounded) {
				NiVector3& target = r.dabSide < 0 ? targetL : targetR;
				if (want != r.dabSide) {
					//fading out, the last reachable plant is where the foot lifts from
					NiAVObject* pedal = r.dabSide < 0 ? r.pedalL : r.pedalR;
					float outward = (r.dabSide < 0) == leftIsPlus ? kDabSide : -kDabSide;
					plant = VectorAddScaled(pedal->m_transformWorld.translate, sideFlat, outward);
					plant.z = floorZ;
				}
				target = VectorAddScaled(target, VectorSub(plant, target), r.dabWeight);
				if (!r.dabLogged) {
					r.dabLogged = true;
					Log("bicycle dab: %s foot down, lean %.2f speed %.1f slide %.1f", r.dabSide < 0 ? "left" : "right",
						lean, speed / 70.0f, VectorLength(r.dabSlide));
				}
			}
			else if (!r.dabSide) r.dabLogged = false;
		}
		float residualL = kickSide < 0 ? 0 : SolveBicycleRiderLeg(r, n.thighL, n.calfL, n.footL, n.toeL, targetL, forward, up, side, cyclePedals ? &contactL : nullptr);
		NiVector3 right = { -side.x, -side.y, -side.z };
		float residualR = kickSide > 0 ? 0 : SolveBicycleRiderLeg(r, n.thighR, n.calfR, n.footR, n.toeR, targetR, forward, up, right, cyclePedals ? &contactR : nullptr);
		if (r.deckStance && r.deckStanceWeight > 0.02f) {
			//the sweeping kick foot keeps its travel-aligned aim
			bool kickingFootR = r.deckKickPhase >= 0 && rearIsR;
			bool kickingFootL = r.deckKickPhase >= 0 && !rearIsR;
			float yawL, yawR;
			RiderIK::StanceFootYaw(rearIsR, r.deckStanceWeight, yawL, yawR);
			NiMatrix33 delta;
			if (!kickingFootL && n.footL) {
				BuildAxisAngle(up, yawL, delta);
				ApplyRiderWorldDelta(r, n.footL, delta);
			}
			if (!kickingFootR && n.footR) {
				BuildAxisAngle(up, yawR, delta);
				ApplyRiderWorldDelta(r, n.footR, delta);
			}
		}
		CycleMountPose::Legs(r, actor);
		if (!r.pedalPoseLogged) {
			r.pedalPoseLogged = true;
			Log("bicycle pedal pose active residual %.3f/%.3f pedals %.1f/%.1f/%.1f %.1f/%.1f/%.1f",
				residualL, residualR,
				r.pedalL->m_transformWorld.translate.x,
				r.pedalL->m_transformWorld.translate.y,
				r.pedalL->m_transformWorld.translate.z,
				r.pedalR->m_transformWorld.translate.x,
				r.pedalR->m_transformWorld.translate.y,
				r.pedalR->m_transformWorld.translate.z);
		}
		return residualL < 0.5f && residualR < 0.5f;
	}
	bool ApplyBicyclePedalPose(PlayerCharacter* pc)
	{
		return ApplyBicyclePedalPose(s_player, (Actor*)pc);
	}
	float MotorcycleDabWeight()
	{
		float dab = s_player.motorcycle && s_player.dabSide ? s_player.dabWeight * s_cfg.dabPivot : 0;
		float paddle = s_player.motorcycle ? s_player.paddleWeight * s_cfg.dabPivot : 0;
		return dab > paddle ? dab : paddle;
	}
	float MotorcycleLegOutWeight()
	{
		return s_player.motorcycle && s_player.dabSide ? s_player.dabWeight * s_player.dabLegOut : 0;
	}
	bool ApplyDriverFootrestPose(Actor* pc)
	{
		if (!DriverSocketsOwned() || CarAnim::TransitionActive(s_carAnim)) return false;
		NiNode* root = pc ? pc->GetRefNiNode() : nullptr;
		if (!root) return false;
		bool ai = IsAiBank(s_cur);
		bool weaponArm = !ai && HorseGunPose::OwnsRightArm();
		//the seated player shares the player's rider node caches and delta slots
		BicycleRider& r = ai ? s_aiDrivers[s_cur - s_aiSessions] : s_player;
		RefreshSeatedRiderVehicleNodes(nullptr);
		//most ai drivers sit in hulls with no sockets
		if (ai && !(s_driverFootrestL && s_driverFootrestR) && !(s_driverGripL && s_driverGripR)) return false;
		RefreshSeatedRiderPivot(*s_cur, pc);
		RefreshBicycleRiderNodes(r, root);
		RestoreBicycleHandGrip(r.handGrip, (Actor*)pc);
		BeginRiderBonePass(r);
		if (s_seatedRiderBaseLow == kFormID_WheelchairBaseLow) {
			//the wheelchair pose keeps one rider's push state
			if (ai || !SeatedRiderPoseReady() || !ResolveBicycleRiderNodes(r, root) || !ResolveBicycleLegNodes(r, root)) return false;
			return WheelchairRider::Apply(r, s_seatedRiderVehicleFrame, s_cur->planarMotion.speed, *(float*)0x11F63A0, weaponArm);
		}
		//bounce inertia for any contact-bounce vehicle, seated hopper included
		if (s_cfg.hopper && s_seatedRiderVehicleFrame && s_seatedRiderVisualPivot) {
			float dt = *(float*)0x11F63A0;	//frame delta seconds
			if (dt > 0.001f && dt < 0.1f) {
				float z = s_seatedRiderVehicleFrame->m_transformWorld.translate.z;
				if (s_driverBounceWarm >= 2) {
					float vz = (z - s_driverBouncePrevZ) / dt;
					float az = (vz - s_driverBouncePrevVz) / dt;
					s_driverBouncePrevVz = vz;
					s_driverBounceVel += (-170.0f * s_driverBounceOffset
						- 11.0f * s_driverBounceVel - az * 0.35f) * dt;
					s_driverBounceOffset += s_driverBounceVel * dt;
					if (s_driverBounceOffset > 12.0f) s_driverBounceOffset = 12.0f;
					else if (s_driverBounceOffset < -12.0f) s_driverBounceOffset = -12.0f;
					s_seatedRiderVisualPivot->m_transformLocal.translate.z += s_driverBounceOffset;
					UpdateSceneObject((UInt8*)s_seatedRiderVisualPivot);
					float mag = fabsf(s_driverBounceOffset);
					if (mag > s_driverBouncePeak) s_driverBouncePeak = mag;
					if (++s_driverBounceLogTimer >= 300) {
						if (!ai) Log("pogo bounce peak %.2f over last 300 frames", s_driverBouncePeak);
						s_driverBounceLogTimer = 0;
						s_driverBouncePeak = 0;
					}
				}
				else if (s_driverBounceWarm == 1)
					s_driverBouncePrevVz = (z - s_driverBouncePrevZ) / dt;
				s_driverBouncePrevZ = z;
				++s_driverBounceWarm;
			}
			if (fabsf(s_driverBounceOffset) > 0.2f
				&& ResolveBicycleRiderNodes(r, root) && r.nodes.spine) {
				NiVector3 pitchAxis = VectorSub(
					r.nodes.upperArmL->m_transformWorld.translate,
					r.nodes.upperArmR->m_transformWorld.translate);
				if (NormalizeVector(pitchAxis)) {
					NiMatrix33 pitchDelta;
					BuildAxisAngle(pitchAxis, s_driverBounceOffset * -0.016f, pitchDelta);
					ApplyRiderWorldDelta(r, r.nodes.spine, pitchDelta);
				}
			}
		}
		bool feetHeld = s_driverFootrestL && s_driverFootrestR && ResolveBicycleLegNodes(r, root);
		bool handsHeld = s_driverGripL && s_driverGripR && ResolveBicycleRiderNodes(r, root);
		if (!feetHeld && !handsHeld) return false;
		NiVector3 up = {
			s_seatedRiderRotation.cr[0][2],
			s_seatedRiderRotation.cr[1][2],
			s_seatedRiderRotation.cr[2][2]
		};
		if (!NormalizeVector(up)) up = { 0,0,1 };
		NiVector3 forward = {
			s_seatedRiderRotation.cr[0][1],
			s_seatedRiderRotation.cr[1][1],
			s_seatedRiderRotation.cr[2][1]
		};
		forward = VectorAddScaled(forward, up, -VectorDot(forward, up));
		if (!NormalizeVector(forward)) return false;
		NiVector3 side = VectorCross(up, forward);
		float residual = 0;
		NiVector3 targets[2] = {};
		NiAVObject* feet[2] = {};
		if (feetHeld) {
			BicycleLegNodes& n = r.legNodes;
			side = VectorSub(n.thighL->m_transformWorld.translate,
				n.thighR->m_transformWorld.translate);
			side = VectorAddScaled(side, up, -VectorDot(side, up));
			if (!NormalizeVector(side)) return false;
			NiAVObject* thighs[2] = {n.thighL, n.thighR};
			NiAVObject* calves[2] = {n.calfL, n.calfR};
			feet[0] = n.footL;
			feet[1] = n.footR;
			NiAVObject* toes[2] = {n.toeL, n.toeR};
			//assign each peg to the leg on its side of the body, rig names can mirror
			NiVector3 hipMid = VectorAddScaled(n.thighR->m_transformWorld.translate,
				side, VectorDot(VectorSub(n.thighL->m_transformWorld.translate, n.thighR->m_transformWorld.translate), side) * 0.5f);
			float dotL = VectorDot(VectorSub(s_driverFootrestL->m_transformWorld.translate, hipMid), side);
			float dotR = VectorDot(VectorSub(s_driverFootrestR->m_transformWorld.translate, hipMid), side);
			NiAVObject* plates[2] = {dotL >= dotR ? s_driverFootrestL : s_driverFootrestR,
				dotL >= dotR ? s_driverFootrestR : s_driverFootrestL};
			NiVector3 outs[2] = {side, {-side.x, -side.y, -side.z}};
			for (int i = 0; i < 2; ++i) {
				NiVector3 target = plates[i]->m_transformWorld.translate;
				target = VectorAddScaled(target, up, RiderIK::kPedalAnkleUp);
				target = VectorAddScaled(target, forward, RiderIK::kPedalAnkleForward);
				targets[i] = target;
				float miss;
				if (s_driverFootFullLeg) {
					miss = SolveBicycleRiderLeg(r, thighs[i], calves[i], feet[i], toes[i],
						target, forward, up, outs[i]);
				} else {
					//shin only, the seated thigh pose is authored and stays untouched
					AimBicycleRiderNode(&r, calves[i], feet[i]->m_transformWorld.translate, target);
					NiVector3 footWorld = feet[i]->m_transformWorld.translate;
					NiVector3 toeDir = VectorSub(toes[i]->m_transformWorld.translate, footWorld);
					float toeLength = VectorLength(toeDir);
					NiVector3 flat = VectorAddScaled(toeDir, up, -VectorDot(toeDir, up));
					if (NormalizeVector(flat) && toeLength > 0.1f)
						AimBicycleRiderNode(&r, feet[i], toes[i]->m_transformWorld.translate,
							VectorAddScaled(footWorld, flat, toeLength));
					miss = VectorLength(VectorSub(feet[i]->m_transformWorld.translate, target));
				}
				if (miss > residual) residual = miss;
			}
		}
		float armResidual = 0;
		if (handsHeld) {
			BicycleRiderNodes& a = r.nodes;
			NiVector3 armSide = VectorSub(a.upperArmL->m_transformWorld.translate,
				a.upperArmR->m_transformWorld.translate);
			armSide = VectorAddScaled(armSide, up, -VectorDot(armSide, up));
			if (!NormalizeVector(armSide)) armSide = side;
			float gripDotL = VectorDot(VectorSub(s_driverGripL->m_transformWorld.translate,
				a.upperArmR->m_transformWorld.translate), armSide);
			float gripDotR = VectorDot(VectorSub(s_driverGripR->m_transformWorld.translate,
				a.upperArmR->m_transformWorld.translate), armSide);
			NiAVObject* gripForL = gripDotL >= gripDotR ? s_driverGripL : s_driverGripR;
			NiAVObject* gripForR = gripDotL >= gripDotR ? s_driverGripR : s_driverGripL;
			NiVector3 right = {-armSide.x, -armSide.y, -armSide.z};
			float missL, missR = 0;
			if (s_driverGripOriented) {
				missL = SolveHeldRiderArm(r, a.upperArmL, a.forearmL, a.handL, gripForL, forward, up, armSide);
				if (!weaponArm)
					missR = SolveHeldRiderArm(r, a.upperArmR, a.forearmR, a.handR, gripForR, forward, up, right);
				ApplyBicycleHandGrip(r.handGrip, (Actor*)pc, root, missL < 0.25f, !weaponArm && missR < 0.25f);
			} else {
				missL = SolveBicycleRiderArm(r, a.upperArmL, a.forearmL, a.handL,
					gripForL->m_transformWorld.translate, forward, up, armSide);
				if (!weaponArm)
					missR = SolveBicycleRiderArm(r, a.upperArmR, a.forearmR, a.handR,
						gripForR->m_transformWorld.translate, forward, up, right);
			}
			armResidual = missL > missR ? missL : missR;
		}
		if (!s_driverFootrestPoseLogged && !feetHeld) {
			s_driverFootrestPoseLogged = true;
			Log("driver grip pose active ref %08X arms %.1f", s_vehRefID, armResidual);
		}
		if (!s_driverFootrestPoseLogged) {
			s_driverFootrestPoseLogged = true;
			Log("driver footrest pose active ref %08X residual %.1f arms %.1f full %d targets %.1f/%.1f/%.1f %.1f/%.1f/%.1f feet %.1f/%.1f/%.1f %.1f/%.1f/%.1f",
				s_vehRefID, residual, armResidual, s_driverFootFullLeg ? 1 : 0,
				targets[0].x, targets[0].y, targets[0].z,
				targets[1].x, targets[1].y, targets[1].z,
				feet[0]->m_transformWorld.translate.x,
				feet[0]->m_transformWorld.translate.y,
				feet[0]->m_transformWorld.translate.z,
				feet[1]->m_transformWorld.translate.x,
				feet[1]->m_transformWorld.translate.y,
				feet[1]->m_transformWorld.translate.z);
		}
		return true;
	}
	static NiNode* SetBicycleWeaponCulled(PlayerCharacter* pc, bool culled)
	{
		if (!pc || !pc->baseProcess || !pc->bipedAnims) return nullptr;
		NiNode* weaponNode = pc->baseProcess->GetWeaponNode(pc->bipedAnims);
		if (weaponNode) weaponNode->SetHidden(culled);
		return weaponNode;
	}
	void CullBicycleViewModel(PlayerCharacter* pc)
	{
		if (!pc) return;
		if (NiNode* node = pc->node1stPerson) node->SetHidden(true);
		if (NiNode* node = pc->GetRefNiNode()) node->SetHidden(true);
		SetBicycleWeaponCulled(pc, true);
	}
	void SetBicycleFirstPersonVisible(PlayerCharacter* pc, bool visible)
	{
		if (!pc) return;
		NiNode* node = pc->node1stPerson;
		if (!node) {
			SetBicycleWeaponCulled(pc, s_player.useBodyArms && !s_dbDrawn);
			return;
		}
		if (node != s_bicycleFirstPersonRoot) {
			s_bicycleFirstPersonRoot = node;
			s_bicycleFirstPersonRootLogged = false;
		}
		bool bodyArms = visible && s_player.useBodyArms;
		UInt32 flagsBefore = node->m_flags;
		node->SetHidden(!visible || bodyArms);
		NiAVObject* upperBody = nullptr;
		NiAVObject* leftHand = nullptr;
		NiAVObject* rightHand = nullptr;
		if (visible && !bodyArms && pc->bipedAnims1stPerson) {
			upperBody = pc->bipedAnims1stPerson->slotData[BipedAnim::kSlot_UpperBody].object;
			leftHand = pc->bipedAnims1stPerson->slotData[BipedAnim::kSlot_LeftHand].object;
			rightHand = pc->bipedAnims1stPerson->slotData[BipedAnim::kSlot_RightHand].object;
			NiAVObject* armParts[3] = { upperBody, leftHand, rightHand };
			for (NiAVObject* part : armParts)
				if (part) part->SetHidden(false);
		}
		if (bodyArms || !visible) {
			NiNode* bodyRoot = pc->GetRefNiNode();
			if (bodyRoot) bodyRoot->SetHidden(false);
			if (pc->bipedAnims)
				for (UInt32 slot = 0; slot < 20; ++slot)
					if (NiAVObject* part = pc->bipedAnims->slotData[slot].object)
						part->SetHidden(false);
		}
		NiNode* weaponNode = SetBicycleWeaponCulled(pc, s_player.useBodyArms && !s_dbDrawn);
		if (visible && !s_bicycleFirstPersonRootLogged) {
			s_bicycleFirstPersonRootLogged = true;
			Log("bicycle first-person visible root %p flags %08X -> %08X mode %s arms %p/%p/%p weapon %p hidden %d",
				node, flagsBefore, node->m_flags, bodyArms ? "body" : "1st", upperBody, leftHand, rightHand,
				weaponNode, s_player.useBodyArms && !s_dbDrawn ? 1 : 0);
		}
	}
	void SetSeatedRiderVisible(PlayerCharacter* pc)
	{
		if (!pc) return;
		if (NiNode* firstPerson = pc->node1stPerson) firstPerson->SetHidden(true);
		if (NiNode* bodyRoot = pc->GetRefNiNode()) bodyRoot->SetHidden(false);
		if (pc->bipedAnims)
			for (UInt32 slot = 0; slot < 20; ++slot)
				if (NiAVObject* part = pc->bipedAnims->slotData[slot].object)
					part->SetHidden(false);
		SetBicycleWeaponCulled(pc, !HorseGunPose::OwnsRightArm());
	}

	static bool BicycleAudioConfigured()
	{
		return !SoundDisabled(s_cfg.sndRollHard) || !SoundDisabled(s_cfg.sndRollSoft)
			|| !SoundDisabled(s_cfg.sndSkidHard) || !SoundDisabled(s_cfg.sndSkidSoft)
			|| !SoundDisabled(s_cfg.sndPedal) || !SoundDisabled(s_cfg.sndFreewheel)
			|| !SoundDisabled(s_cfg.sndBrake) || !SoundDisabled(s_cfg.sndGrind);
	}

	static const char* BicycleRoadFile(UInt8 surface)
	{
		return surface == 0 ? s_cfg.sndRollSoft : s_cfg.sndRollHard;
	}

	static void SetBicycleRoadSurface(UInt8 surface)
	{
		if (surface == s_cur->audio.roadSoundSurface) return;
		if (s_cur->audio.sndRoad.soundKey != 0xFFFFFFFF) {
			((bool(__thiscall*)(SoundHandle*))kAddr_SoundStop)(&s_cur->audio.sndRoad);
			s_cur->audio.sndRoad = SoundHandle();
		}
		s_cur->audio.roadSoundSurface = surface;
		const char* path = BicycleRoadFile(surface);
		if (!SoundDisabled(path)) StartLoopFile(&s_cur->audio.sndRoad, path, 0);
	}

	void StartBicycleLoops()
	{
		if (!BicycleAudioConfigured()) return;
		s_cur->audio.roadSoundSurface = 0xFF;
		SetBicycleRoadSurface(s_cur->wheelSurfaceRuntime.surface);
		if (!SoundDisabled(s_cfg.sndSkidHard)) StartLoopFile(&s_cur->audio.sndSkid, s_cfg.sndSkidHard, 0);
		if (!SoundDisabled(s_cfg.sndSkidSoft)) StartLoopFile(&s_cur->audio.sndDirt, s_cfg.sndSkidSoft, 0);
		if (!SoundDisabled(s_cfg.sndPedal)) StartLoopFile(&s_cur->audio.sndPedal, s_cfg.sndPedal, 0);
		if (!SoundDisabled(s_cfg.sndFreewheel)) StartLoopFile(&s_cur->audio.sndFreewheel, s_cfg.sndFreewheel, 0);
		if (!SoundDisabled(s_cfg.sndBrake)) StartLoopFile(&s_cur->audio.sndBrake, s_cfg.sndBrake, 0);
		if (!SoundDisabled(s_cfg.sndGrind)) StartLoopFile(&s_cur->audio.sndGrind, s_cfg.sndGrind, 0);
		Log("sim: bicycle loops started");
	}

	void HolsterBicycleWeapon(PlayerCharacter* pc, bool initial)
	{
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		if (!process) return;
		auto continuation = RideContinuation::Capture(pc);
		bool wantsOut = process->GetWantsWeaponOut();
		bool isOut = process->IsWeaponOut();
		if (wantsOut) pc->SetWantsWeaponOut(false);
		if (!RideContinuation::Current(continuation)) return;
		bool issueHolster = isOut && !s_bicycleWeaponHolsterIssued;
		if (issueHolster) {
			process->SetWeaponOut(pc, false);
			if (!RideContinuation::Current(continuation)) return;
			s_bicycleWeaponHolsterIssued = true;
		}
		bool wantsAfter = process->GetWantsWeaponOut();
		bool isOutAfter = process->IsWeaponOut();
		if (!isOutAfter) s_bicycleWeaponHolsterIssued = false;
		if (initial || wantsOut || issueHolster)
			Log("bicycle weapon holster (wants %d drawn %d -> %d/%d)",
				wantsOut ? 1 : 0, isOut ? 1 : 0, wantsAfter ? 1 : 0, isOutAfter ? 1 : 0);
	}
	static bool StandingDriverBody()
	{
		return s_seatedRiderBaseLow == kFormID_PogoBaseLow || s_cfg.standingRider;
	}
	bool ResolveDriverBodySeat(TESObjectREFR* veh, NiVector3& seat)
	{
		seat = {};
		if (!veh || !veh->baseForm) return false;
		UInt32 baseID = OneBody::IsHull(veh->refID)
			? OneBody::ProfileFormForHull(veh->refID) : veh->baseForm->refID;
		//a profile that authors its own seat needs no entry in the base id table below
		if (Config* profile = ProfileForForm(baseID); profile && profile->driverSeatSet) {
			seat = { profile->driverSeatFwd, profile->driverSeatSide, profile->driverSeatZ };
			return true;
		}
		//a rider-viewmodel bicycle seats its npc on the profile's rider pivot: the
		//same RotControl frame, 90 degree axis correction and offsets that place
		//the player's pelvis, so the saddle pose lands where the player sits
		if (s_cfg.bicycle && s_cfg.riderViewModel) {
			//the driver offset is applied in the frame's raw axes, the rider pivot in
			//the frame's corrected axes, so express the pivot through that correction
			NiMatrix33 correction;
			((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&correction, 1.5707963268f);
			NiVector3 pivot = { s_cfg.riderSideOffset, s_cfg.riderFwdOffset, s_cfg.riderZOffset };
			seat = {
				correction.cr[0][0] * pivot.x + correction.cr[0][1] * pivot.y + correction.cr[0][2] * pivot.z,
				correction.cr[1][0] * pivot.x + correction.cr[1][1] * pivot.y + correction.cr[1][2] * pivot.z,
				correction.cr[2][0] * pivot.x + correction.cr[2][1] * pivot.y + correction.cr[2][2] * pivot.z
			};
			return true;
		}
		switch (VehiclePresentation::BaseLow(BuiltinVehicleLow(baseID))) {
			case kFormID_RustyBicycleBaseLow:
				seat = {-26.0f, 0.0f, 28.0f};
				return true;
			case kFormID_MotorcycleBaseLow:
				seat = {-22.0f, 0.5f, 28.0f};
				return true;
			case kFormID_ApocalypticBuggyBaseLow:
				seat = {0.0f, 0.0f, 22.0f};
				return true;
			case kFormID_HotrodBaseLow:
				seat = {-16.0f, 31.8f, 28.0f};
				return true;
			case kFormID_OldRustyCarBaseLow:
				seat = {-10.0f, 29.0f, 20.0f};
				return true;
			case kFormID_Buggy736BaseLow:
				seat = {-16.0f, 29.4f, 24.0f};
				return true;
			case kFormID_CorvegaBaseLow:
				seat = {-5.0f, 38.0f, 0.0f};
				return true;
			case kFormID_TruckFlatbedBaseLow:
			case kFormID_TruckArmyBaseLow:
			case kFormID_TruckFireBaseLow:
				seat = {105.0f, 55.0f, 115.0f};
				return true;
			case kFormID_WheelchairBaseLow:
				seat = {WheelchairPose::kSeat.x, WheelchairPose::kSeat.y, WheelchairPose::kSeat.z};
				return true;
			case kFormID_HighwaymanBaseLow:
				seat = {0.0f, 38.0f, 10.0f};
				return true;
			case kFormID_PatrolCarBaseLow:
				seat = {-15.5f, 32.0f, 20.0f};
				return true;
			case kFormID_GolfCartBaseLow:
				seat = {-63.0f, 19.0f, 7.0f};
				return true;
			case kFormID_DeathCarBaseLow:
				seat = {-20.0f, 29.0f, 65.0f};
				return true;
			case kFormID_HopperBaseLow:
				//the chair clip's root stands 36.85 over the seat, the hips rest on the ball's crown behind its neck and handle
				seat = {-13.0f, 0.0f, 23.0f};
				return true;
			case kFormID_PogoBaseLow:
				seat = {-12.0f, 0.0f, 31.0f};
				return true;
			case kFormID_HoverBikeBaseLow:
				seat = {-4.0f, 0.0f, 12.0f};
				return true;
			default:
				return false;
		}
	}
	void HolsterCarDriverWeapon(Actor* pc)
	{
		if (!pc || pc != (Actor*)PlayerCharacter::GetSingleton()) return;
		BaseProcess* process = pc->baseProcess;
		if (!process) return;
		auto continuation = RideContinuation::Capture(pc);
		if (process->GetWantsWeaponOut()) process->SetWantsWeaponOut(false);
		if (!RideContinuation::Current(continuation)) return;
		switch (process->GetCurrentAction()) {
		case kAnimAction_Equip_Weapon:
		case kAnimAction_Unequip_Weapon:
		case kAnimAction_Reload:
		case kAnimAction_ReloadLoopStart:
		case kAnimAction_ReloadLoopEnd:
		case kAnimAction_ReloadLoop:
			//the process setter alone misses the actor's paired animation cleanup
			QueueAnimAction(pc, kAnimAction_None, nullptr);
			if (!RideContinuation::Current(continuation)) return;
			break;
		default:
			break;
		}
		if (process->IsWeaponOut()) process->SetWeaponOut(pc, false);
	}
	static void HolsterSeatedRiderWeapon(Actor* pc, bool initial)
	{
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		if (!process) return;
		bool wantsOut = process->GetWantsWeaponOut();
		bool isOut = process->IsWeaponOut();
		if (IsPlayerRider(pc) && (s_cfg.transitionPack[0]
			|| (!s_cfg.qualifiedForms && CarTransitionProfile::Supported(s_seatedRiderBaseLow))))
			HolsterCarDriverWeapon(pc);
		else if (wantsOut) pc->SetWantsWeaponOut(false);
		if (initial)
			Log("driver body weapon holster (wants %d drawn %d)", wantsOut ? 1 : 0, isOut ? 1 : 0);
	}
	static bool SupportsCarInteractionPack(UInt32 fullBase)
	{
		return CarAnim::HasProfilePack(fullBase, s_cfg);
	}
	//the golf cart's fitted driver clip sits a half turn round, the chair clip an npc driver plays a quarter
	static void SetSeatedRiderAxis()
	{
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
			&s_seatedRiderAxisCorrection,
			(s_seatedRiderBaseLow == kFormID_GolfCartBaseLow && s_cfg.driverIdleLow
				&& (s_seatedRiderIdleFormID & 0x00FFFFFF) == s_cfg.driverIdleLow)
					|| ((s_seatedRiderBaseLow == kFormID_TruckFlatbedBaseLow || s_seatedRiderBaseLow == kFormID_TruckArmyBaseLow
							|| s_seatedRiderBaseLow == kFormID_TruckFireBaseLow)
						&& s_cfg.driverIdleLow)
					|| s_cfg.boat || s_cfg.fixedWing
				? 3.1415926536f
				: 1.5707963268f);
	}
	void SetSeatedRiderIdleForm(Actor* actor, UInt32 formID)
	{
		if (!formID) return;
		auto continuation = RideContinuation::Capture(actor);
		TESForm* form = LookupForm(formID);
		if (form && form->typeID == kFormType_TESIdleForm) {
			if (formID != kFormID_ChairDynamicIdle && CarAnim::Active(s_carAnim))
				CarAnim::End(s_carAnim, actor);
			if (!RideContinuation::Current(continuation)) return;
			//the bootstrap chair request must not outlive the configured driver pose
			if (formID != kFormID_ChairDynamicIdle
				&& s_seatedRiderIdleFormID == kFormID_ChairDynamicIdle
				&& actor && actor->baseProcess)
				s_cur->driverIdle.Stop(actor->baseProcess->GetAnimData());
			if (!RideContinuation::Current(continuation)) return;
			s_seatedRiderIdleFormID = formID;
			SetSeatedRiderAxis();
		}
		else Log("driver body idle %08X invalid, keeping default", formID);
	}
	void NotifySeatedRiderGear() { CarAnim::NotifyGear(s_carAnim); }
	void NotifySeatedRiderRadio() { CarAnim::NotifyRadio(s_carAnim); }
	void NotifySeatedRiderHorn() { CarAnim::NotifyHorn(s_carAnim); }
	//the player's cycle machine is CycleAnim's own, an npc rider's is its bank's
	float BeginSeatedRiderDismount(Actor* rider, float rate)
	{
		if (IsPlayerRider(rider) && CycleAnim::Active())
			return CycleAnim::BeginDismount((PlayerCharacter*)rider, s_dynamics.forward);
		if (!IsPlayerRider(rider) && CycleAnim::Active(s_cycleAnim))
			return CycleAnim::BeginDismount(s_cycleAnim, rider, s_dynamics.forward, rate);
		if (s_carAnim.active && CarAnim::TransitionAvailable(s_carAnim)) {
			auto continuation = RideContinuation::Capture(rider);
			HolsterCarDriverWeapon(rider);
			if (!RideContinuation::Current(continuation)) return 0;
		}
		return CarAnim::BeginDismount(s_carAnim, rider, rate);
	}
	float SeatedRiderTransitionSeconds()
	{
		if (s_cur == &s_playerSession && CycleAnim::Active()) return CycleAnim::TransitionSeconds();
		return s_cur->transition.enteringCar ? CarAnim::TransitionSeconds(s_carAnim) : 0;
	}
	bool SeatedRiderTransitionActive()
	{
		return CarAnim::TransitionActive(s_carAnim)
			|| (s_cur == &s_playerSession ? CycleAnim::TransitionActive() : CycleAnim::TransitionActive(s_cycleAnim));
	}
	bool SeatedRiderPoseReady()
	{
		return CarAnim::Ready(s_carAnim) || s_seatedRiderIdleActive
			|| StandingDriverBody()
			|| (SupportsRiderGunPose(s_cfg) && s_seatedRiderIdleEverActive);
	}
	bool SeatedRiderVisualReady()
	{
		return s_seatedRiderVisualActive;
	}

	static float s_steerIdleDwell = 0;
	static int s_steerIdleSide = 0;
	static UInt32 s_seatedRiderVehicleRefID = 0;
	int SteerIdleSide(UInt32 vehicleRefID)
	{
		return s_seatedRiderActive && vehicleRefID == s_seatedRiderVehicleRefID ? s_steerIdleSide : 0;
	}
	void StartSeatedRider(Actor* pc, TESObjectREFR* veh, bool animateMount)
	{
		SeatNodeEpoch::Begin();
		if (IsPlayerRider(pc)) {
			ClearDriverExitBlend(pc);
			ResetHopperSeatPose();
			CaptureSeatedRiderRest(pc);
		}
		if (pc && pc != (Actor*)PlayerCharacter::GetSingleton()) {
			s_cur->rootMotionDriverRefID = pc->refID;
			AddAiRootMotionDriver(pc->refID);
		}
		s_seatedRiderActive = ResolveDriverBodySeat(veh, s_seatedRiderSeatLocal);
		if (s_cfg.livingMount) {
			s_seatedRiderSeatLocal = {};
			s_seatedRiderActive = true;
		}
		if (!s_seatedRiderActive) return;
		UInt32 baseID = OneBody::IsHull(veh->refID)
			? OneBody::ProfileFormForHull(veh->refID) : veh->baseForm->refID;
		s_seatedRiderBaseLow = BuiltinVehicleLow(baseID);
		s_cur->driverIdle = {};
		s_seatedRiderIdleFormID = 0;
		s_seatedRiderIdleRequests = 0;
		s_seatedRiderIdleRetry = 0;
		s_seatedRiderIdleActive = false;
		s_seatedRiderIdleEverActive = false;
		s_steerIdleSide = 0;
		s_steerIdleDwell = 0;
		s_seatedRiderVehicleRefID = veh->refID;
		s_seatedRiderWorld = {};
		s_seatedRiderRotation = { 1,0,0, 0,1,0, 0,0,1 };
		SetSeatedRiderAxis();
		s_seatedRiderWorldValid = false;
		s_seatedRiderVehicleSceneRoot = nullptr;
		s_seatedRiderVehicleFrame = nullptr;
		s_seatedRiderVehicleFrameMissingLogged = false;
		s_seatedRiderSceneRoot = nullptr;
		s_seatedRiderVisualPivot = nullptr;
		s_seatedRiderVisualActive = false;
		s_seatedRiderVisualMissingLogged = false;
		s_seatedRiderRootRefValid = false;
		s_seatedRiderWeaponStateSaved = false;
		if (pc && pc->baseProcess) {
			s_seatedRiderSavedWantsWeaponOut = pc->baseProcess->GetWantsWeaponOut();
			s_seatedRiderSavedWeaponOut = pc->baseProcess->IsWeaponOut();
			s_seatedRiderWeaponStateSaved = true;
		}
		HolsterSeatedRiderWeapon(pc, true);
		if (s_cfg.livingMount) {
			//the saddle clips seat the rider, the body only holds the weapon away
			Log("driver body active base %06X in the saddle", s_seatedRiderBaseLow);
			return;
		}
		if (s_cfg.bicycle && s_cfg.riderViewModel) {
			Log("driver body active base %06X with procedural rider", s_seatedRiderBaseLow);
			return;
		}
		if (StandingDriverBody()) {
			Log("driver body active base %06X standing %.1f/%.1f/%.1f", s_seatedRiderBaseLow,
				s_seatedRiderSeatLocal.x, s_seatedRiderSeatLocal.y, s_seatedRiderSeatLocal.z);
			return;
		}
		TESForm* form = LookupForm(kFormID_ChairDynamicIdle);
		if (!form || form->typeID != kFormType_TESIdleForm) {
			Log("driver body chair idle missing");
			return;
		}
		s_seatedRiderIdleFormID = form->refID;
		bool packStarted = false;
		if (SupportsCarInteractionPack(baseID) && !s_cfg.driverIdleLow) {
			auto continuation = RideContinuation::Capture(pc);
			packStarted = CarAnim::BeginProfile(s_carAnim, pc, (TESIdleForm*)form,
				baseID, s_cfg, animateMount && s_cur->transition.enteringCar);
			if (!RideContinuation::Current(continuation)) return;
		}
		if (packStarted) {
			Log("driver body car interaction pack active base %06X seat %.1f/%.1f/%.1f",
				s_seatedRiderBaseLow, s_seatedRiderSeatLocal.x,
				s_seatedRiderSeatLocal.y, s_seatedRiderSeatLocal.z);
			return;
		}
		//an exposed ride seats its rider armed or not, the packs never waited either.
		//a rider in combat redraws every frame and would stand over the seat forever
		if (pc && pc->baseProcess && !HasExposedRider(s_cfg)
			&& (pc->baseProcess->GetWantsWeaponOut() || pc->baseProcess->IsWeaponOut())) {
			Log("driver body waiting for weapon holster");
			return;
		}
		AnimData* animData = pc && pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		if (!animData) {
			Log("driver body anim data missing");
			return;
		}
		if (!s_cur->driverIdle.Ready(animData, pc)) return;
		s_seatedRiderIdleRequests = 1;
		s_seatedRiderIdleRetry = 0.25f;
		s_cur->driverIdle.Submit(animData, (TESIdleForm*)form);
	}
	//the profile's left and right idles replace the centre idle by steer direction with
	//hysteresis and a dwell, the engine's own idle blend carries the arms between the poses
	struct SteerPoses {
		UInt32 centre, left, right;
	};
	static bool ProfileSteerPoses(SteerPoses& poses)
	{
		bool driver = s_cfg.driverIdleLow != 0;
		UInt32 centre = driver ? s_cfg.driverIdleLow : s_cfg.bodyIdleLow;
		UInt32 left = driver ? s_cfg.driverIdleLeftLow : s_cfg.bodyIdleLeftLow;
		UInt32 right = driver ? s_cfg.driverIdleRightLow : s_cfg.bodyIdleRightLow;
		if (!centre || !left || !right) return false;
		TESForm* form = LookupForm(s_seatedRiderVehicleRefID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return false;
		TESObjectREFR* veh = (TESObjectREFR*)form;
		poses = {SiblingFormID(veh, centre), SiblingFormID(veh, left), SiblingFormID(veh, right)};
		return true;
	}
	//one steer pose still playing while the next is asked for keeps the rider seated
	static bool IsSteerPose(UInt32 formID)
	{
		SteerPoses poses;
		return formID && ProfileSteerPoses(poses)
			&& (formID == poses.centre || formID == poses.left || formID == poses.right);
	}
	static void SelectSteerIdle(Actor* pc, float dt)
	{
		SteerPoses poses;
		if (!ProfileSteerPoses(poses)) return;
		constexpr float kEnter = 0.35f, kExit = 0.15f, kMinSpeed = 1.0f, kDwell = 0.4f;
		float steer = s_actions.steer;
		bool moving = fabsf(s_dynamics.forward) > kMinSpeed;
		int side = s_steerIdleSide;
		if (!moving || fabsf(steer) < kExit) side = 0;
		else if (steer > kEnter) side = 1;
		else if (steer < -kEnter) side = -1;
		s_steerIdleDwell -= dt;
		if (side == s_steerIdleSide || s_steerIdleDwell > 0) return;
		s_steerIdleSide = side;
		s_steerIdleDwell = kDwell;
		//positive steer turns right
		UInt32 pose = side > 0 ? poses.right : side < 0 ? poses.left
														: poses.centre;
		auto continuation = RideContinuation::Capture(pc);
		SetSeatedRiderIdleForm(pc, pose);
		if (!RideContinuation::Current(continuation)) return;
		s_seatedRiderIdleRequests = 0;
		s_seatedRiderIdleRetry = 0;
	}
	void RestoreDriverSway()
	{
		for (unsigned i = 0; i <= kMaxAiSessions; i++) {
			auto bank = i ? &s_aiSessions[i - 1] : &s_playerSession;
			if (!bank->driverSway.applied) continue;
			BankScope scope(bank);
			Actor* actor = CurrentDriverActor();
			OccupantSway::Restore(bank->driverSway, actor ? actor->GetRefNiNode() : nullptr);
		}
	}

	static SeatArmedPose::Layer s_driverSeatPart, s_driverArmsPart;

	static SeatArmedPose::Change KeepDriverPart(Actor* pc, SeatArmedPose::Layer& layer, SeatArmedPose::Part part, bool want,
		NiControllerSequence* seed, NiControllerSequence* follow)
	{
		using namespace SeatArmedPose;
		const char* clip = nullptr;
		Change change = SeatArmedPose::Update(layer, pc, s_seatedRiderIdleFormID, part, want, kEaseIn, kEaseOut, seed, follow,
			clip);
		if (change == Change::Laid || change == Change::Lifted)
			Log("driver body %s part %s %s over seat clip %08X", Name(part), change == Change::Laid ? "laid" : "lifted",
				clip ? clip : "", s_seatedRiderIdleFormID);
		else if (change == Change::NoPair)
			Log("driver body seat clip %08X has no %s part (%s)", s_seatedRiderIdleFormID, Name(part),
				clip ? clip : "no kf path");
		return change;
	}

	//the engine's sighted aim and attack clips outrank a vanilla seat clip on the trunk and both arms, the seat's own
	//parts hold every bone the gun pose leaves alone while a gun is out
	static void KeepDriverSeatParts(Actor* pc, AnimData* animData)
	{
		using namespace SeatArmedPose;
		bool want = IsPlayerRider(pc) && s_seatedRiderIdleEverActive && !CarAnim::Active(s_carAnim)
			&& HorseGunPose::RightArmRider();
		if (!want && !s_driverSeatPart.laid && !s_driverArmsPart.laid) return;
		AnimIdle* idle = animData->idleAnim;
		BSAnimGroupSequence* seatClip = idle && idle->idleForm && idle->idleForm->refID == s_seatedRiderIdleFormID
			? idle->agSequence
			: nullptr;
		NiControllerSequence* idleClock = seatClip && seatClip->state == NiControllerSequence::kState_Animating
			? seatClip
			: nullptr;
		KeepDriverPart(pc, s_driverSeatPart, Part::Seat, want, idleClock, nullptr);
		NiControllerSequence* clock = Playing(s_driverSeatPart, pc);
		if (!clock) clock = idleClock;
		KeepDriverPart(pc, s_driverArmsPart, Part::Arms, want, clock, clock);
	}

	static void DropDriverSeatParts(Actor* pc)
	{
		SeatArmedPose::Drop(s_driverArmsPart, pc, SeatArmedPose::kReleaseEase);
		SeatArmedPose::Drop(s_driverSeatPart, pc, SeatArmedPose::kReleaseEase);
	}

	void MaintainSeatedRider(Actor* pc, float dt)
	{
		if (!s_seatedRiderActive || !pc) return;
		auto continuation = RideContinuation::Capture(pc);
		bool sway = OccupantSway::Eligible(s_cfg) && !s_mountPhase && !s_airborne && !s_rollover && !s_dbDrawn;
		OccupantMotion::Update(s_cur->driverSway.motion, dt,
			sway ? s_dynamics.contactAccelerationLong : 0, sway ? s_dynamics.contactAccelerationLat : 0, true);
		if (!s_dbDrawn) {
			HolsterSeatedRiderWeapon(pc, false);
			if (!RideContinuation::Current(continuation)) return;
		}
		if (!s_seatedRiderIdleFormID || !pc->baseProcess) return;
		AnimData* animData = pc->baseProcess->GetAnimData();
		if (!animData) return;
		continuation = RideContinuation::Capture(pc, animData);
		KeepDriverSeatParts(pc, animData);
		if (!RideContinuation::Current(continuation)) return;
		if (IsPlayerRider(pc)) {
			SelectSteerIdle(pc, dt);
			if (!RideContinuation::Current(continuation)) return;
		}
		if (!CarAnim::TransitionActive(s_carAnim) && !s_dbDrawn && !HasExposedRider(s_cfg)
			&& (pc->baseProcess->GetWantsWeaponOut() || pc->baseProcess->IsWeaponOut())) {
			if (CarAnim::Active(s_carAnim))
				CarAnim::Suspend(s_carAnim, pc);
			else s_cur->driverIdle.Stop(animData);
			if (!RideContinuation::Current(continuation)) return;
			s_seatedRiderIdleActive = false;
			s_seatedRiderIdleRetry = 0;
			return;
		}
		if (CarAnim::Active(s_carAnim)) {
			CarAnim::Signals sig;
			sig.speedMS = s_dynamics.forward;
			sig.steer = s_actions.steer;
			sig.brake = s_actions.brake > s_actions.handbrake
				? s_actions.brake : s_actions.handbrake;
			sig.reverse = s_actions.reverse > 0.1f;
			sig.reverseGear = s_dynamics.direction < 0;
			sig.igniting = s_engStartTimer > 0;
			CarAnim::Update(s_carAnim, pc, sig, dt);
			if (!RideContinuation::Current(continuation)) return;
			s_seatedRiderIdleActive = CarAnim::Ready(s_carAnim);
			if (s_seatedRiderIdleActive) s_seatedRiderIdleEverActive = true;
			return;
		}
		auto& request = s_cur->driverIdle;
		if (request.Bind(animData)) {
			s_seatedRiderIdleActive = s_seatedRiderIdleEverActive = false;
			s_seatedRiderIdleRequests = 0;
			s_seatedRiderIdleRetry = 0;
		}
		if (!request.Observe(animData, dt)) return;
		if (IdleQueue::Playing(animData, s_seatedRiderIdleFormID)) {
			s_seatedRiderIdleRetry = 0;
			if (!s_seatedRiderIdleActive) {
				s_seatedRiderIdleActive = true;
				s_seatedRiderIdleEverActive = true;
				Log("driver body chair idle active after %u request(s)", s_seatedRiderIdleRequests);
			}
			return;
		}
		if (s_seatedRiderIdleActive && animData->idleAnim && animData->idleAnim->idleForm
			&& IsSteerPose(animData->idleAnim->idleForm->refID)) {
			s_seatedRiderIdleRetry -= dt;
			if (s_seatedRiderIdleRetry > 0) return;
			TESForm* next = LookupForm(s_seatedRiderIdleFormID);
			if (!next || next->typeID != kFormType_TESIdleForm || !animData->nSceneRoot) return;
			if (!request.Ready(animData, pc) || s_seatedRiderIdleRequests >= 4) return;
			s_seatedRiderIdleRetry = 0.25f;
			++s_seatedRiderIdleRequests;
			request.Submit(animData, (TESIdleForm*)next);
			return;
		}
		bool interrupted = s_seatedRiderIdleActive;
		s_seatedRiderIdleActive = false;
		if (interrupted) {
			s_seatedRiderIdleRetry = 0.75f;
			Log("driver body chair idle interrupted, waiting");
		}
		//the request budget only guards a pose that never takes, a seat that has
		//played and got knocked off by a flinch or a clip end is asked for again
		if (!s_seatedRiderIdleEverActive && s_seatedRiderIdleRequests >= 4) return;
		s_seatedRiderIdleRetry -= dt;
		if ((UsesDefaultHopperSeat(pc) && HopperSeatBusy(pc))
			|| s_seatedRiderIdleRetry > 0) return;
		//a freshly spawned driver reaches here before its skeleton streams in, and
		//PlayIdle on a rootless actor is an engine crash. wait without spending a
		//request, the idle starts when the 3d lands
		if (!animData->nSceneRoot) {
			s_seatedRiderIdleRetry = 0.5f;
			return;
		}
		TESForm* form = LookupForm(s_seatedRiderIdleFormID);
		if (!form || form->typeID != kFormType_TESIdleForm) return;
		if (!request.Ready(animData, pc)) return;
		++s_seatedRiderIdleRequests;
		s_seatedRiderIdleRetry = s_seatedRiderIdleEverActive ? 0.75f : 0.25f;
		request.Submit(animData, (TESIdleForm*)form);
	}
	//animated is the actor the stop may dispatch animation on, none for a dying body
	static void EndSeatedRider(Actor* pc, Actor* animated, bool restoreWeapon)
	{
		if (s_cur == &s_playerSession) {
			s_driverSeatScale.Release();
			RiderFirstPerson::Reset();
		}
		SeatNodeEpoch::Begin();
		s_cur->transition.enteringCar = false;
		if (!pc && s_cur == &s_playerSession) ClearDriverExitBlend(nullptr);
		if (!pc || pc != (Actor*)PlayerCharacter::GetSingleton()) {
			RemoveAiRootMotionDriver(s_cur->rootMotionDriverRefID);
			s_cur->rootMotionDriverRefID = 0;
		}
		//knvse's 0x4994f6 stop event can replace the ride before cleanup returns.
		auto continuation = RideContinuation::Capture(animated);
		CarAnim::End(s_carAnim, animated);
		if (!RideContinuation::Current(continuation)) return;
		if (s_cur == &s_playerSession) DropDriverSeatParts(pc);
		ResetSeatedRiderVisual(pc);
		if (s_seatedRiderIdleFormID && animated && animated->baseProcess) {
			AnimData* animData = animated->baseProcess->GetAnimData();
			if (animData) {
				Log("driver body stop ref %08X expected %08X active %08X state %u queued %08X state %u",
					pc->refID, s_seatedRiderIdleFormID,
					animData->idleAnim && animData->idleAnim->idleForm ? animData->idleAnim->idleForm->refID : 0,
					animData->idleAnim && animData->idleAnim->agSequence ? animData->idleAnim->agSequence->state : 0,
					animData->queuedIdleAnim && animData->queuedIdleAnim->idleForm ? animData->queuedIdleAnim->idleForm->refID : 0,
					animData->queuedIdleAnim && animData->queuedIdleAnim->agSequence ? animData->queuedIdleAnim->agSequence->state : 0);
				continuation = RideContinuation::Capture(pc, animData);
				s_cur->driverIdle.Stop(animData);
				if (!RideContinuation::Current(continuation)) return;
				Log("driver body stopped, owned idle remaining %u",
					IdleCleanup::Owns(animData, s_seatedRiderIdleFormID) ? 1u : 0u);
			}
		}
		if (pc == (Actor*)PlayerCharacter::GetSingleton())
			SetBicycleWeaponCulled((PlayerCharacter*)pc, false);
		if (restoreWeapon && s_seatedRiderWeaponStateSaved && animated && animated->baseProcess
			&& (s_seatedRiderSavedWantsWeaponOut || s_seatedRiderSavedWeaponOut))
			animated->SetWantsWeaponOut(true);
		s_seatedRiderActive = false;
		s_cur->driverIdle = {};
		s_seatedRiderIdleFormID = 0;
		s_seatedRiderIdleRequests = 0;
		s_seatedRiderIdleRetry = 0;
		s_seatedRiderIdleActive = false;
		s_seatedRiderIdleEverActive = false;
		s_seatedRiderBaseLow = 0;
		s_seatedRiderSeatLocal = {};
		s_seatedRiderWorldValid = false;
		s_seatedRiderVehicleSceneRoot = nullptr;
		s_seatedRiderVehicleFrame = nullptr;
		s_seatedRiderVehicleFrameMissingLogged = false;
		s_seatedRiderWeaponStateSaved = false;
		s_seatedRiderSavedWantsWeaponOut = false;
		s_seatedRiderSavedWeaponOut = false;
	}

	void StopSeatedRider(Actor* pc, bool restoreWeapon)
	{
		EndSeatedRider(pc, pc, restoreWeapon);
	}

	void StopSeatedRiderBody(Actor* body)
	{
		EndSeatedRider(body, nullptr, false);
	}

	void StartBicycleRider(BicycleRider& r, Actor* actor, TESObjectREFR* veh)
	{
		if (IsPlayerRider(actor)) {
			ClearDriverExitBlend(actor);
			CaptureSeatedRiderRest(actor);
		}
		r.life = BicycleLife::State();
		r.breathLogged = false;
		if (&r == &s_player) StopLoopHandle(s_bicycleBreath);
		SeatNodeEpoch::Begin();
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		RestoreBicycleHandGrip(r.handGrip, actor);
		r.handGrip.root = nullptr;
		r.handGrip.resolved = false;
		RestoreMotorcycleGrip(r,actor);
		ReleaseRiderBones(r);
		const Config* profile = ProfileForVehicle(veh);
		r.motorcycle = profile && profile->motorcycle && !profile->hoverBike;
		if (!actor) return;
		bool player = IsPlayerRider(actor);
		PlayerCharacter* pc = player ? (PlayerCharacter*)actor : nullptr;
		r.handlebarIdle = {};
		r.bodyIdle = {};
		r.idleFormID = 0;
		r.bodyIdleFormID = 0;
		r.idleRequests = 0;
		r.idleRetry = 0;
		r.idleActive = false;
		r.idleEverActive = false;
		//the handlebar idle is a first-person clip, an npc never plays it
		r.idleSuspended = !pc || pc->IsThirdPerson();
		r.idleBlocked = false;
		r.bodyIdleRequests = 0;
		r.bodyIdleRetry = 0;
		r.bodyIdleActive = false;
		r.bodyIdleEverActive = false;
		r.useBodyArms = true;
		r.worldValid = false;
		r.rotation = { 1,0,0, 0,1,0, 0,0,1 };
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
			&r.axisCorrection, 1.5707963268f);
		r.vehicleRefID = veh ? veh->refID : 0;
		r.vehicleSceneRoot = nullptr;
		r.vehicleFrame = nullptr;
		r.gripL = nullptr;
		r.gripR = nullptr;
		r.pedalL = nullptr;
		r.pedalR = nullptr;
		r.legNodesResolved = false;
		r.pedalPoseLogged = false;
		r.gripNodesResolved = false;
		r.gripPoseLogged = false;
		r.shoulderProbePass = 0;
		r.vehicleFrameLive = false;
		r.vehicleFrameMissingLogged = false;
		r.sceneRoot = nullptr;
		r.visualPivot = nullptr;
		r.nodes = {};
		r.nodesResolved = false;
		r.visualActive = false;
		r.visualMissingLogged = false;
		r.pitch = 0;
		r.roll = 0;
		if (player) {
			SceneQueries::ResetRejectCount();
			s_bicycleCameraLogFrames = 0;
			s_bicycleCameraPrepareCount = 0;
			s_bicycleCameraConsumedPrepareCount = 0;
			s_bicycleCameraPOV = -1;
			s_bicycleFirstPersonRoot = nullptr;
			s_bicycleFirstPersonRootLogged = false;
		}
		TESForm* form = LookupForm(SiblingFormID(veh, s_cfg.riderIdleLow));
		if (!form || form->typeID != kFormType_TESIdleForm) {
			Log("bicycle rider idle missing");
			return;
		}
		TESForm* bodyForm = LookupForm(SiblingFormID(veh, s_cfg.bodyIdleLow));
		if (!bodyForm || bodyForm->typeID != kFormType_TESIdleForm) {
			Log("bicycle body idle missing");
			return;
		}
		r.idleFormID = form->refID;
		//the pack machine owns the body channel when it comes up, the single esp
		//idle stays behind it as the fallback. an npc's pack is begun by its owner
		//before this call and answers through the rider's pack pointers
		bool packIdles;
		if (player) {
			packIdles = s_cfg.deckPropulsion && s_cfg.deckAnimPack
				&& DeckAnim::Begin(pc, (TESIdleForm*)bodyForm);
			if (!packIdles && !s_cfg.deckPropulsion && s_cfg.bicycleAnimPack)
				packIdles = CycleAnim::Begin(pc, (TESIdleForm*)bodyForm,
					s_cur->transition.phase == 1 && s_cur->transition.enteringCar, RideTransition::FromRight());
		}
		else packIdles = (r.deckPack && DeckAnim::Active(*r.deckPack))
			|| (r.cyclePack && CycleAnim::Active(*r.cyclePack));
		if (player) CycleMountEntry::Begin(actor);

		r.bodyIdleFormID = packIdles ? 0 : bodyForm->refID;
		AnimData* animData = pc ? pc->animData1stPerson : nullptr;
		if (!packIdles && actor->baseProcess) {
			AnimData* bodyAnimData = actor->baseProcess->GetAnimData();
			//PlayIdle on a rootless actor is an engine crash, MaintainBicycleBodyIdle
			//requests once the 3d lands
			if (bodyAnimData != animData && r.bodyIdle.Ready(bodyAnimData, actor)) {
				r.bodyIdleRequests = 1;
				r.bodyIdleRetry = 0.25f;
				if (!r.bodyIdle.Submit(bodyAnimData, (TESIdleForm*)bodyForm)) return;
				if (pc) animData = pc->animData1stPerson;
			}
		}
		if (!player) return;
		if (!animData) {
			Log("bicycle first-person anim data missing");
			return;
		}
		if (r.idleSuspended) {
			Log("bicycle handlebar idle deferred in 3rd person");
			return;
		}
		if (!r.handlebarIdle.Ready(animData, pc)) return;
		r.idleRequests = 1;
		r.idleRetry = 0.25f;
		r.handlebarIdle.Submit(animData, (TESIdleForm*)form, true);
	}
	void StartBicycleRider(PlayerCharacter* pc, TESObjectREFR* veh)
	{
		//the pack modules keep their player machines private, null answers
		//through the player wrappers
		s_player.cyclePack = nullptr;
		s_player.deckPack = nullptr;
		StartBicycleRider(s_player, (Actor*)pc, veh);
	}

	void MaintainBicycleBodyIdle(BicycleRider& r, Actor* actor, float dt)
	{
		if (!r.bodyIdleFormID || !actor || !actor->baseProcess) return;
		AnimData* animData = actor->baseProcess->GetAnimData();
		AnimData* firstPerson = IsPlayerRider(actor)
			? ((PlayerCharacter*)actor)->animData1stPerson : nullptr;
		if (!animData || animData == firstPerson) return;
		if (r.bodyIdle.Bind(animData)) {
			r.bodyIdleActive = r.bodyIdleEverActive = false;
			r.bodyIdleRequests = 0;
			r.bodyIdleRetry = 0;
		}
		if (!r.bodyIdle.Observe(animData, dt, false)) return;
		if (IdleQueue::Playing(animData, r.bodyIdleFormID)) {
			r.bodyIdleRetry = 0;
			if (!r.bodyIdleActive) {
				r.bodyIdleActive = true;
				r.bodyIdleEverActive = true;
				Log("bicycle body rider idle active after %u request(s)", r.bodyIdleRequests);
			}
			return;
		}
		r.bodyIdleActive = false;
		if (!r.bodyIdleEverActive && r.bodyIdleRequests >= 4) return;
		r.bodyIdleRetry -= dt;
		if (r.bodyIdleRetry > 0) return;
		//a freshly spawned rider reaches here before its skeleton streams in, wait
		//without spending a request
		if (!animData->nSceneRoot) {
			r.bodyIdleRetry = 0.5f;
			return;
		}
		TESForm* form = LookupForm(r.bodyIdleFormID);
		if (!form || form->typeID != kFormType_TESIdleForm) return;
		if (!r.bodyIdle.Ready(animData, actor)) return;
		++r.bodyIdleRequests;
		r.bodyIdleRetry = 0.25f;
		r.bodyIdle.Submit(animData, (TESIdleForm*)form, false);
	}
	void MaintainBicycleBodyIdle(PlayerCharacter* pc, float dt)
	{
		MaintainBicycleBodyIdle(s_player, (Actor*)pc, dt);
	}

	void MaintainBicycleRider(PlayerCharacter* pc, float dt)
	{
		BicycleRider& r = s_player;
		if (!r.idleFormID || !pc) return;
		AnimData* animData = pc->animData1stPerson;
		if (!animData) return;
		if (r.handlebarIdle.Bind(animData)) {
			r.idleActive = r.idleEverActive = false;
			r.idleRequests = 0;
			r.idleRetry = 0;
		}
		if (!r.handlebarIdle.Observe(animData, dt, true)) return;
		if (IdleHandover::ForeignBusy(animData, [&r](TESIdleForm* form) {
				return form && form->refID == r.idleFormID;
			})) {
			r.idleBlocked = true;
			r.idleRetry = 0.25f;
			return;
		}
		if (r.idleBlocked) {
			r.idleBlocked = false;
			return;
		}
		if (IdleQueue::Playing(animData, r.idleFormID)) {
			r.idleRetry = 0;
			if (!r.idleActive) {
				r.idleActive = true;
				r.idleEverActive = true;
				Log("bicycle handlebar idle active after %u request(s)", r.idleRequests);
			}
			return;
		}
		r.idleActive = false;
		if (!r.idleEverActive && r.idleRequests >= 4) return;
		r.idleRetry -= dt;
		if (r.idleRetry > 0) return;
		TESForm* form = LookupForm(r.idleFormID);
		if (!form || form->typeID != kFormType_TESIdleForm) return;
		if (!r.handlebarIdle.Ready(animData, pc)) return;
		++r.idleRequests;
		r.idleRetry = 0.25f;
		r.handlebarIdle.Submit(animData, (TESIdleForm*)form, true);
	}

	void SuspendBicycleRiderIdle(PlayerCharacter* pc)
	{
		BicycleRider& r = s_player;
		if (r.idleSuspended) return;
		r.idleSuspended = true;
		r.idleActive = false;
		r.idleRetry = 0;
		//the request may still be queued or easing in, either would play once 1st person returns
		r.handlebarIdle.Stop(pc ? pc->animData1stPerson : nullptr, true);
		Log("bicycle handlebar idle suspended in 3rd person");
	}

	void ResumeBicycleRiderIdle()
	{
		BicycleRider& r = s_player;
		if (!r.idleSuspended) return;
		r.idleSuspended = false;
		r.idleRetry = 0;
		r.bodyIdleRetry = 0;
		Log("bicycle handlebar idle resumed in 1st person");
	}

	void StopBicycleRider(BicycleRider& r, Actor* actor, bool stopIdles)
	{
		if (&r == &s_player) {
			s_driverSeatScale.Release();
			RiderFirstPerson::Reset();
		}
		r.life = BicycleLife::State();
		r.breathLogged = false;
		if (&r == &s_player) StopLoopHandle(s_bicycleBreath);
		SeatNodeEpoch::Begin();
		RefreshBicycleRiderNodes(r, actor ? actor->GetRefNiNode() : nullptr);
		RestoreBicycleHandGrip(r.handGrip, actor);
		RestoreMotorcycleGrip(r,actor);
		ReleaseRiderBones(r);
		r.motorcycle = false;
		bool player = IsPlayerRider(actor);
		PlayerCharacter* pc = player ? (PlayerCharacter*)actor : nullptr;
		auto continuation = RideContinuation::Capture(actor);
		//an npc's pack is ended by its owner
		if (player) {
			DeckAnim::End(pc);
			if (!RideContinuation::Current(continuation)) return;
			CycleAnim::End(pc);
			if (!RideContinuation::Current(continuation)) return;
		}
		ResetBicycleRiderVisual(r, actor);
		if (r.idleFormID && actor && stopIdles) {
			AnimData* animData = pc ? pc->animData1stPerson : nullptr;
			if (IdleCleanup::Owns(animData, r.idleFormID)) {
				auto firstPerson = RideContinuation::Capture(actor, animData, true);
				r.handlebarIdle.Stop(animData, true);
				if (!RideContinuation::Current(firstPerson)
					|| !RideContinuation::Current(continuation)) return;
			}
			AnimData* bodyAnimData = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
			if (bodyAnimData != animData && IdleCleanup::Owns(bodyAnimData, r.bodyIdleFormID)) {
				continuation = RideContinuation::Capture(actor, bodyAnimData);
				r.bodyIdle.Stop(bodyAnimData);
				if (!RideContinuation::Current(continuation)) return;
			}
		}
		r.handlebarIdle = {};
		r.bodyIdle = {};
		r.idleFormID = 0;
		r.bodyIdleFormID = 0;
		r.idleRequests = 0;
		r.idleRetry = 0;
		r.idleActive = false;
		r.idleEverActive = false;
		r.idleSuspended = false;
		r.bodyIdleRequests = 0;
		r.bodyIdleRetry = 0;
		r.bodyIdleActive = false;
		r.bodyIdleEverActive = false;
		r.worldValid = false;
		r.rotation = { 1,0,0, 0,1,0, 0,0,1 };
		r.vehicleRefID = 0;
		r.vehicleSceneRoot = nullptr;
		r.vehicleFrame = nullptr;
		r.gripL = nullptr;
		r.gripR = nullptr;
		r.pedalL = nullptr;
		r.pedalR = nullptr;
		r.legNodesResolved = false;
		r.pedalPoseLogged = false;
		r.gripNodesResolved = false;
		r.gripPoseLogged = false;
		r.shoulderProbePass = 0;
		r.vehicleFrameLive = false;
		r.vehicleFrameMissingLogged = false;
		r.pitch = 0;
		r.roll = 0;
		r.useBodyArms = false;
		r.dabSide = 0;
		r.dabWeight = 0;
		r.dabPegRoot = nullptr;
		r.dabSlide = NiVector3(0, 0, 0);
		r.dabApplied = NiVector3(0, 0, 0);
		r.dabLogged = false;
		r.dabRefusedLogged = false;
		r.dabLean = r.dabHeld = r.dabGroundLoss = 0;
		r.dabFloorValid = false;
		r.dabDiagValid = false;
		r.dabDiagWeight = 0;
		r.kickActive = false;
		r.kickWeight = 0;
		r.paddleWeight = 0;
		r.paddleLogged = false;
		if (!player) return;
		s_bicycleCameraLogFrames = 0;
		s_bicycleCameraPrepareCount = 0;
		s_bicycleCameraConsumedPrepareCount = 0;
		s_bicycleCameraPOV = -1;
		SetBicycleFirstPersonVisible(pc, !pc->IsThirdPerson());
		s_bicycleFirstPersonRoot = nullptr;
		s_bicycleFirstPersonRootLogged = false;
		s_bicycleWeaponHolsterIssued = false;
	}
	void StopBicycleRider(PlayerCharacter* pc)
	{
		StopBicycleRider(s_player, (Actor*)pc);
	}

	void SyncBicycleRiderNode(BicycleRider& r, Actor* actor, TESObjectREFR* veh)
	{
		r.stuntPitch = r.motorcycle && IsPlayerRider(actor) && !s_mountPhase && !s_dbDrawn
			? kMotorcycleStuntBack * s_cur->motorcyclePitch.leanBack
				- kMotorcycleStuntForward * s_cur->motorcyclePitch.leanForward : 0;
		if (!r.worldValid) {
			bool thirdPerson = !IsPlayerRider(actor) || ((PlayerCharacter*)actor)->IsThirdPerson();
			Log("bicycle rider render sync active in %s", thirdPerson ? "3rd person" : "1st person");
		}
		NiMatrix33 rotation;
		NiVector3 origin = veh->position;
		UInt8* vehicleRoot = GetVehicleNode(veh);
		r.vehicleRefID = veh->refID;
		RefreshBicycleVehicleNodes(r, veh);
		if ((NiNode*)vehicleRoot != r.vehicleSceneRoot) {
			r.vehicleSceneRoot = (NiNode*)vehicleRoot;
			r.vehicleFrame = nullptr;
			r.gripL = nullptr;
			r.gripR = nullptr;
			r.pedalL = nullptr;
			r.pedalR = nullptr;
			r.deckStance = false;
			r.deckKickPhase = -1.0f;
			r.deckKickGateLogged = false;
			r.ollieTime = -1.0f;
			r.prevActionKey = false;
			r.deckAirTuck = 0;
			r.flipHoldValid = false;
			r.deckStanceWeight = 0;
			r.deckStanceLogged = false;
			r.dabSide = 0;
			r.dabWeight = 0;
			r.dabPegRoot = nullptr;
			r.dabSlide = NiVector3(0, 0, 0);
			r.dabApplied = NiVector3(0, 0, 0);
			r.dabLogged = false;
			r.dabRefusedLogged = false;
			r.deckPrevSockValid = false;
			r.legNodesResolved = false;
			r.pedalPoseLogged = false;
			r.gripNodesResolved = false;
			r.gripPoseLogged = false;
			r.shoulderProbePass = 0;
			r.vehicleFrameMissingLogged = false;
		}
		auto find = [vehicleRoot](const char* name) -> NiAVObject* {
			if (!vehicleRoot) return nullptr;
			NiFixedString key = NiFixedString::Intern(name);
			return ((NiNode*)vehicleRoot)->GetObjectByName(&key);
		};
		if (vehicleRoot && !r.vehicleFrame) {
			r.vehicleEpoch = SeatNodeEpoch::g_current;
			r.vehicleFrame = find("RotControl");
			if (r.vehicleFrame)
				Log("bicycle rider frame ready %p", r.vehicleFrame);
			else if (!r.vehicleFrameMissingLogged) {
				Log("bicycle rider frame missing, using scalar pose");
				r.vehicleFrameMissingLogged = true;
			}
		}
		if (vehicleRoot && !r.gripNodesResolved) {
			r.gripNodesResolved = true;
			r.vehicleEpoch = SeatNodeEpoch::g_current;
			r.gripL = find("BicycleGripL");
			r.gripR = find("BicycleGripR");
			Log("bicycle vehicle grip nodes %s", r.gripL && r.gripR ? "ready" : "missing");
			r.pedalL = find("BicyclePedalL");
			r.pedalR = find("BicyclePedalR");
			r.deckStance = false;
			if (r.pedalL && r.pedalL->m_parent) {
				const char* parentName = *(const char**)((UInt8*)r.pedalL->m_parent + 0x8);
				//static deck sockets kick, crank children pedal
				r.deckStance = !parentName || strcmp(parentName, "Crank") != 0;
			}
			Log("bicycle pedal nodes %s%s", r.pedalL && r.pedalR ? "ready" : "missing",
				r.deckStance ? " (deck stance)" : "");
		}
		r.vehicleFrameLive = r.vehicleFrame != nullptr;
		if (r.vehicleFrameLive) {
			BuildBicycleFrameTarget(r, r.vehicleFrame, r.world, rotation);
			r.rotation = rotation;
			//pivot floor, an inverted frame needs the body length held clear too
			float upDot = rotation.cr[2][2];
			if (upDot < 0) upDot = 0; else if (upDot > 1.0f) upDot = 1.0f;
			float floorZ = RiderGroundZ() + 12.0f + (1.0f - upDot) * 45.0f;
			if (floorZ > -90000.0f && floorZ < 90000.0f
				&& r.world.z < floorZ)
				r.world.z = floorZ;
			r.worldValid = true;
			return;
		}
		BuildBicycleRiderRotation(r, rotation);
		NiVector3 local = { s_cfg.riderSideOffset, s_cfg.riderFwdOffset, s_cfg.riderZOffset };
		NiVector3 offset = {
			rotation.cr[0][0] * local.x + rotation.cr[0][1] * local.y + rotation.cr[0][2] * local.z,
			rotation.cr[1][0] * local.x + rotation.cr[1][1] * local.y + rotation.cr[1][2] * local.z,
			rotation.cr[2][0] * local.x + rotation.cr[2][1] * local.y + rotation.cr[2][2] * local.z
		};
		r.world = origin;
		r.world.x += offset.x;
		r.world.y += offset.y;
		r.world.z += offset.z;
		float riderFloor = RiderGroundZ() + 12.0f;
		if (riderFloor > -90000.0f && riderFloor < 90000.0f
			&& r.world.z < riderFloor)
			r.world.z = riderFloor;
		if (!r.vehicleFrameLive)
			r.world.z += s_bodyOff + s_airPresentation.heave + s_visualGroundLift;
		r.rotation = rotation;
		r.worldValid = true;
	}
	void SyncBicycleRiderNode(PlayerCharacter* pc, TESObjectREFR* veh)
	{
		SyncBicycleRiderNode(s_player, (Actor*)pc, veh);
	}
	static bool SeatedCapsulePosition(TESObjectREFR* vehicle, NiVector3& position)
	{
		if (!s_seatedRiderActive) return false;
		SyncSeatedRiderNode(vehicle);
		if (!s_seatedRiderWorldValid) return false;
		//the driver target is the pelvis; keep the capsule around the seated torso
		constexpr float kPelvisToCapsuleBase = 30.0f;
		position = s_seatedRiderWorld;
		position.z -= kPelvisToCapsuleBase;
		return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
	}

	bool ExposedRiderPosition(Actor* actor, TESObjectREFR* vehicle, NiVector3& position)
	{
		if (!actor || !vehicle || s_cfg.livingMount || !(HasExposedRider(s_cfg) || SeatsOpenCabDriver(s_cfg))) return false;
		BicycleRider* rider = nullptr;
		if (!s_aiDriving && s_cfg.bicycle && s_cfg.riderViewModel) rider = &s_player;
		else if (IsAiBank(s_cur)) {
			UInt32 index = (UInt32)(s_cur - s_aiSessions);
			if (AiRiderActive(index)) rider = &AiRider(index);
		}
		if (rider) {
			SyncBicycleRiderNode(*rider, actor, vehicle);
			if (!rider->worldValid) return false;
			position = rider->world;
			if (CyclePackActive(*rider)) {
				float trimForward = 0, trimUp = 0;
				CyclePackTrim(*rider, trimForward, trimUp);
				position.x += rider->rotation.cr[0][1] * trimForward + rider->rotation.cr[0][2] * trimUp;
				position.y += rider->rotation.cr[1][1] * trimForward + rider->rotation.cr[1][2] * trimUp;
				position.z += rider->rotation.cr[2][1] * trimForward + rider->rotation.cr[2][2] * trimUp;
			}
			if (DeckPackActive(*rider)) {
				float trimZ = DeckPackZ(*rider);
				position.x += rider->rotation.cr[0][1] * s_cfg.deckAnimFwdOff + rider->rotation.cr[0][2] * trimZ;
				position.y += rider->rotation.cr[1][1] * s_cfg.deckAnimFwdOff + rider->rotation.cr[1][2] * trimZ;
				position.z += rider->rotation.cr[2][1] * s_cfg.deckAnimFwdOff + rider->rotation.cr[2][2] * trimZ;
			}
		} else return SeatedCapsulePosition(vehicle, position);
		return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
	}

	bool SealedRiderPosition(TESObjectREFR* vehicle, NiVector3& position)
	{
		if (!vehicle || HasExposedRider(s_cfg) || s_cfg.livingMount) return false;
		return SeatedCapsulePosition(vehicle, position);
	}

	UInt32 PlayerRideLoop()
	{
		if (s_aiDriving || !s_driving || !HasExposedRider(s_cfg) || s_cfg.livingMount) return 0;
		if (CycleAnim::Active()) return CycleAnim::SeatLoopForm();
		if (DeckAnim::Active()) return DeckAnim::SeatLoopForm();
		if (s_cfg.bicycle && s_cfg.riderViewModel) return s_player.bodyIdleFormID;
		return s_seatedRiderActive && !SeatedRiderTransitionActive() ? s_seatedRiderIdleFormID : 0;
	}

	static void FindDriverVehicleNodes(TESObjectREFR* veh, UInt8* vehicleRoot)
	{
		auto find = [vehicleRoot](const char* name) {
			return (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
				vehicleRoot, name);
		};
		s_driverFootrestL = find("DrvFootrestL");
		s_driverFootrestR = find("DrvFootrestR");
		s_driverFootFullLeg = false;
		if (!s_driverFootrestL || !s_driverFootrestR) {
			//standing pegs get the full leg solve, seated footrests bend the shin only
			s_driverFootrestL = find("PogoFootL");
			s_driverFootrestR = find("PogoFootR");
			s_driverFootFullLeg = s_driverFootrestL && s_driverFootrestR;
		}
		s_driverGripL = find("DrvGripL");
		s_driverGripR = find("DrvGripR");
		s_driverGripOriented = s_driverGripL && s_driverGripR;
		if (!s_driverGripOriented) {
			//pogo grips are bare points, the hand keeps the clip's rotation
			s_driverGripL = find("PogoGripL");
			s_driverGripR = find("PogoGripR");
		}
	}

	static void RefreshSeatedRiderVehicleNodes(TESObjectREFR* veh)
	{
		bool footrests = DriverSocketsOwned() && s_driverFootrestResolved;
		if ((!s_seatedRiderVehicleFrame && !footrests)
			|| !SeatNodeEpoch::Stale(s_cur->seatedRiderNodeEpoch)) return;
		if (!veh) veh = ResolveVehicleRef(s_cur->seatedRiderNodeVehicle);
		UInt8* vehicleRoot = veh ? GetVehicleNode(veh) : nullptr;
		if ((NiNode*)vehicleRoot != s_seatedRiderVehicleSceneRoot) vehicleRoot = nullptr;
		if (s_seatedRiderVehicleFrame)
			s_seatedRiderVehicleFrame = vehicleRoot ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(vehicleRoot, "RotControl") : nullptr;
		if (!footrests) return;
		if (vehicleRoot) FindDriverVehicleNodes(veh, vehicleRoot);
		else {
			s_driverFootrestL = s_driverFootrestR = nullptr;
			s_driverGripL = s_driverGripR = nullptr;
		}
	}

	void SyncSeatedRiderNode(TESObjectREFR* veh)
	{
		UInt8* vehicleRoot = GetVehicleNode(veh);
		s_cur->seatedRiderNodeVehicle = veh ? veh->refID : 0;
		RefreshSeatedRiderVehicleNodes(veh);
		if ((NiNode*)vehicleRoot != s_seatedRiderVehicleSceneRoot) {
			s_seatedRiderVehicleSceneRoot = (NiNode*)vehicleRoot;
			s_seatedRiderVehicleFrame = nullptr;
			s_seatedRiderVehicleFrameMissingLogged = false;
			s_seatedRiderWorldValid = false;
			//sockets and the bounce spring belong to this bank's driver
			if (DriverSocketsOwned()) {
				CurrentDriverSockets() = DriverSockets();
				if (IsAiBank(s_cur)) {
					BicycleRider& driver = s_aiDrivers[s_cur - s_aiSessions];
					RiderVisualDiag::Forget(driver);
					driver = BicycleRider();
				} else
					WheelchairRider::Reset();
			}
		}
		if (vehicleRoot && DriverSocketsOwned() && !s_driverFootrestResolved) {
			s_driverFootrestResolved = true;
			s_cur->seatedRiderNodeEpoch = SeatNodeEpoch::g_current;
			FindDriverVehicleNodes(veh, vehicleRoot);
			if (s_driverFootrestL && s_driverFootrestR)
				Log("driver footrest nodes ready (%s)", s_driverFootFullLeg ? "full leg" : "shin");
		}
		if (vehicleRoot && !s_seatedRiderVehicleFrame) {
			s_cur->seatedRiderNodeEpoch = SeatNodeEpoch::g_current;
			s_seatedRiderVehicleFrame = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(
				vehicleRoot, "RotControl");
			if (s_seatedRiderVehicleFrame)
				Log("driver body frame ready %p", s_seatedRiderVehicleFrame);
			else if (!s_seatedRiderVehicleFrameMissingLogged) {
				Log("driver body frame missing");
				s_seatedRiderVehicleFrameMissingLogged = true;
			}
		}
		if (s_seatedRiderVehicleFrame) BuildSeatedRiderTarget(s_seatedRiderVehicleFrame);
	}

	UInt8* SpliceNode(UInt8* root, const char* boneName, const char* ownName)
	{
		if (UInt8* own = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, ownName)) return own;
		UInt8* target = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, boneName);
		return SpliceNodeAbove((NiAVObject*)target, ownName);
	}

	UInt8* SpliceNodeAbove(NiAVObject* object, const char* ownName)
	{
		UInt8* target = (UInt8*)object;
		if (!target) return nullptr;
		UInt8* parent = *(UInt8**)(target + 0x18);
		if (!parent) return nullptr;
		UInt8** kids = *(UInt8***)(parent + 0xA0);
		UInt16 count = *(UInt16*)(parent + 0xA6);
		if (!kids) return nullptr;
		UInt32 index = 0xFFFFFFFF;
		for (UInt16 i = 0; i < count; i++)
			if (kids[i] == target) { index = i; break; }
		if (index == 0xFFFFFFFF) return nullptr;
		UInt8* node = ((UInt8*(__cdecl*)())kAddr_NiNodeCreate)();
		if (!node) return nullptr;
		if (const char* interned = ((const char*(__cdecl*)(const char*))kAddr_InternString)(ownName)) {
			*(const char**)(node + 0x8) = interned;
			InterlockedIncrement((LONG*)(interned - 8));
		}
		*(node + 0x33) |= 0x80;	//kNiFlag_IsInserted
		UInt32* pvtbl = *(UInt32**)parent;
		((void(__thiscall*)(UInt8*, UInt32, UInt8*))pvtbl[0xE0 / 4])(parent, index, node);
		((void(__thiscall*)(UInt8*, UInt8*, bool))pvtbl[0xDC / 4])(node, target, true);
		return node;
	}


	static bool IsActiveLivingMount(UInt32 refID)
	{
		if (!refID) return false;
		for (UInt32 i = 0; i <= kMaxAiSessions; i++)
			if ((UInt32)InterlockedCompareExchange(
				&s_livingMountRootMotionRefIDs[i], 0, 0) == refID) return true;
		return false;
	}

	namespace MotorcycleFootIK
	{
		using SetActive = int(__thiscall*)(bhkRagdollController*, bool);
		static CallDetour s_activation;
		//ai riders' controllers, published on the main thread and read wherever the engine activates a foot
		static PVOID volatile s_aiControllers[kMaxAiSessions] = {};

		//native foot placement shifts the root and bends the legs after the fitted clip is evaluated
		static bool SeatsRider(const VehicleSessionState& bank, bool motorcycle)
		{
			return bank.driving && (motorcycle || bank.cfg.bicycle || UsesHoverBikeThrusters(bank.cfg) || (bank.seatedRiderActive && bank.seatedRiderIdleActive && !CarAnim::TransitionActive(bank.carAnim)));
		}

		void PublishAiRiders()
		{
			Actor* player = (Actor*)PlayerCharacter::GetSingleton();
			for (UInt32 i = 0; i < kMaxAiSessions; i++) {
				const VehicleSessionState& bank = s_aiSessions[i];
				Actor* rider = bank.driving ? bank.aiNpc.Resolve() : nullptr;
				bool seated = rider && rider != player
					&& SeatsRider(bank, s_aiRiderActive[i] && s_aiRiders[i].motorcycle);
				InterlockedExchangePointer(&s_aiControllers[i], seated ? rider->ragDollController : nullptr);
			}
		}

		static int __fastcall SetFootActive(bhkRagdollController* controller, void*, bool active)
		{
			if (active && controller) {
				auto player = PlayerCharacter::GetSingleton();
				//a passenger sits on a seat clip too
				if (player && controller == player->ragDollController)
					active = !SeatsRider(s_playerSession, s_player.motorcycle) && !PlayerSeat::Vehicle();
				else
					for (UInt32 i = 0; i < kMaxAiSessions && active; i++)
						active = InterlockedCompareExchangePointer(&s_aiControllers[i], nullptr, nullptr) != controller;
			}
			//native activation owns pending cleanup; never rewrite the pelvis correction or root
			return reinterpret_cast<SetActive>(s_activation.GetOverwrittenAddr())(controller, active);
		}

		void InitHooks()
		{
			static bool attempted = false;
			if (attempted) return;
			attempted = true;
			bool installed = s_activation.ReplaceCall(0x8BD38C, (UInt32)SetFootActive);
			Log("mounted native foot: activation hook %s original %08X, fitted seats included",
				installed ? "chained" : "unavailable",
				installed ? s_activation.GetOverwrittenAddr() : 0);
		}
	}

	namespace MountedPhysics
	{
		using NeedsUpdate = bool(__thiscall*)(Actor*);
		static CallDetour s_distanceGate;

		static bool __fastcall NeedsControllerUpdate(Actor* actor, void*)
		{
			bool mounted = actor && IsActiveLivingMount(actor->refID);
			bool native = reinterpret_cast<NeedsUpdate>(s_distanceGate.GetOverwrittenAddr())(actor);
			//the distant navmesh shortcut never dispatches jumping or landing states.
			return native || mounted;
		}

		void InitHooks()
		{
			static bool attempted = false;
			if (attempted) return;
			attempted = true;
			bool installed = s_distanceGate.ReplaceCall(0x92F7BC, (UInt32)NeedsControllerUpdate);
			Log("mounted physics: native controller updates %s original %08X",
				installed ? "chained" : "unavailable",
				installed ? s_distanceGate.GetOverwrittenAddr() : 0);
		}
	}

	namespace MountedMovement
	{
		using FlagsFn = UInt32(__thiscall*)(Actor*);
		static CallDetour s_detour;
		static FlagsFn s_original = nullptr;

		static UInt32 __fastcall PickMovementFlags(Actor* actor, void*)
		{
			UInt32 flags = s_original(actor);
			ActorMover* mover = actor ? actor->actorMover : nullptr;
			if (!mover || !mover->forcedMoveMode
				|| (!IsActiveLivingMount(actor->refID) && !HorseLead::OwnsMovement(actor->refID)
					&& !CowboyLasso::OwnsHorseMovement(actor->refID)))
				return flags;
			//forcemovemode sets intent; getmovementflags reads the worker's last
			//published result. pick the ridden gait from intent without touching
			//the worker's path, delta latch or airborne/swimming flags.
			constexpr UInt32 gait = ActorMover::kMoveFlag_Forward | ActorMover::kMoveFlag_Backward
				| ActorMover::kMoveFlag_Left | ActorMover::kMoveFlag_Right
				| ActorMover::kMoveFlag_TurnLeft | ActorMover::kMoveFlag_TurnRight
				| ActorMover::kMoveFlag_Walking | ActorMover::kMoveFlag_Running;
			return (flags & ~gait) | (mover->forcedMovementFlags & gait);
		}

		void InitHooks()
		{
			if (s_original) return;
			if (!s_detour.ReplaceCall(0x895509, (UInt32)PickMovementFlags)) {
				Log("mounted movement: animation picker hook rejected, expected call");
				return;
			}
			s_original = (FlagsFn)s_detour.GetOverwrittenAddr();
			Log("mounted movement: animation intent hook installed, previous %08X",
				s_detour.GetOverwrittenAddr());
		}
	}

	bool __fastcall RootMotionHook(UInt8* animData, void*, NiVector3* delta,
		Actor* actor, UInt32 rotate, UInt32 zeroZ)
	{
		bool suppress = false;
		if (actor)
			suppress = IsAiRootMotionDriver(actor->refID)
				|| SuppressCompanionRootMotion(actor->refID)
				|| ((IsActiveLivingMount(actor->refID) || HorseLead::OwnsMovement(actor->refID)
						|| CowboyLasso::OwnsHorseMovement(actor->refID))
					&& !NativeTravellerFollow::Moving(actor->refID))
				|| IsWorkerVehicleBase(actor->baseForm);
		bool result = s_originalRootMotion(animData, delta, actor, rotate, zeroZ);
		if (delta && suppress)
			memset(delta, 0, sizeof(*delta));
		return result;
	}

	static bool SuppressRiderRootMotion(RootMotionFn original, UInt8* animData,
		NiVector3* delta, Actor* actor, UInt32 rotate, UInt32 zeroZ)
	{
		bool result = original(animData, delta, actor, rotate, zeroZ);
		if (delta && actor == (Actor*)PlayerCharacter::GetSingleton()
			&& (HorseMount::Active()
				|| (s_driving && s_cfg.bicycle && s_cfg.riderViewModel))) {
			if (!s_riderRootMotionLogged
				&& delta->x * delta->x + delta->y * delta->y + delta->z * delta->z > 0.000001f) {
				s_riderRootMotionLogged = true;
				Log("player rider root motion filtered %.3f/%.3f/%.3f",
					delta->x, delta->y, delta->z);
			}
			memset(delta, 0, sizeof(*delta));
		} else if (result && !rotate && zeroZ) {
			//0x9e9f2f feeds local displacement to the native character controller.
			LimitHorsePetApproachStep(actor, delta);
			HorseLead::LimitPlayerStep(actor, delta);
			CowboyLasso::LimitPlayerStep(actor, delta);
		}
		return result;
	}

	bool __fastcall PlayerRootMotionRotatedHook(UInt8* animData, void*,
		NiVector3* delta, Actor* actor, UInt32 rotate, UInt32 zeroZ)
	{
		return SuppressRiderRootMotion(s_originalPlayerRootMotionRotated,
			animData, delta, actor, rotate, zeroZ);
	}

	bool __fastcall PlayerRootMotionZeroZHook(UInt8* animData, void*,
		NiVector3* delta, Actor* actor, UInt32 rotate, UInt32 zeroZ)
	{
		return SuppressRiderRootMotion(s_originalPlayerRootMotionZeroZ,
			animData, delta, actor, rotate, zeroZ);
	}

	void UpdateBicycleLife(float dt, float throttle)
	{
		if (!s_cfg.bicycle || s_cfg.motorcycle || s_cfg.deckPropulsion) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		BicycleRider* rider = &s_player;
		if (s_aiDriving) {
			if (!IsAiBank(s_cur) || !s_aiNpc.RefID()) return;
			UInt32 bank = (UInt32)(s_cur - s_aiSessions);
			if (!AiRiderActive(bank)) return;
			rider = &AiRider(bank);
		}
		BicycleRider& r = *rider;
		BicycleLife::Input input;
		input.dt = dt;
		input.speed = s_dynamics.forward;
		input.throttle = throttle;
		input.brake = s_actions.brake > s_actions.handbrake ? s_actions.brake : s_actions.handbrake;
		//published m/s after havok ground-kick limiting
		input.vertical = s_fVertVel;
		input.roadContact = HkActive() && !s_mountPhase && !s_rollover && !s_hkRollover.active
			&& s_jumpGrace <= 0 && s_cur->cyclePresentation.wheelieTime <= 0
			&& s_cur->springs.fWheelSupport[0] > .1f && s_cur->springs.fWheelSupport[2] > .1f;
		input.cadence = r.cyclePack ? (r.cyclePack->clock.pedal ? r.cyclePack->clock.rpm : 0)
			: CycleAnim::Active()   ? CycleAnim::Cadence()
									: s_cur->drivetrain.rpm;
		input.crank = s_crankAng;
		input.roll = r.roll;
		input.steer = s_aiDriving ? s_actions.steer
								  : (RideControls::Held(RideControls::Action::MoveRight) ? 1.0f : 0.0f) - (RideControls::Held(RideControls::Action::MoveLeft) ? 1.0f : 0.0f);
		input.footDown = r.dabWeight;
		input.sprint = s_boostActive;
		input.grounded = !s_airborne;
		input.identity = s_aiDriving ? s_aiNpc.RefID() : pc->refID;
		input.ownsPose = CyclePackActive(r)
			&& !(r.cyclePack ? CycleAnim::FreeBody(*r.cyclePack) || CycleAnim::KickSide(*r.cyclePack) : CycleAnim::FreeBody() || CycleAnim::KickSide())
			&& (s_aiDriving || !HorseGunPose::OwnsRightArm()) && !Dynamite::Busy(input.identity);
		BicycleLife::Step(r.life, input);
		if (s_aiDriving) return;
		if (s_player.breathLogged && s_player.life.effort < .25f) {
			s_player.breathLogged = false;
			Log("bicycle life: breathing recovered, effort %.2f", s_player.life.effort);
		}
		if (!s_player.life.exhale || !BSWin32Audio::Get()) return;
		bool female = pc->baseForm && pc->baseForm->typeID == kFormType_TESNPC
			&& ((TESNPC*)pc->baseForm)->baseData.IsFemale();
		const char* path = female ? "Data\\Sound\\fx\\drivables\\bicycle\\breath\\female.wav"
			: "Data\\Sound\\fx\\drivables\\bicycle\\breath\\male.wav";
		StopLoopHandle(s_bicycleBreath);
		BSAudioManager::Get()->InitSoundPath(s_bicycleBreath, path,
			BSGameSound::kFlag_2D | BSGameSound::kFlag_UnkBit8);
		SetLoopVolDb(s_bicycleBreath, -28.0f + 12.0f * s_player.life.effort);
		s_bicycleBreath.Play();
		if (!s_player.breathLogged) {
			s_player.breathLogged = true;
			Log("bicycle life: breathing %s, effort %.2f cadence %.1f, sound %08X",
				female ? "female" : "male", s_player.life.effort, s_cur->drivetrain.rpm, s_bicycleBreath.soundKey);
		}
	}
	void UpdateBicycleAudio(float dt, float throttle, float brake)
	{
		if (!BicycleAudioConfigured()) return;
		SetBicycleRoadSurface(s_cur->wheelSurfaceRuntime.surface);
		BicycleAudio::Input input;
		input.dt = dt;
		input.speed = s_cur->planarMotion.speed / 70.0f;
		input.throttle = throttle;
		input.brake = brake;
		input.cadenceRPM = s_cur->drivetrain.rpm;
		input.airborne = s_airborne;
		input.grindSpeed = DeckGrindRuntime::Speed();
		if (!s_cfg.hopper)
			for (int w = 0; w < 4; w++) {
				float kw = s_dynamics.patch[w].slipPower * 0.001f;
				if (s_cur->wheelSurfaceRuntime.wheelSurface[w] == 0) input.softSlipKW += kw;
				else input.hardSlipKW += kw;
			}
		BicycleAudio::Output output = BicycleAudio::Step(s_bicycleAudio, input);
		if (output.start) {
			PlayAttachedVehicleSound(s_cfg.sndIgnition);
			Log("sim: bicycle start");
		}
		if (output.stop) {
			PlayAttachedVehicleSound(s_cfg.sndDisengage);
			Log("sim: bicycle stop");
		}
		SetLoopVolDb(s_cur->audio.sndRoad, output.rollDb);
		SetLoopVolDb(s_cur->audio.sndPedal, output.pedalDb);
		SetLoopVolDb(s_cur->audio.sndFreewheel, output.freewheelDb);
		SetLoopVolDb(s_cur->audio.sndBrake, output.brakeDb);
		SetLoopVolDb(s_cur->audio.sndSkid, output.hardSkidDb);
		SetLoopVolDb(s_cur->audio.sndDirt, output.softSkidDb);
		SetLoopVolDb(s_cur->audio.sndGrind, output.grindDb);
		s_bicyclePitchTimer -= dt;
		if (s_bicyclePitchTimer <= 0) {
			s_bicyclePitchTimer = 0.1f;
			SetLoopPitchPct(s_cur->audio.sndRoad, output.rollPitch);
			SetLoopPitchPct(s_cur->audio.sndPedal, output.pedalPitch);
			SetLoopPitchPct(s_cur->audio.sndFreewheel, output.freewheelPitch);
			SetLoopPitchPct(s_cur->audio.sndSkid, output.skidPitch);
			SetLoopPitchPct(s_cur->audio.sndDirt, output.skidPitch);
			SetLoopPitchPct(s_cur->audio.sndGrind, output.grindPitch);
		}
	}
}

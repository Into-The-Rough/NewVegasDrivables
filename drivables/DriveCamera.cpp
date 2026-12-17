#include "nvse/GameAPI.h"
#include "drivables/PlayerPov.h"
#include "camera/DrivingFov.h"
#include "camera/FovProbe.h"
#include "HorseExitLeanTrace.h"
#include "camera/DrivingCameraMotion.h"
#include "camera/CameraLookDiagnostics.h"
#include "camera/DrivingCameraClearance.h"
#include "camera/DrivingCameraHandoff.h"
#include "camera/ChaseOrbit.h"
#include "camera/RideViews.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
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
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/CameraMotionPolicy.h"
#include "camera/VehicleCameraState.h"
#include "camera/RiderFirstPerson.h"
#include "drivables/SightView.h"
#include "drivables/RideContinuation.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include "drivables/Rotorcraft.h"
#include "drivables/ThermalView.h"
#include "drivables/MissileCamera.h"
#include "drivables/BeamStation.h"
#if DRIVABLES_RAIL
#include "drivables/TrainCab.h"
#include "drivables/TrainHandcar.h"
#endif
#include "drivables/PlaneGearCollision.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/PlayerSeat.h"
#include "drivables/WingsuitRuntime.h"
#include "drivables/RiderOverlayNodes.h"
#include "drivables/CowboyLasso.h"
#include "drivables/WorldClock.h"
#include <cmath>
#include <cstdarg>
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
#include "drivables/Log.h"
#include "drivables/CycleAnim.h"
#include "drivables/HorseGunPose.h"
#include "drivables/HorseMount.h"
#include "drivables/Racing.h"
#include "drivables/LivingMount.h"
#include "drivables/RiderAnim.h"
#include "drivables/SeatNodeEpoch.h"
#include "drivables/DoorAnimation.h"
#include "drivables/DriveCamera.h"
#include "drivables/CompanionPassenger.h"
#include "drivables/HorseLook.h"
#include "drivables/RideCameraInput.h"
#include "drivables/RideControls.h"
#include "drivables/ConfigMenu.h"
#include "drivables/ParachuteRuntime.h"
#include "drivables/MissileCamera.h"
#include "drivables/Hints.h"
#include "drivables/EngineUI.h"
#include "drivables/SeatedPoseTrace.h"
#include "drivables/PipBoyPoseTrace.h"
#include "drivables/LoopCamera.h"
#include "drivables/RideExit.h"

namespace Drivables
{
	HorseLook::State HorseLook::state;

	UInt32 RideCameraInputOwner()
	{
		if (!s_playerSession.driving && !ChuteFallActive()) return 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		bool horseClip = s_playerSession.driving && s_playerSession.cfg.livingMount
			&& (s_playerSession.transition.phase == 1 || s_playerSession.transition.phase == 6);
		if (!pc || pc->GetDead() || !ui || ui->currentMode != 1 || ui->pipBoyMode
			|| ConsoleIsOpen() || ConfigMenu::IsOpen() || VATSCameraData::Get()->mode
			|| (s_cameraTransition.active && !horseClip) || MissileCamera::Active() || BeamStation::CameraActive()) return 0;
		if (s_playerSession.driving)
			return s_playerSession.transition.phase && !horseClip ? 0 : s_playerSession.vehRefID;
		return ChuteFallActive() ? pc->refID : 0;
	}

	void UpdateRideCameraInput()
	{
		RideViews::Tick(GetTickCount());
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		CameraLookDiagnostics::Tick(s_playerSession.driving ? s_playerSession.vehRefID : 0,
			!ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen());
		DrivingFov::HandBack(PlayerCharacter::GetSingleton(), TimeGlobal::Get()->secondsPassed,
			s_povRestoreFrames != 0 || s_cameraTransition.active);
		FovProbe::Tick(PlayerCharacter::GetSingleton(), TimeGlobal::Get()->secondsPassed);
		if (!RideCameraInputOwner()) { RideControls::CancelCameraInput(); return; }
		bool tap = RideControls::TakeCameraTap();
		int wheel = RideControls::TakeWheelSteps();
		StepRideView(PlayerCharacter::GetSingleton(), tap, wheel);
	}

	//engine vanity, auto vanity and orbit flags, then the camera-only pitch and yaw offsets
	constexpr UInt32 kEngineVanityActive = 0x11E07B8, kEngineAutoVanity = 0x11E07B9, kEngineOrbitLook = 0x11E07C1;
	constexpr UInt32 kEngineCameraPitchOffset = 0x11E0B58, kEngineCameraYawOffset = 0x11E0B60;
	constexpr UInt32 kEngineCameraYaw = 0x11E076C;
	//0x94a0c0 snaps the chase distance and skips the pov zoom while this is set, then clears it
	constexpr UInt32 kEngineCameraCut = 0x11E07C3;

	void StepRideView(PlayerCharacter* pc, bool tap, int wheel)
	{
		if (!pc || (!tap && !wheel)) return;
		//0x950110 requests first person; +0x64c is the requested pov, +0x64a can lag.
		bool third = pc->byte64C != 0;
		const Config& cfg = s_playerSession.cfg;
		bool cycles = s_playerSession.driving && RideViews::Cycles(cfg)
			&& (!RideViews::FramesHull(cfg) || ChaseOrbit::HasBounds(s_playerSession.vehRefID));
		if (wheel && cycles && third && RideViews::Step(cfg, wheel > 0 ? -1 : 1)) {
			if (s_cameraTransition.active && s_playerSession.driving && cfg.livingMount)
				s_cameraTransition.active = false;
			Log("ride camera: wheel to %s", RideViews::Name(cfg));
		}
		if (!tap) return;
		if (s_cameraTransition.active && s_playerSession.driving && cfg.livingMount)
			s_cameraTransition.active = false;
		if (cycles && !third) {
			RideViews::EnterFromFirst(cfg);
			RequestThirdPerson(pc);
			Log("ride camera: tap to %s", RideViews::Name(cfg));
		} else if (cycles && RideViews::Advance(cfg))
			Log("ride camera: tap to %s", RideViews::Name(cfg));
		else {
			if (third) pc->ToggleFirstPerson(true);
			else RequestThirdPerson(pc);
			Log("ride camera: tap requested %s person", third ? "first" : "third");
		}
		if (s_cfgGlobal.rememberVehiclePOV && s_playerSession.driving && pc == PlayerCharacter::GetSingleton())
			RideViews::RememberPov(pc->byte64C != 0);
		Hints::Used(RideControls::CurrentRide() == RideControls::Ride::Parachute ? "chute.camera" : "any.camera");
	}

	static CameraQuaternion CameraQuaternionFromMatrix(const NiMatrix33& matrix)
	{
		const float* m = matrix;
		CameraQuaternion q;
		float trace = m[0] + m[4] + m[8];
		if (trace > 0) {
			float s = sqrtf(trace + 1.0f) * 2.0f;
			q.w = 0.25f * s;
			q.x = (m[7] - m[5]) / s;
			q.y = (m[2] - m[6]) / s;
			q.z = (m[3] - m[1]) / s;
		}
		else if (m[0] > m[4] && m[0] > m[8]) {
			float s = sqrtf(1.0f + m[0] - m[4] - m[8]) * 2.0f;
			q.w = (m[7] - m[5]) / s;
			q.x = 0.25f * s;
			q.y = (m[1] + m[3]) / s;
			q.z = (m[2] + m[6]) / s;
		}
		else if (m[4] > m[8]) {
			float s = sqrtf(1.0f + m[4] - m[0] - m[8]) * 2.0f;
			q.w = (m[2] - m[6]) / s;
			q.x = (m[1] + m[3]) / s;
			q.y = 0.25f * s;
			q.z = (m[5] + m[7]) / s;
		}
		else {
			float s = sqrtf(1.0f + m[8] - m[0] - m[4]) * 2.0f;
			q.w = (m[3] - m[1]) / s;
			q.x = (m[2] + m[6]) / s;
			q.y = (m[5] + m[7]) / s;
			q.z = 0.25f * s;
		}
		float length = sqrtf(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
		if (length > 0.00001f) {
			float inv = 1.0f / length;
			q.w *= inv; q.x *= inv; q.y *= inv; q.z *= inv;
		}
		return q;
	}

	bool s_forced3rd = false, s_was3rd = false;

	UInt32 s_bicycleCameraLogFrames = 0;
	UInt32 s_bicycleCameraPrepareCount = 0;
	UInt32 s_bicycleCameraConsumedPrepareCount = 0;
	SInt32 s_bicycleCameraPOV = -1;

	UInt32 s_povRestoreFrames = 0;


	CameraRiderPrepareFn s_originalCameraRiderPrepare = nullptr;
	CameraUpdateFn s_originalCameraUpdate = nullptr;
	CallDetour s_cameraRiderPrepareDetour;
	CallDetour s_cameraUpdateDetour;

	CameraTransitionState s_cameraTransition;
	NiVector3 s_lastCameraPosition = {};
	NiMatrix33 s_lastCameraRotation;
	NiMatrix33 s_lastCameraWorldRotate;
	NiVector3 s_lastCameraWorld = {};
	static float s_hopperCameraZ = 0;
	static bool s_camSmoothZValid = false;
	bool s_lastCameraValid = false;
	static float s_cameraTraceRemaining = 0;
	static UInt32 s_cameraTraceSerial = 0;
	static UInt32 s_cameraTraceFrame = 0;
	static CameraTraceReason s_cameraTraceReason = kCameraTraceMount;
	static bool s_cameraTraceHandoff = false;
	static NiVector3 s_cameraTracePreviousWorld = {};
	static bool s_cameraTracePreviousValid = false;
	struct CameraTraceNode
	{
		NiAVObject* object = nullptr;
		NiAVObject* parent = nullptr;
		NiVector3 local = {};
		NiVector3 world = {};
		UInt32 flags = 0;
	};
	static UInt32 s_cameraTraceOuterPass = 0;
	static UInt32 s_cameraTraceCurrentPass = 0;
	static UInt8 s_cameraTraceCurrentSite = 0;
	//only a developer build arms the trace
	static char s_cameraTraceBuffer[DRIVABLES_BUILD_MODE == 0 ? 8 * 1024 * 1024 : 1] = {};
	static UInt32 s_cameraTraceBufferUsed = 0;

	static bool AppendCameraTrace(const char* fmt, ...)
	{
		UInt32 available = sizeof(s_cameraTraceBuffer) - s_cameraTraceBufferUsed;
		if (available < 2) return false;
		va_list args;
		va_start(args, fmt);
		int written = _vsnprintf_s(s_cameraTraceBuffer + s_cameraTraceBufferUsed,
			available, _TRUNCATE, fmt, args);
		va_end(args);
		if (written < 0 || (UInt32)written + 1 >= available) return false;
		s_cameraTraceBufferUsed += written;
		s_cameraTraceBuffer[s_cameraTraceBufferUsed++] = '\n';
		return true;
	}

	void FlushCameraTrace(const char* reason)
	{
		if (!s_cameraTraceBufferUsed) {
			s_cameraTraceRemaining = 0;
			s_cameraTraceHandoff = false;
			return;
		}
		AppendCameraTrace("camera trace end %u %s", s_cameraTraceSerial,
			reason ? reason : "complete");
		LogRaw(s_cameraTraceBuffer, s_cameraTraceBufferUsed);
		s_cameraTraceBufferUsed = 0;
		s_cameraTraceRemaining = 0;
		s_cameraTraceHandoff = false;
	}

	void ArmCameraTrace(CameraTraceReason reason, bool traceHandoff)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		constexpr bool kTraceCarTransitions = false;
		constexpr bool kTraceHorseTransitions = false;
		bool horseExit = reason == kCameraTraceDismount && s_playerSession.cfg.livingMount;
		if (!kTraceCarTransitions && !horseExit && (reason == kCameraTraceMount || reason == kCameraTraceDismount))
			return;
		if (!kTraceHorseTransitions && reason == kCameraTraceHorse) return;
		if (s_cameraTraceBufferUsed && s_cameraTraceRemaining > 0
			&& s_cameraTraceReason == reason) {
			s_cameraTraceRemaining = 6.0f;
			s_cameraTraceHandoff |= traceHandoff;
			AppendCameraTrace("camera trace continue %u frame %u", s_cameraTraceSerial,
				DrivablesFrame());
			return;
		}
		if (s_cameraTraceBufferUsed) FlushCameraTrace("superseded");
		s_cameraTraceRemaining = 6.0f;
		s_cameraTraceFrame = 0;
		s_cameraTraceReason = reason;
		s_cameraTraceHandoff = traceHandoff;
		s_cameraTracePreviousValid = false;
		s_cameraTraceOuterPass = 0;
		s_cameraTraceCurrentPass = 0;
		s_cameraTraceCurrentSite = 0;
		++s_cameraTraceSerial;
		const char* reasonName = reason == kCameraTraceRecovery ? "recovery"
			: reason == kCameraTraceJump                        ? "jump"
			: reason == kCameraTraceDismount                    ? "dismount"
			: reason == kCameraTraceHorse                       ? "horse"
																: "mount";
		AppendCameraTrace("camera trace begin %u %s", s_cameraTraceSerial, reasonName);
		Log("camera trace arm %u %s", s_cameraTraceSerial, reasonName);
	}

	static char CameraTraceReasonCode()
	{
		return s_cameraTraceReason == kCameraTraceRecovery ? 'R'
			: s_cameraTraceReason == kCameraTraceJump      ? 'J'
			: s_cameraTraceReason == kCameraTraceDismount  ? 'D'
			: s_cameraTraceReason == kCameraTraceHorse     ? 'H'
														   : 'M';
	}

	static CameraTraceNode CaptureCameraTraceNode(NiAVObject* object)
	{
		CameraTraceNode out;
		out.object = object;
		if (!object) return out;
		out.parent = object->m_parent;
		out.local = object->m_transformLocal.translate;
		out.world = object->m_transformWorld.translate;
		out.flags = object->m_flags;
		return out;
	}

	static void AppendTransitionState(const char* stage, PlayerCharacter* pc,
		NiAVObject* cameraObject)
	{
		if (!s_cameraTraceHandoff || s_cameraTraceRemaining <= 0 || !stage) return;
		if (!pc) pc = PlayerCharacter::GetSingleton();
		SceneGraph* scene = *(SceneGraph**)0x11DEB7C;
		NiCamera* view = scene ? scene->camera : nullptr;
		//resolve the live render camera again after each engine call; no retained node pointer
		CameraTraceNode camera = CaptureCameraTraceNode(cameraObject ? cameraObject : view);
		SeatedRiderTrace driver;
		CaptureSeatedRiderTrace((Actor*)pc, driver);
		bhkCharacterController* controller = pc
			? (bhkCharacterController*)GetCharCtrl((Actor*)pc) : nullptr;
		NiAVObject* firstPerson = pc ? pc->node1stPerson : nullptr;
		UInt32 firstPersonFlags = firstPerson ? firstPerson->m_flags : 0;
		UInt32 pass = s_cameraTraceCurrentPass;
		UInt32 site = s_cameraTraceCurrentSite;
		hkpCharacterProxy* proxy = controller
			? (hkpCharacterProxy*)controller->refObject : nullptr;
		hkpCachingShapePhantom* phantom = proxy ? proxy->shapePhantom : nullptr;
		NiVector3 capsule = {};
		if (phantom) {
			const hkVector4& position = phantom->motionState.transform.translation;
			capsule = { position.x, position.y, position.z };
		}
		NiVector3 viewWorld = view ? view->m_transformWorld.translate : NiVector3();
		NiVector3 viewForward = {};
		if (view) {
			const float* rotation = view->m_transformWorld.rotate;
			viewForward = { rotation[0], rotation[3], rotation[6] };
		}
		AppendCameraTrace("xview %u:%u %s p%u/s%u live %p W %.2f/%.2f/%.2f fwd %.4f/%.4f/%.4f stored %.2f/%.2f/%.2f capsuleHK %p %.4f/%.4f/%.4f centre %.3f",
			s_cameraTraceSerial, s_cameraTraceFrame, stage, pass, site, (void*)view,
			viewWorld.x, viewWorld.y, viewWorld.z,
			viewForward.x, viewForward.y, viewForward.z,
			pc ? pc->cameraPos.x : 0, pc ? pc->cameraPos.y : 0,
			pc ? pc->cameraPos.z : 0, (void*)phantom,
			capsule.x, capsule.y, capsule.z, controller ? controller->center : 0);
		AppendCameraTrace("xstate %u:%u %c %s p%u/s%u df%u drv %u/%u bank %u mount %u/%.3f uncull %u pc %p pos %.2f/%.2f/%.2f rot %.4f/%.4f/%.4f pov %u/%u/%u wait %u ctl %02X fp %p/%08X cc %p sup %u grav %.3f vel %.3f/%.3f/%.3f tr %u/%u/%u/%u/%u t %.3f/%.3f",
			s_cameraTraceSerial, s_cameraTraceFrame, CameraTraceReasonCode(), stage,
			pass, site, DrivablesFrame(), s_driving ? 1u : 0u,
			s_driveActive ? 1u : 0u, s_cur == &s_playerSession ? 1u : 0u,
			s_mountPhase, s_mountTimer, s_uncullFrames, (void*)pc,
			pc ? pc->position.x : 0, pc ? pc->position.y : 0,
			pc ? pc->position.z : 0, pc ? pc->rotation.x : 0,
			pc ? pc->rotation.y : 0, pc ? pc->rotation.z : 0,
			pc ? (UInt32)pc->is3rdPerson : 0, pc ? (UInt32)pc->byte64B : 0,
			pc ? (UInt32)pc->byte64C : 0, s_povRestoreFrames,
			pc ? (UInt32)pc->pcControlFlags : 0, (void*)firstPerson,
			firstPersonFlags, (void*)controller,
			controller ? controller->surfaceInfo.supportedState : 0xFFFFFFFF,
			controller ? controller->gravityMult : 0,
			controller ? controller->velocity.x : 0,
			controller ? controller->velocity.y : 0,
			controller ? controller->velocity.z : 0,
			(UInt32)s_cameraTransition.mode, s_cameraTransition.active ? 1u : 0u,
			s_cameraTransition.targetReady ? 1u : 0u,
			s_cameraTransition.hold ? 1u : 0u,
			s_cameraTransition.controlsHeld ? 1u : 0u,
			s_cameraTransition.time, s_cameraTransition.duration);
		AppendCameraTrace("xnodes %u:%u %s p%u/s%u cam %p parent %p L %.2f/%.2f/%.2f W %.2f/%.2f/%.2f F %08X root %p L %.2f/%.2f/%.2f W %.2f/%.2f/%.2f F %08X pivot %p L %.2f/%.2f/%.2f W %.2f/%.2f/%.2f F %08X",
			s_cameraTraceSerial, s_cameraTraceFrame, stage, pass, site,
			(void*)camera.object, (void*)camera.parent,
			camera.local.x, camera.local.y, camera.local.z,
			camera.world.x, camera.world.y, camera.world.z, camera.flags,
			(void*)driver.root.object, driver.root.local.x, driver.root.local.y,
			driver.root.local.z, driver.root.world.x, driver.root.world.y,
			driver.root.world.z, driver.root.flags, (void*)driver.pivot.object,
			driver.pivot.local.x, driver.pivot.local.y, driver.pivot.local.z,
			driver.pivot.world.x, driver.pivot.world.y, driver.pivot.world.z,
			driver.pivot.flags);
		AppendCameraTrace("xbones %u:%u %s p%u/s%u non %p L %.2f/%.2f/%.2f W %.2f/%.2f/%.2f pel %p L %.2f/%.2f/%.2f W %.2f/%.2f/%.2f spine %p L %.2f/%.2f/%.2f W %.2f/%.2f/%.2f target %.2f/%.2f/%.2f ref %.2f/%.2f/%.2f vf %u/%u/%u/%u idle %08X seq %u/%.3f move %u/%.3f car %08X %u/%u/%u %.3f/%.3f align %.4f exit %u",
			s_cameraTraceSerial, s_cameraTraceFrame, stage, pass, site,
			(void*)driver.nonAccum.object, driver.nonAccum.local.x,
			driver.nonAccum.local.y, driver.nonAccum.local.z,
			driver.nonAccum.world.x, driver.nonAccum.world.y,
			driver.nonAccum.world.z, (void*)driver.pelvis.object,
			driver.pelvis.local.x, driver.pelvis.local.y, driver.pelvis.local.z,
			driver.pelvis.world.x, driver.pelvis.world.y, driver.pelvis.world.z,
			(void*)driver.spine.object, driver.spine.local.x, driver.spine.local.y,
			driver.spine.local.z, driver.spine.world.x, driver.spine.world.y,
			driver.spine.world.z, driver.targetWorld.x, driver.targetWorld.y,
			driver.targetWorld.z, driver.rootReference.x, driver.rootReference.y,
			driver.rootReference.z, driver.targetValid ? 1u : 0u,
			driver.visualActive ? 1u : 0u, driver.idleActive ? 1u : 0u,
			driver.rootReferenceValid ? 1u : 0u, driver.idleFormID,
			driver.sequenceState, driver.sequenceTime, driver.movementState,
			driver.movementTime, driver.carFormID, (UInt32)driver.carState,
			(UInt32)driver.transition, (UInt32)driver.transitionStage,
			driver.transitionTime, driver.transitionStageTime,
			driver.alignmentWeight, driver.exitBlendActive ? 1u : 0u);
	}

	void TraceCameraHandoff(const char* stage)
	{
		if (!s_cameraTraceHandoff || s_cameraTraceRemaining <= 0) return;
		AppendTransitionState(stage, PlayerCharacter::GetSingleton(), nullptr);
	}

	void TraceCameraPositionWrite(const char* kind, TESObjectREFR* ref,
		const NiVector3& target, UInt32 caller)
	{
		if (!s_cameraTraceHandoff || s_cameraTraceRemaining <= 0 || !ref
			|| ref != PlayerCharacter::GetSingleton()) return;
		float dx = target.x - ref->position.x;
		float dy = target.y - ref->position.y;
		float dz = target.z - ref->position.z;
		if (dx * dx + dy * dy + dz * dz < 0.0001f) return;
		AppendCameraTrace("xwrite %u:%u %c %s p%u/s%u df%u %.3f/%.3f/%.3f -> %.3f/%.3f/%.3f d %.3f/%.3f/%.3f caller %08X",
			s_cameraTraceSerial, s_cameraTraceFrame, CameraTraceReasonCode(),
			kind ? kind : "position", s_cameraTraceCurrentPass,
			(UInt32)s_cameraTraceCurrentSite, DrivablesFrame(), ref->position.x,
			ref->position.y, ref->position.z, target.x, target.y, target.z,
			dx, dy, dz, caller);
	}

	using PlayerCameraUpdateFn = void(__thiscall*)(PlayerCharacter*, UInt32, UInt32);
	using SecurityCheckFn = void(__fastcall*)(UInt32);
	static PlayerCameraUpdateFn s_originalPlayerCameraUpdate[3] = {};
	static SecurityCheckFn s_originalPlayerUpdateTail = nullptr;
	static CallDetour s_playerCameraUpdateDetours[3];
	static CallDetour s_playerUpdateTailDetour;
	static bool s_cameraTransitionDiagnosticsInstalled = false;

	static UInt32 s_cameraFinalCalls = 0;

	//0x94BC81 ends a vats playback update before the final site, which alone renews the head hide
	static void LapseRiderHead(PlayerCharacter* pc, UInt32 finalCalls)
	{
		if (pc != PlayerCharacter::GetSingleton() || finalCalls != s_cameraFinalCalls
			|| !RiderFirstPerson::Hidden()) return;
		Log("rider camera: camera update ended before the final site, vats mode %u, head shown",
			(UInt32)VATSCameraData::Get()->mode);
		RiderFirstPerson::Reset();
	}

	template <UInt32 Index>
	static void __fastcall PlayerCameraUpdateHook(PlayerCharacter* pc, void*,
		UInt32 arg1, UInt32 arg2)
	{
		PlayerCameraUpdateFn original = s_originalPlayerCameraUpdate[Index];
		if (!original) return;
		if (pc == PlayerCharacter::GetSingleton() && s_playerSession.driving && !s_aiDriving && !DialogMenu::Get())
			SightView::HoldLook(pc, s_cfg, s_heading);
		if (pc == PlayerCharacter::GetSingleton()
			&& ((s_playerSession.driving && !s_aiDriving) || PlayerSeat::Vehicle())) {
			NiNode* dirty[RiderOverlayNodes::kCameraNodeCount] = {};
			if (RiderOverlayNodes::NeutralizeCamera(pc->GetRefNiNode(), dirty, RiderOverlayNodes::kCameraNodeCount))
				for (NiNode* node : dirty)
					if (node) UpdateSceneObject((UInt8*)node);
		}
		UInt32 finalCalls = s_cameraFinalCalls;
		bool tracing = s_cameraTraceHandoff && s_cameraTraceRemaining > 0
			&& pc == PlayerCharacter::GetSingleton();
		if (!tracing) {
			original(pc, arg1, arg2);
			LapseRiderHead(pc, finalCalls);
			return;
		}
		UInt32 previousPass = s_cameraTraceCurrentPass;
		UInt8 previousSite = s_cameraTraceCurrentSite;
		s_cameraTraceCurrentPass = ++s_cameraTraceOuterPass;
		s_cameraTraceCurrentSite = (UInt8)(Index + 1);
		AppendTransitionState("camera-call-pre", pc, nullptr);
		original(pc, arg1, arg2);
		AppendTransitionState("camera-call-post", pc, nullptr);
		s_cameraTraceCurrentSite = previousSite;
		s_cameraTraceCurrentPass = previousPass;
		LapseRiderHead(pc, finalCalls);
	}

	static void __fastcall PlayerUpdateTailTraceHook(UInt32 cookie)
	{
		if (s_originalPlayerUpdateTail) s_originalPlayerUpdateTail(cookie);
		if (s_cameraTraceHandoff && s_cameraTraceRemaining > 0)
			AppendTransitionState("player-update-tail",
				PlayerCharacter::GetSingleton(), nullptr);
	}

	bool InitCameraTransitionDiagnostics()
	{
		if (s_cameraTransitionDiagnosticsInstalled) return true;
		static const UInt32 cameraSites[3] = { 0x93FA08, 0x94014A, 0x943825 };
		static const UInt32 cameraHooks[3] = {
			(UInt32)PlayerCameraUpdateHook<0>,
			(UInt32)PlayerCameraUpdateHook<1>,
			(UInt32)PlayerCameraUpdateHook<2>
		};
		UInt32 installed = 0;
		for (UInt32 i = 0; i < 3; ++i) {
			if (!s_playerCameraUpdateDetours[i].ReplaceCall(cameraSites[i], cameraHooks[i])) {
				for (UInt32 j = 0; j < installed; ++j)
					WriteRelCall(cameraSites[j], (UInt32)s_originalPlayerCameraUpdate[j]);
				Log("transition trace hooks rolled back at camera site %u", i + 1);
				return false;
			}
			s_originalPlayerCameraUpdate[i] = (PlayerCameraUpdateFn)
				s_playerCameraUpdateDetours[i].GetOverwrittenAddr();
			++installed;
		}
#if DRIVABLES_BUILD_MODE == 0
		if (!s_playerUpdateTailDetour.ReplaceCall(0x94420F,
			(UInt32)PlayerUpdateTailTraceHook)) {
			for (UInt32 i = 0; i < 3; ++i)
				WriteRelCall(cameraSites[i], (UInt32)s_originalPlayerCameraUpdate[i]);
			Log("transition trace hooks rolled back at player update tail");
			return false;
		}
		s_originalPlayerUpdateTail = (SecurityCheckFn)
			s_playerUpdateTailDetour.GetOverwrittenAddr();
#endif
		s_cameraTransitionDiagnosticsInstalled = true;
		Log("transition trace hooks 4 installed (camera %08X/%08X/%08X tail %08X)",
			(UInt32)s_originalPlayerCameraUpdate[0],
			(UInt32)s_originalPlayerCameraUpdate[1],
			(UInt32)s_originalPlayerCameraUpdate[2],
			(UInt32)s_originalPlayerUpdateTail);
		return true;
	}

	static CameraQuaternion CameraQuaternionSlerp(CameraQuaternion a, CameraQuaternion b, float t)
	{
		float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
		if (dot < 0) {
			dot = -dot;
			b.w = -b.w; b.x = -b.x; b.y = -b.y; b.z = -b.z;
		}
		CameraQuaternion q;
		if (dot > 0.9995f) {
			q.w = a.w + (b.w - a.w) * t;
			q.x = a.x + (b.x - a.x) * t;
			q.y = a.y + (b.y - a.y) * t;
			q.z = a.z + (b.z - a.z) * t;
		}
		else {
			if (dot > 1.0f) dot = 1.0f;
			float angle = acosf(dot);
			float invSin = 1.0f / sinf(angle);
			float wa = sinf((1.0f - t) * angle) * invSin;
			float wb = sinf(t * angle) * invSin;
			q.w = a.w * wa + b.w * wb;
			q.x = a.x * wa + b.x * wb;
			q.y = a.y * wa + b.y * wb;
			q.z = a.z * wa + b.z * wb;
		}
		float length = sqrtf(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
		if (length > 0.00001f) {
			float inv = 1.0f / length;
			q.w *= inv; q.x *= inv; q.y *= inv; q.z *= inv;
		}
		return q;
	}

	static void CameraMatrixFromQuaternion(const CameraQuaternion& q, NiMatrix33& matrix)
	{
		float* m = matrix;
		float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
		float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
		float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
		m[0] = 1.0f - 2.0f * (yy + zz);
		m[1] = 2.0f * (xy - wz);
		m[2] = 2.0f * (xz + wy);
		m[3] = 2.0f * (xy + wz);
		m[4] = 1.0f - 2.0f * (xx + zz);
		m[5] = 2.0f * (yz - wx);
		m[6] = 2.0f * (xz - wy);
		m[7] = 2.0f * (yz + wx);
		m[8] = 1.0f - 2.0f * (xx + yy);
	}

	void BlendCameraRotation(const NiMatrix33& from, const NiMatrix33& to,
		float t, NiMatrix33& out)
	{
		if (t <= 0) { out = from; return; }
		if (t >= 1) { out = to; return; }
		CameraQuaternion qa = CameraQuaternionFromMatrix(from);
		CameraQuaternion qb = CameraQuaternionFromMatrix(to);
		CameraMatrixFromQuaternion(CameraQuaternionSlerp(qa, qb, t), out);
	}

	bool BeginCameraTransition(UInt8 mode, TESObjectREFR* veh, const Config& cfg,
		bool sourceFirstPerson)
	{
		if (s_cur != &s_playerSession) return false;
		s_cameraTransition = CameraTransitionState();
		if (!s_lastCameraValid || !veh) {
			Log("camera transition unavailable, using immediate handoff");
			return false;
		}
		s_cameraTransition.mode = mode;
		s_cameraTransition.active = true;
		s_cameraTransition.sourcePosition = s_lastCameraPosition;
		s_cameraTransition.sourceRotation = s_lastCameraRotation;
		//a horse climb ends in the third-person chase, there is no first-person seat to pass through
		s_cameraTransition.seatPath = mode == 1 && sourceFirstPerson && !cfg.bicycle && !cfg.livingMount;
		s_cameraTransition.duration = s_cameraTransition.seatPath ? 0.90f : 0.74f;
		//a living mount rides the native orbit, aimed by the player's look
		s_cameraTransition.carriesSource = cfg.livingMount;
		s_cameraTransition.bicycleMount = mode == 1 && cfg.bicycle && !cfg.motorcycle && !cfg.deckPropulsion
			&& cfg.riderViewModel && cfg.bicycleAnimPack;
		if (s_cameraTransition.bicycleMount) {
			if (PlayerCharacter* pc = PlayerCharacter::GetSingleton())
				s_cameraTransition.approachPosition = pc->position;
			s_cameraTransition.duration = CameraTransitionState::kBicycleMountSeconds;
		}
		if (s_cameraTransition.seatPath) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			float eyeHeight = pc ? s_lastCameraPosition.z - pc->position.z : 110.0f;
			if (eyeHeight < 75.0f) eyeHeight = 75.0f;
			else if (eyeHeight > 145.0f) eyeHeight = 145.0f;
			float yaw = veh->rotation.z + (cfg.oneBody ? 1.57079633f : 0);
			s_cameraTransition.seatPosition = veh->position;
			s_cameraTransition.seatPosition.x += sinf(yaw) * cfg.seat1stFwd;
			s_cameraTransition.seatPosition.y += cosf(yaw) * cfg.seat1stFwd;
			s_cameraTransition.seatPosition.z += cfg.seat1stZ + eyeHeight;
		}
		Log("camera transition begin %s %.2fs seat %d pov %s",
			mode == 1 ? "mount" : "dismount", s_cameraTransition.duration,
			s_cameraTransition.seatPath ? 1 : 0, sourceFirstPerson ? "1st" : "3rd");
		return true;
	}

	static NiVector3 CameraTransitionCollisionOffset(const NiVector3& desired, float progress)
	{
		if (progress <= 0.12f || progress >= 1.0f) return { 0, 0, 0 };
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return { 0, 0, 0 };
		NiVector3 focus = pc->position;
		focus.z += pc->IsThirdPerson() ? 60.0f : 105.0f;
		float dx = desired.x - focus.x;
		float dy = desired.y - focus.y;
		float dz = desired.z - focus.z;
		float distance = sqrtf(dx * dx + dy * dy + dz * dz);
		if (!std::isfinite(distance) || distance < 80.0f) return { 0, 0, 0 };
		float startOffset = 55.0f / distance;
		NiVector3 start = {
			focus.x + dx * startOffset,
			focus.y + dy * startOffset,
			focus.z + dz * startOffset
		};
		UInt32 filterInfo = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(pc, &filterInfo);
		filterInfo = (filterInfo & 0xFFFF0000) | 37;
		float fraction = 1.0f;
		UInt32 actorRefID = 0;
		if (!ProbeRay(start.x, start.y, start.z, desired.x, desired.y, desired.z,
			filterInfo, &fraction, &actorRefID) || actorRefID || fraction >= 0.98f)
			return { 0, 0, 0 };
		float rayLength = distance - 55.0f;
		float safeFraction = fraction - 12.0f / rayLength;
		if (safeFraction < 0.08f) safeFraction = 0.08f;
		NiVector3 clamped = {
			start.x + (desired.x - start.x) * safeFraction,
			start.y + (desired.y - start.y) * safeFraction,
			start.z + (desired.z - start.z) * safeFraction
		};
		return { clamped.x - desired.x, clamped.y - desired.y, clamped.z - desired.z };
	}

	static void ApplyCameraTransition(NiAVObject* camera, float dt)
	{
		if (!camera || !s_cameraTransition.active) return;
		//a held transition keeps the view where it was, so the walk up to a horse
		//never drags the third-person camera round with the player's turn
		if (s_cameraTransition.hold) {
			if (s_cameraTransition.bicycleMount) {
				if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) {
					const auto& previous = s_cameraTransition.approachPosition;
					auto& source = s_cameraTransition.sourcePosition;
					source.x += pc->position.x - previous.x;
					source.y += pc->position.y - previous.y;
					source.z += pc->position.z - previous.z;
					s_cameraTransition.approachPosition = pc->position;
				}
			}
			camera->m_transformLocal.translate = s_cameraTransition.sourcePosition;
			camera->m_transformLocal.rotate = s_cameraTransition.sourceRotation;
			return;
		}
		NiVector3 targetPosition = camera->m_transformLocal.translate;
		NiMatrix33 targetRotation(camera->m_transformLocal.rotate);
		bool waitingForPOV = s_cameraTransition.mode == 2 && s_povRestoreFrames != 0;
		if (!waitingForPOV && s_cameraTransition.targetFrames < 2) {
			s_cameraTransition.targetFrames++;
			if (s_cameraTransition.targetFrames == 2)
				s_cameraTransition.targetReady = true;
		}
		float progress = s_cameraTransition.targetReady && s_cameraTransition.duration > 0
			? s_cameraTransition.time / s_cameraTransition.duration : 0;
		if (progress > 1.0f) progress = 1.0f;
		float eased = DrivingDynamics::Smooth(progress);
		NiVector3 sourcePosition = s_cameraTransition.sourcePosition;
		NiMatrix33 sourceRotation(s_cameraTransition.sourceRotation);
		PlayerCharacter* looker = PlayerCharacter::GetSingleton();
		if (s_cameraTransition.carriesSource && s_cameraTransition.targetReady && looker) {
			//the ride camera settles on its own, only the player's look turns the source
			float lookPosition[3], lookRotation[9];
			CameraTransitionMotion::LookFrame(looker->rotation.z, looker->rotation.x,
				&looker->position.x, lookPosition, lookRotation);
			if (!s_cameraTransition.sourceCarried) {
				CameraTransitionMotion::SourceInTarget(&sourcePosition.x, sourceRotation, lookPosition,
					lookRotation, &s_cameraTransition.carriedPosition.x, s_cameraTransition.carriedRotation);
				s_cameraTransition.sourceCarried = true;
			}
			CameraTransitionMotion::CarriedSource(&s_cameraTransition.carriedPosition.x,
				s_cameraTransition.carriedRotation, lookPosition, lookRotation, &sourcePosition.x, sourceRotation);
		}
		NiVector3 desired;
		if (s_cameraTransition.seatPath) {
			constexpr float kSeatArrival = 0.42f;
			if (progress < kSeatArrival) {
				float u = DrivingDynamics::Smooth(progress / kSeatArrival);
				desired.x = s_cameraTransition.sourcePosition.x
					+ (s_cameraTransition.seatPosition.x - s_cameraTransition.sourcePosition.x) * u;
				desired.y = s_cameraTransition.sourcePosition.y
					+ (s_cameraTransition.seatPosition.y - s_cameraTransition.sourcePosition.y) * u;
				desired.z = s_cameraTransition.sourcePosition.z
					+ (s_cameraTransition.seatPosition.z - s_cameraTransition.sourcePosition.z) * u
					+ sinf(u * 3.14159265f) * 10.0f;
			}
			else {
				float u = DrivingDynamics::Smooth((progress - kSeatArrival) / (1.0f - kSeatArrival));
				desired.x = s_cameraTransition.seatPosition.x
					+ (targetPosition.x - s_cameraTransition.seatPosition.x) * u;
				desired.y = s_cameraTransition.seatPosition.y
					+ (targetPosition.y - s_cameraTransition.seatPosition.y) * u;
				desired.z = s_cameraTransition.seatPosition.z
					+ (targetPosition.z - s_cameraTransition.seatPosition.z) * u
					+ sinf(u * 3.14159265f) * 16.0f;
			}
		}
		else {
			desired.x = sourcePosition.x + (targetPosition.x - sourcePosition.x) * eased;
			desired.y = sourcePosition.y + (targetPosition.y - sourcePosition.y) * eased;
			desired.z = sourcePosition.z + (targetPosition.z - sourcePosition.z) * eased;
			float distance = sqrtf(
				(targetPosition.x - sourcePosition.x) * (targetPosition.x - sourcePosition.x)
				+ (targetPosition.y - sourcePosition.y) * (targetPosition.y - sourcePosition.y)
				+ (targetPosition.z - sourcePosition.z) * (targetPosition.z - sourcePosition.z));
			float lift = (s_cameraTransition.bicycleMount || s_cameraTransition.carriesSource) ? 0 : distance * 0.055f;
			if (lift > 22.0f) lift = 22.0f;
			desired.z += sinf(eased * 3.14159265f) * lift;
		}
		//the engine supplies the hit; a one-frame hit/miss must not teleport the cinematic view
		s_cameraTransition.collisionRequested = CameraTransitionCollisionOffset(desired, progress);
		bool exiting = s_cameraTransition.mode == 2;
		if (s_cameraTransition.collisionFrame != DrivablesFrame()) {
			s_cameraTransition.collisionFrame = DrivablesFrame();
			s_cameraTransition.collision.Update(s_cameraTransition.collisionRequested, dt);
		}
		float collisionWeight = CameraTransitionMotion::CollisionWeight(progress, exiting ? 0.30f : 0.20f);
		desired.x += s_cameraTransition.collision.offset.x * collisionWeight;
		desired.y += s_cameraTransition.collision.offset.y * collisionWeight;
		desired.z += s_cameraTransition.collision.offset.z * collisionWeight;
		camera->m_transformLocal.translate = desired;
		BlendCameraRotation(sourceRotation, targetRotation, eased, camera->m_transformLocal.rotate);
		if (s_cameraTransition.targetReady && progress >= 1.0f) {
			camera->m_transformLocal.translate = targetPosition;
			camera->m_transformLocal.rotate = targetRotation;
			s_cameraTransition.active = false;
			Log("camera transition reached live %s target",
				s_cameraTransition.mode == 1 ? "driving" : "on-foot");
		}
	}

	static bool s_requestedThirdPerson = false;
	static bool s_dialogueCamera = false;
	static void ApplyOnFootFraming();

	double __fastcall CameraRiderPrepareHook(PlayerCharacter* pc, void*)
	{
		static bool busy = false;
		if (busy) return s_originalCameraRiderPrepare ? s_originalCameraRiderPrepare(pc) : 0.0;
		busy = true;
		struct Scope {
			bool& busy;
			~Scope() { busy = false; }
		} scope{busy};
		auto continuation = RideContinuation::Capture(pc);
		SeatNodeEpoch::Begin();
		//dialogue calls updatecamera through the last frame of zoom-out
		if (s_playerSession.driving && DialogMenu::Get()) {
			ChaseOrbit::Disarm();
			if (s_camPinned && !s_dialogueCamera) {
				s_dialogueCamera = true;
				ApplyOnFootFraming();
				Log("ride camera: dialogue zoom %.1f shoulder %.1f/%.1f", *(float*)kEngine_ChaseZoom, s_savedShoulderX, s_savedShoulderZ);
			}
			return s_originalCameraRiderPrepare ? s_originalCameraRiderPrepare(pc) : 0.0;
		}
		s_dialogueCamera = false;
		//a ride pins zoom to fVanityModeWheelMin, the slowest pov zoom, so its view changes cut
		if (pc) {
			bool third = pc->byte64C != 0;
			if (third != s_requestedThirdPerson && s_playerSession.driving && !s_aiDriving) {
				*(UInt8*)kEngineCameraCut = 1;
				*(float*)kEngineCameraPitchOffset = 0;
				*(float*)kEngineCameraYawOffset = 0;
				pc->overShoulderFOV = pc->worldFOV;
			}
			s_requestedThirdPerson = third;
		}
		if (s_driving && s_cfg.bicycle && s_cfg.riderViewModel) {
			NeutralizeBicycleRiderVisual(pc);
			++s_bicycleCameraPrepareCount;
		}
		double pitch = s_originalCameraRiderPrepare ? s_originalCameraRiderPrepare(pc) : 0.0;
		if (!RideContinuation::Current(continuation)) return pitch;
		if (pc && pc == PlayerCharacter::GetSingleton() && s_playerSession.driving && !s_aiDriving
			&& !s_playerSession.transition.phase && !s_cameraTransition.active && !VATSCameraData::Get()->mode) {
			float viewYaw, viewPitch;
			if (DrivingCameraMotion::PilotView(s_playerSession.cfg, viewYaw, viewPitch)) {
				//0x94ae88 seeds camera yaw and 0x94ae99 stores this return as camera pitch
				*(float*)kEngineCameraYaw += std::remainder(viewYaw - pc->rotation.z, 6.2831853f);
				pitch += viewPitch - pc->rotation.x;
			}
		}
		if (pc && s_cameraTraceRemaining > 0 && s_playerSession.driving) {
			NiNode* root = pc->GetRefNiNode();
			NiNode* nodeA = *(NiNode**)0x11E07D0;
			NiNode* nodeB = *(NiNode**)0x11E07D4;
			const UInt8* bytes = (const UInt8*)pc;
			AppendCameraTrace("camin %u:%u rot %.4f/%.4f yaw %.4f pitch %.4f off %.4f/%.4f zoom %.1f chase %.1f flags %u/%u/%u/%u pov %u/%u sit %u nodes %.1f/%.1f pcz %.1f root %.1f/%.1f/%.1f",
				s_cameraTraceSerial, DrivablesFrame(), pc->rotation.x, pc->rotation.z, *(float*)kEngineCameraYaw, (float)pitch,
				*(float*)kEngineCameraPitchOffset, *(float*)kEngineCameraYawOffset, *(float*)0x11E0B5C, *(float*)0x11E0768,
				*(UInt8*)kEngineVanityActive, *(UInt8*)kEngineAutoVanity, *(UInt8*)kEngineOrbitLook, *(UInt8*)0x11E07C3,
				bytes[0x64A], bytes[0x64C], pc->GetSitSleepState(),
				nodeA ? nodeA->m_transformWorld.translate.z : 0.0f, nodeB ? nodeB->m_transformWorld.translate.z : 0.0f, pc->position.z,
				root ? root->m_transformWorld.translate.x - pc->position.x : 0.0f, root ? root->m_transformWorld.translate.y - pc->position.y : 0.0f,
				root ? root->m_transformWorld.translate.z - pc->position.z : 0.0f);
		}
		return pitch;
	}

	static UInt32 s_missileProbeFrame = ~0u;
	static NiVector3 s_missileProbePosition{ 0, 0, 0 };
	static bool s_missileProbeValid = false;

	static NiVector3 ClipMissileView(const NiVector3& start, const NiVector3& end, UInt32 filter)
	{
		float dx = end.x - start.x, dy = end.y - start.y, dz = end.z - start.z;
		float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!std::isfinite(distance) || distance < 1) return end;
		float fraction = 1;
		if (!ProbeRay(start.x, start.y, start.z, end.x, end.y, end.z, filter,
			&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, false)) return end;
		if (!std::isfinite(fraction)) return start;
		fraction = std::clamp(fraction - 12.0f / distance, 0.0f, 1.0f);
		return { start.x + dx * fraction, start.y + dy * fraction, start.z + dz * fraction };
	}

	enum class Shot {
		Missile,
		Flyby,
		Beam,
		Loop,
		Train
	};

	static bool ApplyShotCamera(NiAVObject* camera, Shot shot, NiTransform& baseline, NiTransform& applied)
	{
		NiVector3 position, target;
		float weight = 0;
		bool view = shot == Shot::Flyby ? Racing::FlybyView(position, target, weight)
			: shot == Shot::Beam        ? BeamStation::CameraView(position, target, weight)
			: shot == Shot::Loop        ? LoopCamera::View(position, target, weight)
#if DRIVABLES_RAIL
			: shot == Shot::Train ? TrainCab::CameraView(position, target, weight)
#endif
								  : MissileCamera::View(position, target, weight);
		if (!camera || !view || weight <= 0) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		baseline = camera->m_transformLocal;
		baseline.scale = camera->m_transformLocal.scale;
		NiVector3 baseWorld = baseline.translate;
		if (camera->m_parent) {
			const NiTransform& parent = camera->m_parent->m_transformWorld;
			if (!std::isfinite(parent.scale) || parent.scale <= 0.0001f) return false;
			baseWorld.SetPS((parent.rotate * baseline.translate.PS())
				* _mm_set_ps1(parent.scale) + parent.translate.PS());
		}
		if (!std::isfinite(baseWorld.x) || !std::isfinite(baseWorld.y) || !std::isfinite(baseWorld.z)) return false;
		if (s_missileProbeFrame != DrivablesFrame()) {
			s_missileProbeFrame = DrivablesFrame();
			if (shot == Shot::Train) {
				//train exterior camera orbits outside a 35m consist; raycasting from inside the hull clips our own cars
				s_missileProbePosition = position;
				s_missileProbeValid = true;
			} else {
				UInt32 filter = 0;
				((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(pc, &filter);
				filter = (filter & 0xFFFF0000) | 37;
				position = ClipMissileView(target, position, filter);
				float gapX = position.x - target.x, gapY = position.y - target.y, gapZ = position.z - target.z;
				if (gapX * gapX + gapY * gapY + gapZ * gapZ < 16 && s_missileProbeValid)
					position = s_missileProbePosition;
				s_missileProbePosition = {baseWorld.x + (position.x - baseWorld.x) * weight,
					baseWorld.y + (position.y - baseWorld.y) * weight,
					baseWorld.z + (position.z - baseWorld.z) * weight};
				if (weight < 0.999f)
					s_missileProbePosition = ClipMissileView(baseWorld, s_missileProbePosition, filter);
				s_missileProbeValid = true;
			}
		}
		position = s_missileProbePosition;
		float dx = target.x - position.x, dy = target.y - position.y, dz = target.z - position.z;
		float flat = std::hypot(dx, dy);
		if (!std::isfinite(flat) || !std::isfinite(dz) || flat * flat + dz * dz < 0.01f) return false;
		float yaw = std::atan2(dx, dy), pitch = -std::atan2(dz, flat);
		NiMatrix33 yawRotation, pitchRotation, worldRotation, localRotation;
		ThisCall(kAddr_MatrixFromEuler, &yawRotation, 0.0f, 0.0f, yaw);
		ThisCall(kAddr_MatrixFromEuler, &pitchRotation, pitch, 0.0f, 0.0f);
		ThisCall(kAddr_MatrixMultiply, &yawRotation, &worldRotation, &pitchRotation);
		if (camera->m_parent) {
			NiTransform inverse;
			camera->m_parent->m_transformWorld.GetInverse(inverse);
			camera->m_transformLocal.translate.SetPS((inverse.rotate * position.PS())
				* _mm_set_ps1(inverse.scale) + inverse.translate.PS());
			ThisCall(kAddr_MatrixMultiply, &inverse.rotate, &localRotation, &worldRotation);
		}
		else {
			camera->m_transformLocal.translate = position;
			localRotation = worldRotation;
		}
		if (shot == Shot::Train && weight >= 0.999f)
			camera->m_transformLocal.rotate = localRotation;
		else
			BlendCameraRotation(baseline.rotate, localRotation, weight, camera->m_transformLocal.rotate);
		applied = camera->m_transformLocal;
		applied.scale = camera->m_transformLocal.scale;
		return true;
	}

	static bool PrepareBicycleBody(PlayerCharacter* pc, bool thirdPerson, bool prepared)
	{
		bool bicycleVisualApplied = s_cfg.riderViewModel && s_bicycleRiderWorldValid
			&& (!thirdPerson || prepared)
			&& ApplyBicycleRiderVisual(pc);
		//motorcycle bars move away from the authored straight-ahead hand pose
		//free-body acrobat clips own the limbs, pins would fight every keyed pose
		bool riderFreeBody = CycleAnim::FreeBody();
		if (bicycleVisualApplied && !riderFreeBody && s_cfg.motorcycle)
			ApplyBicyclePedalPose(pc);
		else if (s_cfg.motorcycle)
			NoteMotorcycleDabSkipped(!bicycleVisualApplied ? "released, rider visual not applied this frame" : "released, free body clip owns the limbs");
		if (bicycleVisualApplied && !riderFreeBody
			&& (!thirdPerson || CycleAnim::Active() || s_cfg.motorcycle))
			ApplyBicycleGripPose(pc);
		if (bicycleVisualApplied) {
			//bob before the leg solve so planted feet turn it into knee flex
			ApplyRiderAmbientMotion(pc);
			if (!riderFreeBody && !s_cfg.motorcycle) ApplyBicyclePedalPose(pc);
			HorseGunPose::Apply(pc);
		}
		return bicycleVisualApplied;
	}

	static bool RiderHeadView(PlayerCharacter* pc)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return s_cur == &s_playerSession && s_driving && !s_aiDriving && !s_cfg.livingMount
			&& pc && !pc->IsThirdPerson() && !pc->GetDead()
			//only a bicycle's rider body comes from its viewmodel, seated rides always pose theirs
			&& (s_cfg.riderViewModel || !s_cfg.bicycle)
			&& !s_playerSession.transition.phase && !s_mountPhase && !s_cameraTransition.active
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !VATSCameraData::Get()->mode && !ThermalView::Active() && !MissileCamera::Active()
			&& !BeamStation::CameraActive();
	}

	static bool HorseCameraLocalPosition(NiAVObject* node, const NiVector3& world, NiVector3& local)
	{
		if (!node) return false;
		local = world;
		if (node->m_parent) {
			NiTransform& parent = node->m_parent->m_transformWorld;
			if (!std::isfinite(parent.scale) || std::fabs(parent.scale) <= 0.0001f) return false;
			NiTransform inverse;
			parent.GetInverse(inverse);
			local.SetPS((inverse.rotate * world.PS()) * _mm_set_ps1(inverse.scale) + inverse.translate.PS());
		}
		return std::isfinite(local.x) && std::isfinite(local.y) && std::isfinite(local.z);
	}

	//game units, a skeleton this close to the eye is left as it stands
	constexpr float kArmsAligned = 0.05f;

	float AlignFirstPersonArms(PlayerCharacter* pc, const NiVector3& eye)
	{
		NiNode* root = pc ? pc->node1stPerson : nullptr;
		if (!root) return 0;
		static NiFixedString cameraName = NiFixedString::Intern("Camera1st");
		NiAVObject* marker = root->GetObjectByName(&cameraName);
		if (!marker) return 0;
		NiVector3 carried(eye.PS() - marker->m_transformWorld.translate.PS());
		float distance = sqrtf(carried.x * carried.x + carried.y * carried.y + carried.z * carried.z);
		if (!std::isfinite(distance) || distance < kArmsAligned) return 0;
		NiVector3 target(root->m_transformWorld.translate.PS() + carried.PS());
		NiVector3 local;
		if (!HorseCameraLocalPosition(root, target, local)) return 0;
		NiVector3 baseline = root->m_transformLocal.translate;
		root->m_transformLocal.translate = local;
		UpdateSceneObject((UInt8*)root);
		//the aligned world pose stands until the skeleton's next update, the translation never feeds it
		if (root->m_transformLocal.translate.x == local.x && root->m_transformLocal.translate.y == local.y
			&& root->m_transformLocal.translate.z == local.z)
			root->m_transformLocal.translate = baseline;
		return distance;
	}

	static void AlignHorseFirstPersonArms(PlayerCharacter* pc, NiAVObject* camera)
	{
		NiNode* root = pc ? pc->node1stPerson : nullptr;
		if (!root || !camera || root == camera) return;
		static NiFixedString cameraName = NiFixedString::Intern("Camera1st");
		if (root->GetObjectByName(&cameraName) == camera) return;
		AlignFirstPersonArms(pc, camera->m_transformWorld.translate);
	}

	//the menu freezes the first-person root where it stands, so the aligned pose has to stay
	static void HoldFirstPersonArms(PlayerCharacter* pc, NiAVObject* camera)
	{
		NiNode* root = pc ? pc->node1stPerson : nullptr;
		if (!root || !camera || root == camera) return;
		static NiFixedString cameraName = NiFixedString::Intern("Camera1st");
		NiAVObject* marker = root->GetObjectByName(&cameraName);
		if (!marker || marker == camera) return;
		NiVector3 target(root->m_transformWorld.translate.PS()
			+ camera->m_transformWorld.translate.PS() - marker->m_transformWorld.translate.PS());
		NiVector3 local;
		if (!HorseCameraLocalPosition(root, target, local)) return;
		root->m_transformLocal.translate = local;
		UpdateSceneObject((UInt8*)root);
	}

	static bool s_pipBoyCameraLogged = false;

	static void PipBoyCameraTrace(PlayerCharacter* pc, NiAVObject* camera, const NiVector3& eye)
	{
		if (s_pipBoyCameraLogged) return;
		s_pipBoyCameraLogged = true;
		NiNode* root = pc->node1stPerson;
		static NiFixedString cameraName = NiFixedString::Intern("Camera1st");
		NiAVObject* marker = root ? root->GetObjectByName(&cameraName) : nullptr;
		const NiVector3& engine = camera->m_transformLocal.translate;
		Log("pipboy camera: engine %.1f/%.1f/%.1f eye %.1f/%.1f/%.1f actor %.1f/%.1f/%.1f marker %.1f/%.1f/%.1f root z %.1f",
			engine.x, engine.y, engine.z, eye.x, eye.y, eye.z,
			pc->position.x, pc->position.y, pc->position.z,
			marker ? marker->m_transformWorld.translate.x : 0, marker ? marker->m_transformWorld.translate.y : 0,
			marker ? marker->m_transformWorld.translate.z : 0, root ? root->m_transformWorld.translate.z : 0);
	}

	int __fastcall CameraUpdateHook(void* cameraNode, void*, void* updateData)
	{
		if (!s_originalCameraUpdate) return 0;
		++s_cameraFinalCalls;
		static bool busy = false;
		if (busy) return s_originalCameraUpdate(cameraNode, updateData);
		busy = true;
		struct Scope { bool& busy; ~Scope() { busy = false; } } scope{ busy };
		auto continuation = RideContinuation::Capture(PlayerCharacter::GetSingleton());
		CameraLookDiagnostics::Camera(CameraLookDiagnostics::Stage::CameraBefore, (NiAVObject*)cameraNode);
		SeatNodeEpoch::Begin();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		bool tracePip = PipBoyPoseTrace::Camera(s_playerSession.driving && ui ? ui->pipBoyMode : 0, s_playerSession.vehRefID);
		if (s_playerSession.driving && ui && ui->pipBoyMode) {
			RiderFirstPerson::Reset();
			DrivingCameraClearance::Reset();
			DrivingCameraHandoff::Reset();
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			NiVector3 eye, local;
			bool eyeCamera = false;
			if (pc) {
				if (NiNode* body = pc->GetRefNiNode()) body->SetHidden(true);
				if (pc->node1stPerson) pc->node1stPerson->SetHidden(false);
				//the engine parks the pip-boy camera at the first-person skeleton's Camera1st, and that
				//skeleton stands at the actor rather than the seat, the view comes from the drawn body's eye
				eyeCamera = RiderFirstPerson::BodyEyePosition(pc, eye)
					&& HorseCameraLocalPosition((NiAVObject*)cameraNode, eye, local);
				if (eyeCamera) {
					PipBoyCameraTrace(pc, (NiAVObject*)cameraNode, eye);
					((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
				}
			}
			int result = s_originalCameraUpdate(cameraNode, updateData);
			if (tracePip) PipBoyPoseTrace::Sample("native-camera", s_playerSession.vehRefID);
			if (eyeCamera) HoldFirstPersonArms(pc, (NiAVObject*)cameraNode);
			if (tracePip) PipBoyPoseTrace::Sample("held-arms", s_playerSession.vehRefID);
			return result;
		}
		s_pipBoyCameraLogged = false;
		bool mountedDialogue = s_playerSession.driving && DialogMenu::Get();
		bool shotAllowed = s_playerSession.driving && !s_aiDriving && !mountedDialogue
			&& !VATSCameraData::Get()->mode && !s_cameraTransition.active
			&& !DrivingCameraMotion::Read().director.active && DrivingCameraMotion::Read().director.weight < 0.001f;
		bool missileCamera = shotAllowed && IsVtolAircraft(s_playerSession.cfg) && MissileCamera::Active();
		bool beamCamera = shotAllowed && !missileCamera && IsVtolAircraft(s_playerSession.cfg) && BeamStation::CameraActive();
		NiVector3 flybyPosition, flybyTarget;
		float flybyWeight = 0;
		PlayerCharacter* shotPlayer = PlayerCharacter::GetSingleton();
		bool flybyCamera = shotAllowed && !missileCamera && !beamCamera && !s_playerSession.transition.phase && !s_mountPhase
			&& shotPlayer && shotPlayer->IsThirdPerson() && Racing::FlybyView(flybyPosition, flybyTarget, flybyWeight);
		NiVector3 loopPosition, loopTarget;
		float loopWeight = 0;
		bool loopCamera = shotAllowed && !missileCamera && !beamCamera && !flybyCamera
			&& !s_playerSession.transition.phase && !s_mountPhase && shotPlayer && shotPlayer->IsThirdPerson()
			&& LoopCamera::View(loopPosition, loopTarget, loopWeight);
#if DRIVABLES_RAIL
		bool trainCamera = !s_playerSession.driving && !VATSCameraData::Get()->mode
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode && TrainCab::ExteriorCameraActive();
#else
		constexpr bool trainCamera = false;
#endif
		bool shotCamera = missileCamera || flybyCamera || beamCamera || loopCamera || trainCamera;
		if (!shotCamera) {
			s_missileProbeFrame = ~0u;
			s_missileProbeValid = false;
		}
		BeginRiderPoseFrame();
		float cameraDt = *(float*)0x11F63A0;
		if (cameraDt <= 0 || cameraDt > 0.2f) cameraDt = 1.0f / 60.0f;
		bool traceCamera = s_cameraTraceRemaining > 0 && !s_aiDriving && cameraNode;
		NiVector3 traceLocalIn = {};
		NiVector3 traceWorldIn = {};
		if (traceCamera) {
			NiAVObject* camera = (NiAVObject*)cameraNode;
			traceLocalIn = camera->m_transformLocal.translate;
			traceWorldIn = camera->m_transformWorld.translate;
		}
		PlayerCharacter* bicyclePC = nullptr;
		bool bicycleThirdPerson = false;
		NiNode* riderNode = nullptr;
		bool logCamera = false;
		NiVector3 cameraLocalIn = {};
		NiVector3 cameraWorldIn = {};
		NiVector3 riderLocalIn = {};
		NiVector3 riderWorldIn = {};
		if (s_driving && s_cfg.bicycle) {
			bicyclePC = PlayerCharacter::GetSingleton();
			bicycleThirdPerson = bicyclePC && bicyclePC->IsThirdPerson();
			if (s_cfg.riderViewModel) {
				if (bicyclePC && !bicycleThirdPerson)
					NeutralizeBicycleRiderVisual(bicyclePC);
				riderNode = bicyclePC ? bicyclePC->GetRefNiNode() : nullptr;
				SInt32 pov = bicycleThirdPerson ? 1 : 0;
				bool changed = pov != s_bicycleCameraPOV;
				if (changed) {
					Log("bicycle camera pov %s", bicycleThirdPerson ? "3rd" : "1st");
					s_bicycleCameraPOV = pov;
				}
				if (++s_bicycleCameraLogFrames >= 60 || changed) {
					s_bicycleCameraLogFrames = 0;
					logCamera = true;
					if (cameraNode) {
						cameraLocalIn = ((NiAVObject*)cameraNode)->m_transformLocal.translate;
						cameraWorldIn = ((NiAVObject*)cameraNode)->m_transformWorld.translate;
					}
					if (riderNode) {
						riderLocalIn = riderNode->m_transformLocal.translate;
						riderWorldIn = riderNode->m_transformWorld.translate;
					}
				}
			}
		}
		if (s_driving && !mountedDialogue && !shotCamera && s_impactShakeTime > 0 && s_impactShakeDuration > 0.01f && cameraNode) {
			float elapsed = s_impactShakeDuration - s_impactShakeTime;
			float envelope = s_impactShakeTime / s_impactShakeDuration;
			envelope *= envelope;
			float phase = elapsed * 36.0f;
			float amplitude = 0.055f * s_impactShakeMult * envelope;
			float pitch = cosf(phase) * amplitude * s_impactShakePitch;
			float yaw = sinf(phase * 0.73f + 0.8f) * amplitude * 0.22f;
			float roll = (sinf(phase * 1.27f + 0.6f) * 0.28f + s_impactShakeRoll * 0.35f) * amplitude;
			float impactMatrix[9];
			((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(impactMatrix, pitch, yaw, roll);
			float* rotation = (float*)((UInt8*)cameraNode + 0x34);
			//the multiply reads rows the output overwrites, aliasing out with this
			//degenerates the camera basis and the view renders black for the shake
			float shaken[9];
			((void(__thiscall*)(float*, float*, float*))kAddr_MatrixMultiply)(rotation, shaken, impactMatrix);
			memcpy(rotation, shaken, sizeof(shaken));
			if (!s_impactShakeApplied) {
				s_impactShakeApplied = true;
				Log("evt: CAMSHAKE final %.2f/%.2f", s_impactShakeMult, s_impactShakeDuration);
			}
		}
		if (s_driving && !mountedDialogue && !shotCamera && fabsf(DrivingCameraMotion::Read().roll) > 0.05f && cameraNode) {
			PlayerCharacter* rollPC = bicyclePC ? bicyclePC : PlayerCharacter::GetSingleton();
			if (rollPC && rollPC->IsThirdPerson()) {
				float angle = DrivingCameraMotion::Read().roll * 0.0174533f;
				float rc = cosf(angle), rs = sinf(angle);
				//roll about the view axis, column 1 of the camera basis
				float rollMatrix[9] = { rc, 0, -rs, 0, 1.0f, 0, rs, 0, rc };
				float* rotation = (float*)((UInt8*)cameraNode + 0x34);
				float rolled[9];
				((void(__thiscall*)(float*, float*, float*))kAddr_MatrixMultiply)(rotation, rolled, rollMatrix);
				memcpy(rotation, rolled, sizeof(rolled));
			}
		}
		if (s_driving && !mountedDialogue && !shotCamera && DrivingCameraMotion::Read().director.weight > 0.001f && !s_cameraTransition.active && cameraNode) {
			PlayerCharacter* dirPC = PlayerCharacter::GetSingleton();
			if (dirPC && dirPC->IsThirdPerson()) {
				NiAVObject* cam = (NiAVObject*)cameraNode;
				float cy = cosf(DrivingCameraMotion::Read().director.yaw), sy = sinf(DrivingCameraMotion::Read().director.yaw);
				float cp = cosf(DrivingCameraMotion::Read().director.pitch), sp = sinf(DrivingCameraMotion::Read().director.pitch);
				//local rot = Rz(yaw)*Rx(pitch), forward is column 1
				NiMatrix33 lookRot;
				float* l = lookRot;
				l[0] = cy;	l[1] = sy * cp;	l[2] = sy * sp;
				l[3] = -sy;	l[4] = cy * cp;	l[5] = cy * sp;
				l[6] = 0;	l[7] = -sp;		l[8] = cp;
				NiMatrix33 engineRot(cam->m_transformLocal.rotate);
				BlendCameraRotation(engineRot, lookRot, DrivingCameraMotion::Read().director.weight, cam->m_transformLocal.rotate);
				cam->m_transformLocal.translate.x += (DrivingCameraMotion::Read().director.hold.x - cam->m_transformLocal.translate.x) * DrivingCameraMotion::Read().director.weight;
				cam->m_transformLocal.translate.y += (DrivingCameraMotion::Read().director.hold.y - cam->m_transformLocal.translate.y) * DrivingCameraMotion::Read().director.weight;
				cam->m_transformLocal.translate.z += (DrivingCameraMotion::Read().director.hold.z - cam->m_transformLocal.translate.z) * DrivingCameraMotion::Read().director.weight;
			}
		}
		bool bicycleBodyPrepared = false, seatedBodyPrepared = false, riderHeadCamera = false;
		PlayerCharacter* riderPC = PlayerCharacter::GetSingleton();
		NiNode* cameraRiderRoot = riderPC ? riderPC->GetRefNiNode() : nullptr;
		bool headView = cameraNode && !mountedDialogue && RiderHeadView(riderPC);
		TESObjectREFR* viewVehicle = headView ? ResolveVehicleRef() : nullptr;
		//an authored periscope or gunner sight takes first person ahead of the head eye
		SightView::Mode sight = SightView::Update(headView, riderPC, (NiAVObject*)cameraNode,
			viewVehicle, s_cfg, s_heading, RideControls::Held(RideControls::Action::Aim));
		if (headView && sight == SightView::Mode::None) {
			if (s_cfg.bicycle)
				bicycleBodyPrepared = PrepareBicycleBody(riderPC, false, true);
			else if (s_seatedRiderActive && SeatedRiderPoseReady()
				&& CurrentDriverActor() == (Actor*)riderPC) {
				seatedBodyPrepared = ApplySeatedRiderVisual(riderPC);
				if (seatedBodyPrepared) {
					ApplyDriverFootrestPose(riderPC);
					if (HorseGunPose::OwnsRightArm()) HorseGunPose::Apply(riderPC);
				}
			}
			NiVector3 eye, local;
			if ((bicycleBodyPrepared || seatedBodyPrepared)
				&& RiderFirstPerson::CameraPosition(riderPC, eye)
				&& HorseCameraLocalPosition((NiAVObject*)cameraNode, eye, local)) {
				((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
				riderHeadCamera = true;
			}
		}
		RiderFirstPerson::Apply(riderPC, riderHeadCamera);
		SeatedPoseTrace::Update(riderPC, riderHeadCamera && seatedBodyPrepared);
		static bool wasRiderHeadCamera = false;
		if (riderHeadCamera != wasRiderHeadCamera) {
			wasRiderHeadCamera = riderHeadCamera;
			Log("rider camera: seated eye anchor %s", riderHeadCamera ? "active" : "released");
		}
		//diagnostic: which gate keeps a first-person ride off the head eye
		if (riderPC && s_playerSession.driving && !s_aiDriving && !riderPC->IsThirdPerson()) {
			NiVector3 gateEye;
			UInt32 gates = (RiderHeadView(riderPC) ? 1u : 0u) | (s_cfg.bicycle ? 2u : 0u)
				| (s_seatedRiderActive ? 4u : 0u) | (SeatedRiderPoseReady() ? 8u : 0u)
				| (CurrentDriverActor() == (Actor*)riderPC ? 16u : 0u)
				| (bicycleBodyPrepared || seatedBodyPrepared ? 32u : 0u)
				| (RiderFirstPerson::CameraPosition(riderPC, gateEye) ? 64u : 0u) | (riderHeadCamera ? 128u : 0u);
			static UInt32 s_lastGates = ~0u, s_lastGateVehicle = 0;
			if (gates != s_lastGates || s_playerSession.vehRefID != s_lastGateVehicle) {
				s_lastGates = gates;
				s_lastGateVehicle = s_playerSession.vehRefID;
				Log("rider camera: head gates veh %08X view %u bicycle %u seated %u pose %u driver %u body %u eye %u anchored %u standing %u",
					s_playerSession.vehRefID, gates & 1, (gates >> 1) & 1, (gates >> 2) & 1, (gates >> 3) & 1,
					(gates >> 4) & 1, (gates >> 5) & 1, (gates >> 6) & 1, (gates >> 7) & 1, s_cfg.standingRider ? 1u : 0u);
			}
		}
		PlayerCharacter* horsePC = s_driving && !s_aiDriving && s_cfg.livingMount
			? PlayerCharacter::GetSingleton() : nullptr;
		bool horseFirstPerson = horsePC && !mountedDialogue && !horsePC->IsThirdPerson();
		bool horseVisualPrepared = false;
		bool horseHeadCamera = false;
		if (horseFirstPerson && cameraNode && s_cfg.riderViewModel && !VATSCameraData::Get()->mode) {
			TESObjectREFR* horse = ResolveVehicleRef();
			if (horse && horse->IsActor())
				SyncVehicleNode((Actor*)horse, LivingMount::VisualYaw(horse->rotation.z, s_cfg.mountVisualYaw));
			if (HorseMount::Active()) {
				//publish this frame's mounted head before the engine updates the render camera.
				HorseMount::ApplyVisual(horsePC);
				horseVisualPrepared = true;
				NiVector3 head, local;
				if (HorseMount::FirstPersonCameraPosition(horsePC, head)
					&& HorseCameraLocalPosition((NiAVObject*)cameraNode, head, local)) {
					((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
					horseHeadCamera = true;
				}
			}
		}
		static bool wasHorseHeadCamera = false;
		if (horseHeadCamera != wasHorseHeadCamera) {
			wasHorseHeadCamera = horseHeadCamera;
			Log("horse camera: mounted eye anchor %s", horseHeadCamera ? "active" : "released");
		}
		if (cameraNode && !mountedDialogue && !riderHeadCamera && s_driving && !s_aiDriving
			&& (HasExposedRider(s_cfg) || SeatsOpenCabDriver(s_cfg) || s_cur->riderSeat.bodySeat)
			&& !s_cfg.livingMount && !PlayerCharacter::GetSingleton()->IsThirdPerson()
			&& !VATSCameraData::Get()->mode) {
			//the capsule follows the body; retain the authored first-person eye anchor
			NiAVObject* camera = (NiAVObject*)cameraNode;
			NiVector3 offset = s_cur->riderSeat.cameraOffset;
			if (camera->m_parent) {
				NiTransform& parent = camera->m_parent->m_transformWorld;
				if (std::isfinite(parent.scale) && std::fabs(parent.scale) > 0.0001f) {
					NiTransform inverse;
					parent.GetInverse(inverse);
					offset.SetPS((inverse.rotate * offset.PS()) * _mm_set_ps1(inverse.scale));
				}
				else offset = {};
			}
			camera->m_transformLocal.translate.x += offset.x;
			camera->m_transformLocal.translate.y += offset.y;
			camera->m_transformLocal.translate.z += offset.z;
		}
		if (cameraNode && horseFirstPerson && !horseHeadCamera) {
			//the fallback eye offset was authored from the high seat
			((NiAVObject*)cameraNode)->m_transformLocal.translate.z += s_cfg.seat1stCameraZOffset + s_cur->mountSeat.firstPersonLift;
		} else if (cameraNode && !mountedDialogue && bicyclePC && !bicycleThirdPerson && !riderHeadCamera)
			((NiAVObject*)cameraNode)->m_transformLocal.translate.z += s_cfg.seat1stCameraZOffset;
		if (!mountedDialogue) ApplyCameraTransition((NiAVObject*)cameraNode, cameraDt);
		//a passenger's body is pinned to its seat for this view, its first-person view sits at that body's eye
		bool seatEyeCamera = false;
		if (cameraNode && !s_playerSession.driving && PlayerSeat::Vehicle()) {
			NiVector3 eye, local;
			bool eyeView = ui && ui->currentMode == 1 && !ui->pipBoyMode && !VATSCameraData::Get()->mode;
			if (PlayerSeat::Eye(riderPC, eye) && eyeView
				&& HorseCameraLocalPosition((NiAVObject*)cameraNode, eye, local)) {
				((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
				seatEyeCamera = true;
			}
		}
		static bool wasSeatEyeCamera = false;
		if (seatEyeCamera != wasSeatEyeCamera) {
			wasSeatEyeCamera = seatEyeCamera;
			Log("player seat: seated eye anchor %s", seatEyeCamera ? "active" : "released");
		}
		//bolt locomotive cab interior FP view directly to the rendered cab node so camera and dashboard never jitter out of phase
		bool trainCabEyeCamera = false;
#if DRIVABLES_RAIL
		if (cameraNode && !s_playerSession.driving && !PlayerSeat::Vehicle() && !shotCamera
			&& !ThermalView::Active() && !VATSCameraData::Get()->mode
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& riderPC && TrainCab::Active() && TrainCab::CameraMode() == 0) {
			NiVector3 eye, local;
			if (TrainCab::CabEyeWorld(eye) && HorseCameraLocalPosition((NiAVObject*)cameraNode, eye, local)) {
				((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
				trainCabEyeCamera = true;
			}
		}
		if (cameraNode && !s_playerSession.driving && !PlayerSeat::Vehicle() && !shotCamera
			&& !ThermalView::Active() && !VATSCameraData::Get()->mode
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& riderPC && TrainHandcar::Riding()) {
			TrainHandcar::ApplyRiderPose(riderPC);
			if (!riderPC->IsThirdPerson()) {
				NiVector3 eye, local;
				if (TrainHandcar::RiderEyeWorld(eye) && HorseCameraLocalPosition((NiAVObject*)cameraNode, eye, local)) {
					((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
					trainCabEyeCamera = true;
				}
			} else {
				TrainHandcar::StabilizeThirdPersonCamera(riderPC, (NiAVObject*)cameraNode);
			}
		}
#endif
		bool wingsuitFirstPerson = false;
		NiMatrix33 wingsuitCamBase;
		float wingsuitCamRolled[9];
		bool restoreWingsuitRoll = false;
		if (cameraNode && !s_playerSession.driving && !PlayerSeat::Vehicle()
			&& !shotCamera && !ThermalView::Active()
			&& WingsuitRuntime::FirstPersonView(riderPC)) {
			WingsuitRuntime::PrepareFirstPersonBody(riderPC);
			NiVector3 eye, local;
			float camRoll = 0.0f;
			if (WingsuitRuntime::FirstPersonCamera(riderPC, eye, camRoll)
				&& HorseCameraLocalPosition((NiAVObject*)cameraNode, eye, local)) {
				((NiAVObject*)cameraNode)->m_transformLocal.translate = local;
				wingsuitFirstPerson = true;
				if (std::fabs(camRoll) > 0.001f) {
					float rc = std::cos(camRoll), rs = std::sin(camRoll);
					//roll about the view axis, column 1 of the camera basis
					float rollMatrix[9] = {rc, 0.0f, -rs, 0.0f, 1.0f, 0.0f, rs, 0.0f, rc};
					NiMatrix33& rotation = ((NiAVObject*)cameraNode)->m_transformLocal.rotate;
					((void(__thiscall*)(float*, float*, float*))kAddr_MatrixMultiply)(
						&rotation.cr[0][0], wingsuitCamRolled, rollMatrix);
					wingsuitCamBase = rotation;
					memcpy(&rotation.cr[0][0], wingsuitCamRolled, sizeof(wingsuitCamRolled));
					restoreWingsuitRoll = true;
				}
			}
		} else if (WingsuitRuntime::HasFirstPersonOverride()) {
			WingsuitRuntime::EndFirstPersonView(riderPC);
		}
		NiMatrix33 rotorBase;
		float rotorShaken[9];
		bool restoreRotor = false;
		if (s_playerSession.driving && !mountedDialogue && UsesRotorcraftPresentation(s_playerSession.cfg)
			&& !s_playerSession.transition.phase && !s_cameraTransition.active
			&& !ThermalView::Active() && !shotCamera && cameraNode) {
			RotorDynamics::Output rotor = Rotorcraft::Get(s_playerSession.vehRefID);
			rotor.vibration += RotorcraftDamage::Evaluate(s_playerSession.engineDemand.healthFraction,
				s_playerSession.rotorDamageTime, rotor.speed, true,
				s_playerSession.vehRefID).vibration;
			rotor.vibration *= CameraMotionPolicy::RoadShakeScale(s_playerSession.cfg.cameraMotion,
				s_playerSession.cfg.cameraRoadShakeEnabled);
			if (rotor.vibration > 0) {
				float vibration[9];
				((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(vibration,
					std::sin(rotor.angle * 2.0f) * rotor.vibration, 0,
					std::cos(rotor.angle * 2.0f) * rotor.vibration * 0.35f);
				NiMatrix33& rotation = ((NiAVObject*)cameraNode)->m_transformLocal.rotate;
				((void(__thiscall*)(float*, float*, float*))kAddr_MatrixMultiply)(
					&rotation.cr[0][0], rotorShaken, vibration);
				rotorBase = rotation;
				memcpy(&rotation.cr[0][0], rotorShaken, sizeof(rotorShaken));
				restoreRotor = true;
			}
		}
		NiTransform missileBaseline, missileApplied;
		bool restoreMissile = shotCamera
			&& ApplyShotCamera((NiAVObject*)cameraNode, missileCamera ? Shot::Missile : flybyCamera ? Shot::Flyby
					: loopCamera                                                                    ? Shot::Loop
					: trainCamera                                                                   ? Shot::Train
																									: Shot::Beam,
				missileBaseline, missileApplied);
		PlayerCharacter* clearancePlayer = PlayerCharacter::GetSingleton();
		bool horseStepDown = s_playerSession.cfg.livingMount && s_cur == &s_playerSession
			&& (s_mountPhase == 6 || s_mountPhase == 2);
		bool chaseCamera = s_playerSession.driving && !s_aiDriving && !mountedDialogue && cameraNode
			&& clearancePlayer && clearancePlayer->IsThirdPerson()
			&& ((!s_playerSession.transition.phase && !s_mountPhase) || horseStepDown) && !s_cameraTransition.active
			&& !shotCamera && !ThermalView::Active()
			&& !DrivingCameraMotion::Read().director.active && DrivingCameraMotion::Read().director.weight < .001f;
		bool nativeCamera = chaseCamera && VATSCameraData::Get()->mode;
		bool ordinaryCamera = chaseCamera && !nativeCamera;
		bool bicycleHandoff = !mountedDialogue && s_cameraTransition.bicycleMount && s_playerSession.transition.phase == 1
			&& s_playerSession.driving && !s_aiDriving && cameraNode && clearancePlayer && clearancePlayer->IsThirdPerson()
			&& !VATSCameraData::Get()->mode && !shotCamera && !ThermalView::Active()
			&& !DrivingCameraMotion::Read().director.active && DrivingCameraMotion::Read().director.weight < .001f;
		bool horseExitCamera = DrivingCameraHandoff::HorseExitActive() && !s_playerSession.driving && !PlayerSeat::Vehicle()
			&& clearancePlayer && clearancePlayer->IsThirdPerson() && clearancePlayer->byte64C && !clearancePlayer->GetDead()
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode && !VATSCameraData::Get()->mode && !s_cameraTransition.active;
		if (!chaseCamera && !horseExitCamera) DrivingCameraHandoff::Reset();
		UInt32 cameraTraceFlags = (s_cameraTransition.active ? CameraLookDiagnostics::Transition : 0u)
			| (shotCamera ? CameraLookDiagnostics::Shot : 0u)
			| (riderHeadCamera ? CameraLookDiagnostics::HeadEye : 0u)
			| (ordinaryCamera ? CameraLookDiagnostics::Clearance : 0u)
			| (VATSCameraData::Get()->mode ? CameraLookDiagnostics::Vats : 0u)
			| (ThermalView::Active() ? CameraLookDiagnostics::Thermal : 0u)
			| (DrivingCameraMotion::Read().director.active || DrivingCameraMotion::Read().director.weight >= .001f ? CameraLookDiagnostics::Director : 0u)
			| (s_playerSession.transition.phase ? CameraLookDiagnostics::RideTransition : 0u)
			| (s_mountPhase ? CameraLookDiagnostics::Mount : 0u)
			| (loopCamera ? CameraLookDiagnostics::LoopShot : 0u)
			| (flybyCamera ? CameraLookDiagnostics::FlybyShot : 0u)
			| (missileCamera ? CameraLookDiagnostics::MissileShot : 0u)
			| (beamCamera ? CameraLookDiagnostics::BeamShot : 0u);
		CameraLookDiagnostics::Camera(CameraLookDiagnostics::Stage::ClearanceBefore, (NiAVObject*)cameraNode, cameraTraceFlags);
		if (ordinaryCamera) {
			SceneGraph* scene = *(SceneGraph**)0x11DEB7C;
			//the ridden hull and its gear proxy sit between the pilot and a camera looking over or under
			//the craft, the clearance sweep passes through them
			const hkpWorldObject* own[2] = {};
			unsigned ownCount = 0;
			UInt8* hullWrapper = nullptr;
			NiAVObject* hullRoot = nullptr;
			//the resolver returns the havok body, its output is the bethesda wrapper
			if (UInt8* body = HkResolveBodyByID(s_playerSession.vehRefID, &hullWrapper, &hullRoot))
				own[ownCount++] = (const hkpWorldObject*)body;
			UInt8* gearWrapper = nullptr;
			NiAVObject* gearRoot = nullptr;
			UInt32 gearID = PlaneGearCollision::ProxyID(s_playerSession.vehRefID);
			UInt8* gearBody = gearID ? HkResolveBodyByID(gearID, &gearWrapper, &gearRoot) : nullptr;
			if (gearBody) own[ownCount++] = (const hkpWorldObject*)gearBody;
			DrivingCameraClearance::Apply(clearancePlayer, (NiAVObject*)cameraNode,
				scene ? scene->camera : nullptr, s_playerSession.vehRefID, DrivablesFrame(), cameraDt,
				own, ownCount);
			if (DrivingCameraHandoff::Apply((NiAVObject*)cameraNode, clearancePlayer,
					s_playerSession.vehRefID, DrivablesFrame(), cameraDt)) cameraTraceFlags |= CameraLookDiagnostics::Handoff;
		} else if (horseExitCamera) {
			if (DrivingCameraHandoff::ApplyHorseExit((NiAVObject*)cameraNode, clearancePlayer, DrivablesFrame(), cameraDt))
				cameraTraceFlags |= CameraLookDiagnostics::Handoff;
		} else DrivingCameraClearance::Reset();
		CameraLookDiagnostics::Camera(CameraLookDiagnostics::Stage::ClearanceAfter, (NiAVObject*)cameraNode, cameraTraceFlags);
		int result = s_originalCameraUpdate(cameraNode, updateData);
		//a chained camera hook can replace the ride, process or animation data
		PlayerCharacter* renderedPlayer = PlayerCharacter::GetSingleton();
		if (!RideContinuation::Current(continuation) || renderedPlayer != continuation.actor) return result;
		if (riderHeadCamera && renderedPlayer->GetRefNiNode() != cameraRiderRoot) {
			RiderFirstPerson::Reset();
			return result;
		}
		if (nativeCamera || bicycleHandoff || (ordinaryCamera && horseStepDown))
			DrivingCameraHandoff::Capture((NiAVObject*)cameraNode, renderedPlayer, s_playerSession.vehRefID, DrivablesFrame(), ordinaryCamera && horseStepDown);
		if (horseHeadCamera) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			NiVector3 head;
			if (HorseMount::FirstPersonCameraPosition(pc, head))
				AlignHorseFirstPersonArms(pc, (NiAVObject*)cameraNode);
		}
		if (seatEyeCamera || trainCabEyeCamera) AlignHorseFirstPersonArms(renderedPlayer, (NiAVObject*)cameraNode);
		//leave cameraNode->m_transformLocal intact for Shot::Train because Main::DrawWorld -> sub_872B00
		//reads cameraNode+0x58 (m_transformLocal.translate) to center both sky roots (0x11DEB34, 0x11DEDA4)
		if (restoreMissile && !trainCamera) {
			NiTransform& local = ((NiAVObject*)cameraNode)->m_transformLocal;
			if (!memcmp(&local, &missileApplied, sizeof(NiTransform))) {
				local = missileBaseline;
				local.scale = missileBaseline.scale;
			}
		}
		//keep only the rendered vibration; do not leave it in the next frame's input
		if (restoreRotor) {
			NiMatrix33& rotation = ((NiAVObject*)cameraNode)->m_transformLocal.rotate;
			if (!memcmp(&rotation.cr[0][0], rotorShaken, sizeof(rotorShaken))) rotation = rotorBase;
		}
		if (restoreWingsuitRoll) {
			NiMatrix33& rotation = ((NiAVObject*)cameraNode)->m_transformLocal.rotate;
			if (!memcmp(&rotation.cr[0][0], wingsuitCamRolled, sizeof(wingsuitCamRolled))) rotation = wingsuitCamBase;
		}
		//bounce vehicles flip vertical velocity in one frame, low-pass the camera
		//height so the boom rides the bounce instead of snapping with it
		if (!mountedDialogue && !ordinaryCamera && cameraNode && s_driving && s_cfg.hopper && !s_cameraTransition.active
			&& (!bicyclePC || bicycleThirdPerson)) {
			NiAVObject* cam = (NiAVObject*)cameraNode;
			float rawZ = cam->m_transformWorld.translate.z;
			float dt = s_hkFrameDt;
			if (!s_camSmoothZValid || fabsf(rawZ - s_hopperCameraZ) > 120.0f
				|| dt <= 0.001f || dt >= 0.1f)
				s_hopperCameraZ = rawZ;
			else
				s_hopperCameraZ += (rawZ - s_hopperCameraZ) * (1.0f - expf(-7.0f * dt));
			s_camSmoothZValid = true;
			float lift = s_hopperCameraZ - rawZ;
			cam->m_transformLocal.translate.z += lift;
			cam->m_transformWorld.translate.z += lift;
		} else
			s_camSmoothZValid = false;
		CameraLookDiagnostics::Camera(CameraLookDiagnostics::Stage::CameraAfter, nullptr, cameraTraceFlags);
		if (traceCamera) {
			NiAVObject* camera = (NiAVObject*)cameraNode;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			TESObjectREFR* veh = ResolveVehicleRef();
			const NiVector3& local = camera->m_transformLocal.translate;
			const NiVector3& world = camera->m_transformWorld.translate;
			const float* rotation = camera->m_transformWorld.rotate;
			float move = 0;
			if (s_cameraTracePreviousValid) {
				float dx = world.x - s_cameraTracePreviousWorld.x;
				float dy = world.y - s_cameraTracePreviousWorld.y;
				float dz = world.z - s_cameraTracePreviousWorld.z;
				move = sqrtf(dx * dx + dy * dy + dz * dz);
			}
			s_cameraTracePreviousWorld = world;
			s_cameraTracePreviousValid = true;
			float dt = cameraDt;
			bool appended = AppendCameraTrace("camtrace %u:%u %c dt %.4f tr %d/%d %.3f correction %.1f/%.1f/%.1f>%.1f/%.1f/%.1f camL %.1f/%.1f/%.1f>%.1f/%.1f/%.1f camW %.1f/%.1f/%.1f>%.1f/%.1f/%.1f d %.1f fwd %.3f/%.3f/%.3f pc %.1f/%.1f/%.1f rot %.3f/%.3f veh %.1f/%.1f/%.1f hd %.3f a %.3f init %d dist %.1f gmst %.1f/%.1f clip %.1f look %.3f/%.3f roll %.2f dir %.2f air %d/%.3f seat %.1f shake %.2f fov %.2f",
				s_cameraTraceSerial, ++s_cameraTraceFrame,
				CameraTraceReasonCode(), dt,
				s_cameraTransition.active ? 1 : 0, s_cameraTransition.targetReady ? 1 : 0,
				s_cameraTransition.time,
				s_cameraTransition.collisionRequested.x, s_cameraTransition.collisionRequested.y,
				s_cameraTransition.collisionRequested.z, s_cameraTransition.collision.offset.x,
				s_cameraTransition.collision.offset.y, s_cameraTransition.collision.offset.z,
				traceLocalIn.x, traceLocalIn.y, traceLocalIn.z, local.x, local.y, local.z,
				traceWorldIn.x, traceWorldIn.y, traceWorldIn.z, world.x, world.y, world.z,
				move, rotation[1], rotation[4], rotation[7],
				pc ? pc->position.x : 0, pc ? pc->position.y : 0, pc ? pc->position.z : 0,
				pc ? pc->rotation.x : 0, pc ? pc->rotation.z : 0,
				veh ? veh->position.x : 0, veh ? veh->position.y : 0, veh ? veh->position.z : 0,
				s_heading, s_fAlpha, DrivingCameraMotion::Read().initialized ? 1 : 0, DrivingCameraMotion::Read().distance,
				*(float*)(kSetting_OverShoulderPosX + 4),
				*(float*)(kSetting_OverShoulderPosZ + 4), DrivingCameraMotion::Read().clipLift,
				DrivingCameraMotion::Read().lookIn, DrivingCameraMotion::Read().lookApplied, DrivingCameraMotion::Read().roll, DrivingCameraMotion::Read().director.weight,
				DrivingCameraMotion::Read().airTracking ? 1 : 0, DrivingCameraMotion::Read().airYaw, s_cur->riderSeat.lift,
				s_impactShakeTime, DrivingFov::Read().applied);
			s_cameraTraceRemaining -= dt;
			if (!appended) FlushCameraTrace("buffer-full");
			else if (s_cameraTraceRemaining <= 0 || s_cameraTraceFrame >= 900)
				FlushCameraTrace("complete");
		}
		if (cameraNode && !mountedDialogue && !s_cameraTransition.active && !shotCamera) {
			s_lastCameraPosition = ((NiAVObject*)cameraNode)->m_transformLocal.translate;
			s_lastCameraRotation = ((NiAVObject*)cameraNode)->m_transformLocal.rotate;
			s_lastCameraWorldRotate = ((NiAVObject*)cameraNode)->m_transformWorld.rotate;
			//the bicycle camera parents into the vehicle, its local is not the world
			s_lastCameraWorld = ((NiAVObject*)cameraNode)->m_transformWorld.translate;
			s_lastCameraValid = true;
		}
		//enhanced camera shows the third-person body on every camera update, after the ride hid it at the frame's start
		if (PlayerBodyCulledThisFrame())
			if (NiNode* body = PlayerCharacter::GetSingleton()->GetRefNiNode()) body->SetHidden(true);
		if (bicyclePC) {
			if (s_cfg.riderViewModel)
				SetBicycleFirstPersonVisible(bicyclePC, !bicycleThirdPerson);
			else
				CullBicycleViewModel(bicyclePC);
		}
		if (s_seatedRiderActive
			&& (SeatedRiderPoseReady() || CarAnim::Mounting(s_carAnim) || s_aiDriving) && s_driving) {
			Actor* driver = CurrentDriverActor();
			if (driver && (seatedBodyPrepared || ApplySeatedRiderVisual(driver))
				&& driver == (Actor*)PlayerCharacter::GetSingleton() && sight == SightView::Mode::None) {
				SetSeatedRiderVisible((PlayerCharacter*)driver);
				if (!seatedBodyPrepared) {
					ApplyDriverFootrestPose((PlayerCharacter*)driver);
					if (HorseGunPose::OwnsRightArm()) HorseGunPose::Apply((PlayerCharacter*)driver);
				}
			}
		}
		ApplyCarTransitionDoorPose();
		if (wingsuitFirstPerson) {
			if (renderedPlayer->GetRefNiNode() != cameraRiderRoot
				|| !WingsuitRuntime::FirstPersonView(renderedPlayer))
				WingsuitRuntime::EndFirstPersonView(renderedPlayer);
			else
				WingsuitRuntime::ApplyFirstPersonVisibility(renderedPlayer);
		}
		MotorcycleFootIK::PublishAiRiders();
		//the ai session's seated npc gets the same post-animation visual write under
		//its own bank, the player bank stays current for everything else in this hook
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			if (!s_aiSessions[i].driving) continue;
			BankScope ai(&s_aiSessions[i]);
			if (s_aiSessions[i].seatedRiderActive) {
				Actor* aiDriver = CurrentDriverActor();
				if (aiDriver && aiDriver != (Actor*)PlayerCharacter::GetSingleton()) {
					if (AiRiderActive(i)) ApplyAiRiderVisual(i, aiDriver);
					else if (HorseMount::AiActive(i)) {
						TESObjectREFR* horse = ResolveVehicleRef();
						if (horse && horse->IsActor())
							SyncVehicleNode((Actor*)horse,
								LivingMount::VisualYaw(horse->rotation.z, s_cfg.mountVisualYaw));
						HorseMount::AiApplyVisual(i, aiDriver);
					} else if (ApplySeatedRiderVisual(aiDriver)) ApplyDriverFootrestPose(aiDriver);
				}
			}
			RideExit::PresentDoors();
		}
		if (horsePC && !horseVisualPrepared) {
			TESObjectREFR* horse = ResolveVehicleRef();
			if (horse && horse->IsActor())
				SyncVehicleNode((Actor*)horse,
					LivingMount::VisualYaw(horse->rotation.z, s_cfg.mountVisualYaw));
			if (HorseMount::Active()) {
				if (HorseMount::ApplyVisual(horsePC)) HorseGunPose::Apply(horsePC);
			}
			else HorseMount::ApplyFallbackVisual(horsePC);
		}
		bool bicycleCameraPrepared = s_bicycleCameraPrepareCount != s_bicycleCameraConsumedPrepareCount;
		s_bicycleCameraConsumedPrepareCount = s_bicycleCameraPrepareCount;
		bool bicycleVisualApplied = bicycleBodyPrepared
			|| PrepareBicycleBody(bicyclePC, bicycleThirdPerson, bicycleCameraPrepared);
		//visibility and pose publication above may refresh the head-bound geometry
		PlayerCharacter* visiblePlayer = PlayerCharacter::GetSingleton();
		if (TimeGlobal::Get()->secondsPassed > 0 && !WorldClock::Held()) CowboyLasso::ApplyPoseAndVisuals(visiblePlayer);
		RiderFirstPerson::Apply(visiblePlayer, riderHeadCamera && RiderHeadView(visiblePlayer));
		if (logCamera && bicyclePC) {
			NiVector3 cameraLocalOut = {};
			NiVector3 cameraWorldOut = {};
			NiVector3 riderLocalOut = {};
			NiVector3 riderWorldOut = {};
			NiAVObject* parent = cameraNode ? ((NiAVObject*)cameraNode)->m_parent : nullptr;
			if (cameraNode) {
				cameraLocalOut = ((NiAVObject*)cameraNode)->m_transformLocal.translate;
				cameraWorldOut = ((NiAVObject*)cameraNode)->m_transformWorld.translate;
			}
			if (riderNode) {
				riderLocalOut = riderNode->m_transformLocal.translate;
				riderWorldOut = riderNode->m_transformWorld.translate;
			}
			Log("bicycle cam: pov %s node %p parent %p camL %.1f/%.1f/%.1f -> %.1f/%.1f/%.1f camW %.1f/%.1f/%.1f -> %.1f/%.1f/%.1f",
				bicycleThirdPerson ? "3rd" : "1st", cameraNode, parent,
				cameraLocalIn.x, cameraLocalIn.y, cameraLocalIn.z,
				cameraLocalOut.x, cameraLocalOut.y, cameraLocalOut.z,
				cameraWorldIn.x, cameraWorldIn.y, cameraWorldIn.z,
				cameraWorldOut.x, cameraWorldOut.y, cameraWorldOut.z);
			Log("bicycle cam root: actor %.1f/%.1f/%.1f rootL %.1f/%.1f/%.1f -> %.1f/%.1f/%.1f rootW %.1f/%.1f/%.1f -> %.1f/%.1f/%.1f rider %.1f/%.1f/%.1f late %d frame %d fpOff %.1f pose %.1f/%.1f rejects %u",
				bicyclePC->position.x, bicyclePC->position.y, bicyclePC->position.z,
				riderLocalIn.x, riderLocalIn.y, riderLocalIn.z,
				riderLocalOut.x, riderLocalOut.y, riderLocalOut.z,
				riderWorldIn.x, riderWorldIn.y, riderWorldIn.z,
				riderWorldOut.x, riderWorldOut.y, riderWorldOut.z,
				s_bicycleRiderWorld.x, s_bicycleRiderWorld.y, s_bicycleRiderWorld.z,
				bicycleVisualApplied ? 1 : 0,
				s_bicycleVehicleFrameLive ? 1 : 0,
				s_cfg.seat1stCameraZOffset,
				s_bicycleRiderPitch * 57.29578f, s_bicycleRiderRoll * 57.29578f,
					SceneQueries::RejectCount());
			if (s_bicycleRiderVisualPivot)
				Log("bicycle cam visual: pivot %p local %.1f/%.1f/%.1f world %.1f/%.1f/%.1f active %d cycle %d passes %u",
					s_bicycleRiderVisualPivot,
					s_bicycleRiderVisualPivot->m_transformLocal.translate.x,
					s_bicycleRiderVisualPivot->m_transformLocal.translate.y,
					s_bicycleRiderVisualPivot->m_transformLocal.translate.z,
					s_bicycleRiderVisualPivot->m_transformWorld.translate.x,
					s_bicycleRiderVisualPivot->m_transformWorld.translate.y,
					s_bicycleRiderVisualPivot->m_transformWorld.translate.z,
					s_bicycleRiderVisualActive ? 1 : 0,
					bicycleCameraPrepared ? 1 : 0,
					s_bicycleCameraPrepareCount);
		}
		ApplySeatedRiderExitBlend((Actor*)PlayerCharacter::GetSingleton());
#if DRIVABLES_BUILD_MODE == 0
		HorseExitLeanTrace::Sample(PlayerCharacter::GetSingleton(), DrivablesFrame());
#endif
		if (traceCamera)
			AppendTransitionState("camera-node-return",
				PlayerCharacter::GetSingleton(), (NiAVObject*)cameraNode);
		return result;
	}

	void TriggerCameraShake(float mult, float time, float pitch, float roll)
	{
		if (s_aiDriving || s_cur->passiveMotion) return;
		float scale = CameraMotionPolicy::ImpactScale(s_cfg.cameraMotion,
			s_cfg.cameraImpactEffectsEnabled);
		if (scale <= 0) return;
		mult *= scale;
		if (s_impactShakeTime > 0 && mult * time < s_impactShakeMult * s_impactShakeTime) return;
		s_impactShakeMult = mult;
		s_impactShakeTime = s_impactShakeDuration = time;
		s_impactShakePitch = pitch;
		s_impactShakeRoll = roll;
		s_impactShakeApplied = false;
	}

	bool CameraAimRay(NiVector3& origin, NiVector3& direction)
	{
		UInt8* sceneGraph = *(UInt8**)0x11DEB7C;
		UInt8* cam = sceneGraph ? *(UInt8**)(sceneGraph + 0xAC) : nullptr;
		if (!cam) return false;
		const float* cm = (const float*)(cam + 0x68);
		origin = { cm[9], cm[10], cm[11] };
		direction = { cm[0], cm[3], cm[6] };
		return std::isfinite(origin.x) && std::isfinite(origin.y)
			&& std::isfinite(origin.z) && std::isfinite(direction.x)
			&& std::isfinite(direction.y) && std::isfinite(direction.z);
	}

	bool CameraAimPoint(NiVector3& out)
	{
		NiVector3 origin, direction;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !CameraAimRay(origin, direction)) return false;
		UInt32 gfi = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(pc, &gfi);
		gfi = (gfi & 0xFFFF0000) | 37;	//pick layer, projectile layer stops on lodged bullets
		float frac = 1.0f;
		float ex = origin.x + direction.x * 100000.0f;
		float ey = origin.y + direction.y * 100000.0f;
		float ez = origin.z + direction.z * 100000.0f;
		if (!ProbeRay(origin.x, origin.y, origin.z, ex, ey, ez, gfi, &frac))
			return false;
		out = { origin.x + (ex - origin.x) * frac,
			origin.y + (ey - origin.y) * frac,
			origin.z + (ez - origin.z) * frac };
		return true;
	}

	static float s_savedChaseZoom = 0;

	void PinRideCamera()
	{
		if (s_camPinned) return;
		s_camPinned = true;
		s_dialogueCamera = false;
		s_savedChaseMax = *(float*)(kSetting_ChaseCameraMax + 4);
		s_savedVanityMin = *(float*)(kSetting_VanityWheelMin + 4);
		s_savedShoulderX = *(float*)(kSetting_OverShoulderPosX + 4);
		s_savedShoulderZ = *(float*)(kSetting_OverShoulderPosZ + 4);
		s_savedChaseZoom = *(float*)kEngine_ChaseZoom;
	}

	static float OnFootZoom()
	{
		float zoom = s_savedChaseZoom >= s_savedVanityMin ? s_savedChaseZoom : s_savedVanityMin;
		return zoom > s_savedChaseMax ? s_savedChaseMax : zoom;
	}

	void BlendOnFootFraming(float weight, float& distance, float& shoulderX, float& shoulderZ)
	{
		if (!s_camPinned) return;
		distance += (OnFootZoom() - distance) * weight;
		shoulderX += (s_savedShoulderX - shoulderX) * weight;
		shoulderZ += (s_savedShoulderZ - shoulderZ) * weight;
	}

	static void ApplyOnFootFraming()
	{
		*(float*)(kSetting_ChaseCameraMax + 4) = s_savedChaseMax;
		*(float*)(kSetting_VanityWheelMin + 4) = s_savedVanityMin;
		*(float*)(kSetting_OverShoulderPosX + 4) = s_savedShoulderX;
		*(float*)(kSetting_OverShoulderPosZ + 4) = s_savedShoulderZ;
		//the zoom is in the save, a mid-ride save carries the boom, the wheel keeps it in this range
		*(float*)kEngine_ChaseZoom = OnFootZoom();
	}

	static void RestoreCameraPin()
	{
		if (!s_camPinned) return;
		s_camPinned = false;
		ApplyOnFootFraming();
		DrivingCameraMotion::ResetClipLift();
	}

	void BeginRideCamera(PlayerCharacter* pc, bool preservePov)
	{
		if (!pc) return;
		DrivingCameraHandoff::Reset();
		DrivingCameraClearance::HorseExit(0);
		DrivingFov::BeginRide(pc);
		//a remount before the deferred first-person handoff keeps the original view
		if (!s_povRestoreFrames) s_was3rd = pc->byte64C;
		s_povRestoreFrames = 0;
		s_forced3rd = !preservePov;
		//0x950110 writes the requested pov at +0x64c before +0x64a catches up
		if (s_cfgGlobal.rememberVehiclePOV) {
			bool third = RideViews::EntryThirdPerson(s_was3rd);
			if (third != (pc->byte64C != 0)) {
				if (third) RequestThirdPerson(pc);
				else pc->ToggleFirstPerson(true);
			}
		} else if (!preservePov) RequestThirdPerson(pc);
	}

	void RestoreCameraState(PlayerCharacter* pc, VehicleCamera::ExitReason reason)
	{
		if (!s_aiDriving) {
			if (pc && reason == VehicleCamera::kNormalExit && s_cfgGlobal.rememberVehiclePOV) {
				RideViews::RememberPov(pc->byte64C != 0);
				RideViews::Flush();
			}
			CameraLookDiagnostics::End();
			RiderFirstPerson::Reset();
			SightView::Reset();
			DrivingCameraClearance::Reset();
			DrivingCameraHandoff::FinishRide(s_cfg.livingMount && reason == VehicleCamera::kNormalExit && pc && pc->byte64C
					? s_playerSession.vehRefID
					: 0,
				DrivablesFrame());
			HorseLook::state = {};
			MissileCamera::Reset("camera-restore");
			s_missileProbeFrame = ~0u;
			s_missileProbeValid = false;
		}
		bool tracingDismount = s_cameraTraceRemaining > 0
			&& s_cameraTraceReason == kCameraTraceDismount;
		if (tracingDismount) AppendTransitionState("camera-restore-pre", pc, nullptr);
		else FlushCameraTrace("camera-restore");
		VehicleCamera::RestorePolicy policy = VehicleCamera::PolicyFor(reason, s_forced3rd, s_was3rd);
		RestoreCameraPin();
		DrivingFov::EndRide(pc);
		bool horseExit = !s_aiDriving && s_cfg.livingMount && reason == VehicleCamera::kNormalExit;
		if (horseExit && tracingDismount && s_cameraTraceRemaining > 1.f) s_cameraTraceRemaining = 1.f;
		if (horseExit && pc && pc->byte64C)
			DrivingCameraClearance::HorseExit(s_playerSession.vehRefID);
		if (pc && !horseExit && policy.restoreRotation && s_savedPlayerRotationValid) {
			if (s_cfg.camExitKeepsLook) {
				Log("sim: camera keeps the ride's heading %.3f, the mount's look was %.3f/%.3f", pc->rotation.z,
					s_savedPlayerRotation.x, s_savedPlayerRotation.z);
				SetAngleZ(pc, 0, 0, pc->rotation.z);
			} else SetAngleZ(pc, s_savedPlayerRotation.x, s_savedPlayerRotation.y, s_savedPlayerRotation.z);
		}
		s_savedPlayerRotationValid = false;
		DrivingCameraMotion::EndFollow();
		s_povRestoreFrames = policy.deferFirstPerson ? 7 : 0;
		s_forced3rd = false;
		if (pc && policy.restoreThirdPerson) RequestThirdPerson(pc);
		if (pc)
			Log("sim: camera restore %s fov %.1f, 3rd %d, pov wait %u, rot %.3f/%.3f/%.3f",
				VehicleCamera::ExitReasonName(reason), *(float*)((UInt8*)pc + 0x670), *((UInt8*)pc + 0x64C),
				s_povRestoreFrames, pc->rotation.x, pc->rotation.y, pc->rotation.z);
		if (tracingDismount) AppendTransitionState("camera-restore-post", pc, nullptr);
	}
}

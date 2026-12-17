#include "nvse/PluginAPI.h"
#include "Records.h"
#include "RideControls.h"
#include "Hints.h"
#include "nvse/GameAPI.h"
#include "PlayerPov.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "ParachuteRuntime.h"
#include "WingsuitRuntime.h"
#include "ParachuteAccess.h"
#include "ParachutePresentation.h"
#include "ParachutePolicy.h"
#include "ExitClearancePolicy.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "ActorAnimationApi.h"
#include "ActorVelocity.h"
#include "LivingMount.h"
#include "Log.h"
#include "CameraSettings.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "AircraftDashboard.h"
#include "CompanionParachutes.h"
#include "HorsePetting.h"
#include "../audio/SessionAudio.h"
#include <cmath>
#include <algorithm>

namespace Drivables
{
	static float s_fallPeakVz = 0;
	//one-shot parachute, restocked while driving a bParachuteSupply vehicle,
	//activate key deploys mid-fall, deploys again to cut away
	enum { kChuteNone, kChuteStocked, kChuteOpen };
	static UInt32 s_chuteState = kChuteNone;
	static ParachutePolicy::FallState s_chuteFall;
	static bool s_chuteKeyLatch = false;
	static float s_chuteOpenTime = 0;
	static UInt32 s_chuteSettleFrames = 0;
	static float s_chuteSlowmoLeft = 0;
	static bool s_chuteWas3rd = false;
	static bool s_chuteCamPinned = false;
	static float s_chuteSavedChase = 0, s_chuteSavedVanity = 0, s_chuteSavedShoulderX = 0;
	static float s_chuteSwayP = 0, s_chuteSwayPv = 0, s_chuteSwayR = 0, s_chuteSwayRv = 0;
	static float s_chuteFlare = 0;

	struct ChuteControls
	{
		float worldX = 0;
		float worldY = 0;
		float flarePull = 0;
		bool activate = false;
		bool dive = false;
		bool fastDescend = false;
	};

	static ChuteControls ReadChuteControls(OSInputGlobals* input, float yaw)
	{
		ChuteControls controls;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!input || !ui || ui->currentMode != 1 || ConsoleIsOpen()
			|| ConfigMenu::IsOpen()) return controls;
		controls.activate = input->GetControlState(eCtrlID_Activate, kKeyState_Held);
		controls.dive = input->GetControlState(eCtrlID_Run, kKeyState_Held);
		controls.fastDescend = input->GetControlState(eCtrlID_Crouch, kKeyState_Held);
		float right = (RideControls::ControlKeyHeld(eCtrlID_Right) ? 1.0f : 0)
			- (RideControls::ControlKeyHeld(eCtrlID_Left) ? 1.0f : 0);
		float forward = (RideControls::ControlKeyHeld(eCtrlID_Forward) ? 1.0f : 0)
			- (RideControls::ControlKeyHeld(eCtrlID_Backward) ? 1.0f : 0);
		const volatile XINPUT_GAMEPAD_EX* pad =
			(const volatile XINPUT_GAMEPAD_EX*)0x11F35A8;
		float stickX = pad->sThumbLX < 0 ? pad->sThumbLX * (1.0f / 32768.0f)
			: pad->sThumbLX * (1.0f / 32767.0f);
		float stickY = pad->sThumbLY < 0 ? pad->sThumbLY * (1.0f / 32768.0f)
			: pad->sThumbLY * (1.0f / 32767.0f);
		right += ShapePadAxis(stickX);
		forward += ShapePadAxis(stickY);
		float localMag = std::hypot(right, forward);
		if (localMag > 1.0f) {
			right /= localMag;
			forward /= localMag;
		}
		float sn = sinf(yaw), cs = cosf(yaw);
		controls.flarePull = forward < 0 ? -forward : 0;
		controls.worldX = sn * forward + cs * right;
		controls.worldY = cs * forward - sn * right;
		return controls;
	}

	namespace ChuteInput
	{
		static ChuteControls controls;
		static bool captured = false;
		static bool draining = false;

		void Reset()
		{
			controls = {};
			captured = draining = false;
		}

		static bool ActivatePressed(bool held)
		{
			//a missed poll in a menu is not a release
			if (s_chuteState == kChuteOpen && !captured) return false;
			bool pressed = held && !s_chuteKeyLatch;
			s_chuteKeyLatch = held;
			return pressed;
		}

		void Capture(OSInputGlobals* input)
		{
			captured = false;
			controls = {};
			bool active = s_chuteState == kChuteOpen || s_chuteFall.armed;
			if (!active && !draining) return;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			if (!input || !pc || pc->GetDead() || ChutePlayerDriving() || ChutePlayerMounting()
				|| !ui || ui->currentMode != 1 || ConsoleIsOpen() || ConfigMenu::IsOpen()) {
				draining = false;
				return;
			}
			//snapshot before masking, including steering if crouch shares a stick binding
			controls = ReadChuteControls(input, pc->rotation.z);
			captured = true;
			//a held landing press must be released before vanilla sees a new press
			draining = controls.fastDescend;
			SuppressMappedControl(input, eCtrlID_Crouch);
		}
	}

	static ChuteControls SampleChuteControls(OSInputGlobals* input, float yaw)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!input || !ui || ui->currentMode != 1 || ConsoleIsOpen()
			|| ConfigMenu::IsOpen()) return {};
		return ChuteInput::captured ? ChuteInput::controls : ReadChuteControls(input, yaw);
	}

	namespace ParachuteHUD
	{
		struct View { char text[3][32] = {}; };
		static AircraftDashboard::Cache<View> cache;

		void Hide()
		{
			if (cache.vehicleID || cache.panelIdentity || cache.missing)
				cache.Hide(HudRootTile(), "vehParachuteHUD");
		}

		void Update(UInt32 actorID, float dt, const hkVector4& velocity, const char* mode)
		{
			UInt8* root = HudRootTile();
			if (!root) { cache.Reset(); return; }
			Tile* panel = cache.Poll(root, actorID, dt, "vehParachuteHUD");
			if (!panel) return;
			View view;
			strcpy_s(view.text[0], mode);
			constexpr float units = 70.0f * 0.0699219f;
			float speed = std::hypot(velocity.x, velocity.y, velocity.z) / units;
			float descent = (std::max)(0.0f, -velocity.z / units);
			bool finite = std::isfinite(velocity.x) && std::isfinite(velocity.y)
				&& std::isfinite(velocity.z) && std::isfinite(speed);
			if (finite && speed <= 999.9f) {
				sprintf_s(view.text[1], "%.1f m/s", speed);
				sprintf_s(view.text[2], "%.1f m/s", descent);
			} else {
				strcpy_s(view.text[1], "-- m/s");
				strcpy_s(view.text[2], "-- m/s");
			}
			static const char* const texts[] = { "chuteMode", "chuteSpeed", "chuteDescent" };
			bool complete = true;
			for (unsigned i = 0; i < 3; ++i) {
				if (cache.valid && !strcmp(view.text[i], cache.previous.text[i])) continue;
				Tile* tile = AircraftDashboard::Child(panel, texts[i]);
				if (tile) TileString((UInt8*)tile, "string", view.text[i]);
				else complete = false;
			}
			if (!cache.valid || !complete) TileFloat((UInt8*)panel, "visible", complete ? 1.0f : 0);
			cache.previous = view;
			cache.valid = complete;
		}
	}


	//knvse group overrides swap the airborne animation per chute state, the engine
	//is already playing the JumpLoop family while falling so nothing fights it
	static UInt32 s_chuteAnimSet = kChuteAnimNone;
	static UInt32 s_chuteAnimEpoch = 0;
	static bool s_chuteAnimPlaying = false;
	static bool s_chuteDiving = false;
	static float s_chuteDivePhase = 0;
	static bool s_chuteCutAway = false;
	static bool s_chuteLandCrash = false;
	static SoundHandle s_sndChuteWind, s_sndChuteFlutter;

	static void StopChuteLoop(SoundHandle& h)
	{
		if (h.soundKey == 0xFFFFFFFF) return;
		((bool(__thiscall*)(SoundHandle*))kAddr_SoundStop)(&h);
		h.soundKey = 0xFFFFFFFF;
	}
	constexpr float kChuteOpenClipSeconds = 1.63f;

	static bool s_chuteLandArmed = false;
	static UInt32 s_chuteLandVariant = 0;
	static float s_chuteLandLinger = 0;

	//the touchdown JumpLand fires after the chute state has already cleared, so the
	//land override outlives the descent by a linger instead of dropping with it
	static void ArmChuteLandAnim(bool on)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (on == s_chuteLandArmed || !GetChuteAnimOverride() || !pc) return;
		if (on) s_chuteLandVariant = (s_chuteLandCrash ? 3 : 0) + DrivablesFrame() % 3;
		for (UInt32 i = 0; i < 5; i++)
			GetChuteAnimOverride()(pc, ChuteLandFiles(s_chuteLandVariant)[i],
				false, on, nullptr, false);
		s_chuteLandArmed = on;
	}

	//hard chuteless landings crash out, canopy touchdowns roll, re-armed on change
	static void SetChuteLandFlavour(bool crash)
	{
		if (crash == s_chuteLandCrash) return;
		bool wasArmed = s_chuteLandArmed;
		if (wasArmed) ArmChuteLandAnim(false);
		s_chuteLandCrash = crash;
		if (wasArmed) ArmChuteLandAnim(true);
	}






	static void PlayChuteLoop(PlayerCharacter* pc)
	{
		if (!pc || s_chuteAnimPlaying || s_chuteAnimSet == kChuteAnimNone) return;
		AnimData* animation = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		if (!animation) return;
		struct Guard {
			Guard() { s_chuteAnimPlaying = true; }
			~Guard() { s_chuteAnimPlaying = false; }
		} guard;
		UInt32 epoch = s_chuteAnimEpoch;
		auto current = [&]() -> AnimData* {
			if (epoch != s_chuteAnimEpoch || pc != PlayerCharacter::GetSingleton()
				|| !pc->baseProcess || ChutePlayerDriving() || ChutePlayerMounting()
				|| pc->GetDead()) return nullptr;
			auto* controller = (bhkCharacterController*)GetCharCtrl(pc);
			if (!controller || controller->surfaceInfo.supportedState != 0) return nullptr;
			AnimData* live = pc->baseProcess->GetAnimData();
			return live == animation ? live : nullptr;
		};
		constexpr UInt32 kModified_Animation = 0x10000000;
		ThisCall<void>(0x84A690, BGSSaveLoadGame::GetSingleton(), pc, kModified_Animation, 0);
		//knvse overrides match the full id, actor::playanimgroup resolves a different variant.
		auto* accepted = ThisCall<BSAnimGroupSequence*>(kAddr_AnimDataPlayGroup,
			animation, LivingMount::kJumpLoopGroup, 1, UInt32(-1), UInt32(-1));
		AnimData* live = current();
		if (!live || !accepted || live->animGroupIDs[AnimData::kSequence_Movement] != LivingMount::kJumpLoopGroup
			|| live->animSequence[AnimData::kSequence_Movement] != accepted) return;
		QueueAnimAction(pc, kAnimAction_Force_Script_Anim, live->animSequence[AnimData::kSequence_Movement]);
		if (current()) pc->SetAltered(true);
	}

	static void SetChuteAnimSet(UInt32 set, bool restartLoop = true)
	{
		if (set == s_chuteAnimSet) return;
		UInt32 epoch = ++s_chuteAnimEpoch;
		BindChuteAnimations();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!GetChuteAnimOverride() || !pc) { s_chuteAnimSet = set; return; }
		const char* const* kfs; UInt32 count;
		ChuteAnimFiles(s_chuteAnimSet, &kfs, &count);
		for (UInt32 i = 0; i < count; i++)
			GetChuteAnimOverride()(pc, kfs[i], false, false, nullptr, false);
		ChuteAnimFiles(set, &kfs, &count);
		for (UInt32 i = 0; i < count; i++)
			GetChuteAnimOverride()(pc, kfs[i], false, true, nullptr, false);
		s_chuteAnimSet = set;
		if (set != kChuteAnimNone) { ArmChuteLandAnim(true); s_chuteLandLinger = 0; }
		else if (s_chuteLandArmed) s_chuteLandLinger = 2.0f;
		//a looping sequence never re-consults overrides. the forced action keeps
		//vanilla locomotion from replacing the chute loop until it is released below
		AnimData* animData = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		bhkCharacterController* cc = restartLoop ? (bhkCharacterController*)GetCharCtrl(pc) : nullptr;
		if (animData && cc && cc->surfaceInfo.supportedState == 0
			&& !ChutePlayerDriving() && !ChutePlayerMounting() && !pc->GetDead()) {
			if (set != kChuteAnimNone) PlayChuteLoop(pc);
			else pc->PlayAnimGroup(LivingMount::kJumpLoopGroup);
		}
		if (epoch != s_chuteAnimEpoch) return;
		pc = PlayerCharacter::GetSingleton();
		animData = pc && pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		if (set == kChuteAnimNone && animData && IsChuteLoopGroup(
			animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF)
			&& pc->baseProcess->GetCurrentAction() == kAnimAction_Force_Script_Anim)
			QueueAnimAction(pc, kAnimAction_None, nullptr);
		Log("chute: anim set %u", set);
	}



	static void MaintainChuteAnimation(PlayerCharacter* pc,
		bhkCharacterController* controller)
	{
		if (!pc || !controller || !GetChuteAnimOverride()
			|| s_chuteAnimSet == kChuteAnimNone
			|| controller->surfaceInfo.supportedState != 0) return;
		AnimData* animData = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		if (!animData || IsChuteLoopGroup(
			animData->animGroupIDs[AnimData::kSequence_Movement])) return;
		PlayChuteLoop(pc);
	}



	void ArmChuteFall(bool airborne, const char* why)
	{
		ParachutePolicy::Arm(s_chuteFall, airborne);
		Log("chute: fall armed (%s), stocked %u", why, s_chuteState == kChuteStocked ? 1u : 0u);
	}

	void ClearChuteFall(const char* why, bool landing)
	{
		bool active = s_chuteFall.armed || s_chuteAnimSet != kChuteAnimNone
			|| s_chuteLandArmed || s_chuteCutAway || s_chuteDiving || s_chuteDivePhase > 0
			|| s_sndChuteWind.soundKey != 0xFFFFFFFF;
		s_chuteFall = ParachutePolicy::FallState();
		s_chuteCutAway = false;
		s_chuteDiving = false;
		s_chuteDivePhase = 0;
		s_fallPeakVz = 0;
		if (!active) return;
		SetChuteAnimSet(kChuteAnimNone, false);
		StopChuteLoop(s_sndChuteWind);
		if (!landing) {
			ArmChuteLandAnim(false);
			s_chuteLandLinger = 0;
		}
		Log("chute: fall cleared (%s), stocked %u", why, s_chuteState == kChuteStocked ? 1u : 0u);
	}

	static void ReleaseParachute(const char* why)
	{
		s_chuteFlare = 0;
		UnspliceCanopy();
		StopChuteLoop(s_sndChuteWind);
		StopChuteLoop(s_sndChuteFlutter);
		SetChuteAnimSet(kChuteAnimNone);
		if (s_chuteSlowmoLeft > 0) {
			s_chuteSlowmoLeft = 0;
			ThisCall<void>(0xAA4DB0, (void*)0x11F6394, 1.0f, (char)0);
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (pc && s_chuteState == kChuteOpen && !s_chuteWas3rd
			&& *((UInt8*)pc + 0x64C))
			((void(__thiscall*)(PlayerCharacter*, bool))kAddr_TogglePOV)(pc, true);
		if (s_chuteCamPinned) {
			s_chuteCamPinned = false;
			//the drive camera may have pinned the same globals since, hand it the
			//originals instead of stomping its live values
			ReturnChuteCamera(s_chuteSavedChase, s_chuteSavedVanity, s_chuteSavedShoulderX);
		}
		if (s_chuteState == kChuteOpen) {
			s_chuteState = kChuteNone;
			Log("chute: released (%s)", why);
		}
	}

	void ResetParachute()
	{
		++s_chuteAnimEpoch;
		ChuteInput::Reset();
		CompanionParachutes::Reset();
		ParachuteHUD::Hide();
		ClearChuteFall("world reset");
		ReleaseParachute("world reset");
		ArmChuteLandAnim(false);
		s_chuteLandLinger = 0;
		s_chuteState = kChuteNone;
		s_fallPeakVz = 0;
	}

	static float s_chuteDeployHeight = -1;

	static float ChuteHeightAboveGround(PlayerCharacter* pc, bool contact = false)
	{
		const NiVector3& position = pc->position;
		if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) return -1;
		GroundProbePolicy policy;
		policy.above = 0;
		policy.below = contact ? 8.0f : 200000.0f;
		policy.ignoreWater = contact;
		constexpr float r = ExitClearancePolicy::kCapsuleRadius;
		constexpr float probes[][2] = {{0, 0}, {r, 0}, {-r, 0}, {0, r}, {0, -r}};
		UInt32 filter = VehicleFilterInfo(pc, LAYER_CAMERAPICK);
		for (const auto& offset : probes) {
			float ground = 0;
			if (ProbeGroundSelected(position.x + offset[0], position.y + offset[1], position.z, filter,
				&ground, nullptr, nullptr, pc, nullptr, nullptr, nullptr, nullptr, nullptr, &policy)) {
				float gap = position.z - ground;
				if (gap >= 0 && gap <= policy.below) return gap / 70.0f;
			}
			if (!contact) break;
		}
		return -1;
	}

	static void DeployParachute(PlayerCharacter* pc)
	{
		s_chuteDeployHeight = ChuteHeightAboveGround(pc);
		ArmChuteFall(true, "canopy deployment");
		SpliceCanopy(pc);
		s_chuteState = kChuteOpen;
		s_chuteOpenTime = 0;
		//slow-mo beat on the canopy crack, the vats clock path, only from a clean 1.0
		float slowmoTgt = *(float*)0x11AC3A4;
		if (fabsf(slowmoTgt - 1.0f) < 0.01f) {
			ThisCall<void>(0xAA4DB0, (void*)0x11F6394, 0.25f, (char)1);
			s_chuteSlowmoLeft = 0.25f;	//scaled clock, about a second real
			Log("chute: slowmo engaged");
		} else Log("chute: slowmo skipped, target %.2f", slowmoTgt);
		s_chuteWas3rd = *((UInt8*)pc + 0x64C) != 0;
		if (!s_chuteWas3rd) RequestThirdPerson(pc);
		if (!ChuteDriveCameraPinned() && !s_chuteCamPinned) {
			s_chuteCamPinned = true;
			s_chuteSavedChase = *(float*)(kSetting_ChaseCameraMax + 4);
			s_chuteSavedVanity = *(float*)(kSetting_VanityWheelMin + 4);
			s_chuteSavedShoulderX = *(float*)(kSetting_OverShoulderPosX + 4);
			//min and max pinned together force the distance, max alone is a ceiling
			*(float*)(kSetting_ChaseCameraMax + 4) = 350.0f;
			*(float*)(kSetting_VanityWheelMin + 4) = 350.0f;
			*(float*)(kSetting_OverShoulderPosX + 4) = 0;
			Log("chute: camera pinned 350, was %.0f", s_chuteSavedChase);
		}
		s_chuteSwayP = s_chuteSwayR = s_chuteSwayRv = 0;
		s_chuteSwayPv = 2.0f;	//the snatch kicks a backswing
		s_chuteCutAway = false;
		StopChuteLoop(s_sndChuteWind);
		PlayOneShotVol("Data\\Sound\\fx\\drivables\\chute\\deploy_crack.wav", 1.0f, nullptr);
		Log("chute: deployed");
	}

	static float ChuteFlareDemand(PlayerCharacter* pc, const ChuteControls& controls)
	{
		if (controls.fastDescend || controls.flarePull < ParachutePolicy::kFlareMinimumPull
			|| s_chuteOpenTime < kChuteOpenClipSeconds) return 0;
		const NiVector3& position = pc->position;
		if (!std::isfinite(position.x) || !std::isfinite(position.y)
			|| !std::isfinite(position.z)) return 0;
		GroundProbePolicy policy;
		policy.above = 0;
		policy.below = ParachutePolicy::kFlareHeight * 70.0f;
		float ground = 0;
		NiVector3 normal;
		if (!ProbeGroundSelected(position.x, position.y, position.z,
			VehicleFilterInfo(pc, LAYER_CAMERAPICK), &ground, nullptr, nullptr,
			pc, nullptr, nullptr, nullptr, &normal, nullptr, &policy)
			|| !std::isfinite(normal.z) || normal.z < 0.5f) return 0;
		return ParachutePolicy::FlareDemand(controls.flarePull, (position.z - ground) / 70.0f);
	}

	void UpdateParachute(float dt)
	{
		if (WingsuitRuntime::Active()) return;
		float previousFlare = s_chuteFlare;
		s_chuteFlare = 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		if (s_chuteSlowmoLeft > 0) {
			s_chuteSlowmoLeft -= dt;
			if (s_chuteSlowmoLeft <= 0)
				ThisCall<void>(0xAA4DB0, (void*)0x11F6394, 1.0f, (char)0);
		}
		if (s_chuteLandLinger > 0) {
			s_chuteLandLinger -= dt;
			if (s_chuteLandLinger <= 0) ArmChuteLandAnim(false);
		}
		if (ChutePlayerDriving()) {
			ClearChuteFall("mounted");
			s_fallPeakVz = 0;
			if (s_chuteState == kChuteOpen) ReleaseParachute("mounted");
			if (s_chuteState == kChuteNone && ChuteSupplyEnabled()) {
				s_chuteState = kChuteStocked;
				CornerMessage("Parachute packed");
				Log("chute: stocked");
			}
			SetChuteAnimSet(kChuteAnimNone);
			s_chuteCutAway = false;
			StopChuteLoop(s_sndChuteWind);
			StopChuteLoop(s_sndChuteFlutter);
			s_chuteKeyLatch = true;	//activate doubles as the exit key, swallow that press
			return;
		}
		if (ChutePlayerMounting()) {
			ClearChuteFall("mount transition");
			s_fallPeakVz = 0;
			return;
		}
		if (pc->GetDead()) {
			ClearChuteFall("dead");
			ReleaseParachute("dead");
			return;
		}
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		ChuteControls controls = SampleChuteControls(input, pc->rotation.z);
		bool ePressed = ChuteInput::ActivatePressed(controls.activate);
		UInt8* cc = GetCharCtrl(pc);
		bhkCharacterController* bcc = (bhkCharacterController*)cc;
		//a knocked down or ragdolled player is not falling, a tumble never reads as a jump
		bool knocked = pc->baseProcess && pc->baseProcess->GetKnockedState() > 0;
		bool unsupported = cc && bcc->surfaceInfo.supportedState == 0 && !knocked;
		bool swimming = cc && pc->actorMover && pc->IsPlayerSwimming();
		if (s_chuteState != kChuteOpen) {
			ParachutePolicy::FallState next;
			ParachutePolicy::EndReason end = ParachutePolicy::Update(s_chuteFall,
				cc != nullptr, unsupported, swimming, dt, next);
			if (end != ParachutePolicy::kContinue)
				ClearChuteFall(end == ParachutePolicy::kLanded ? "landed"
					: end == ParachutePolicy::kWater ? "water"
					: end == ParachutePolicy::kNoController ? "no controller"
					: "no airborne handoff", end == ParachutePolicy::kLanded);
			else s_chuteFall = next;
			//a real touchdown may finish its clip, but cannot replace the next jump's landing
			if (!s_chuteFall.armed && s_chuteLandArmed && unsupported) {
				ArmChuteLandAnim(false);
				s_chuteLandLinger = 0;
			}
		}
		//the peak picks the landing flavour, vanilla fall damage owns the landing itself
		if (cc && s_chuteFall.armed && s_chuteState != kChuteOpen) {
			hkVector4 vel = ChuteVelocity(bcc);
			if (bcc->surfaceInfo.supportedState == 0) {
				if (vel.z < s_fallPeakVz) s_fallPeakVz = vel.z;
			} else s_fallPeakVz = 0;
		} else s_fallPeakVz = 0;
		if (s_chuteState == kChuteOpen) {
			if (swimming) {
				ClearChuteFall("water");
				ReleaseParachute("water");
				return;
			}
			if (!cc || ePressed) {
				if (cc) ResetFallTime(pc, cc);
				if (cc && ePressed) {
					s_chuteCutAway = true;
					PlayOneShotVol("Data\\Sound\\fx\\drivables\\chute\\cutaway_rip.wav", 1.0f, nullptr);
				}
				ReleaseParachute(cc ? "cut away" : "no controller");
				if (!cc) ClearChuteFall("no controller");
				return;
			}
			hkVector4 vel = ChuteVelocity(bcc);
			//water entry is handled above, a flare can arrest descent in midair
			bool settled = bcc->surfaceInfo.supportedState != 0;
			if (!settled && std::fabs(vel.z) < 1.0f) {
				settled = ChuteHeightAboveGround(pc, true) >= 0;
			}
			s_chuteSettleFrames = settled ? s_chuteSettleFrames + 1 : 0;
			if (s_chuteSettleFrames >= 2) {
				ResetFallTime(pc, cc);
				if (s_chuteDeployHeight > 0 && !pc->GetDead()) Records::ParachuteLanded(s_chuteDeployHeight);
				s_chuteDeployHeight = -1;
				ReleaseParachute("landed");
				ClearChuteFall("landed", true);
				return;
			}
			s_chuteOpenTime += dt;
			s_chuteFlare = ParachutePolicy::StepFlare(previousFlare,
				ChuteFlareDemand(pc, controls), dt);
			if (s_chuteFlare > 0.5f) Hints::Used("chute.flare");
			float units = 70.0f * 0.0699219f;
			float sink = controls.fastDescend ? ParachutePolicy::kOpenFastSinkSpeed
				: ParachutePolicy::kOpenSinkSpeed;
			sink += (ParachutePolicy::kFlareSinkSpeed - sink) * s_chuteFlare;
			float floorHk = -sink * units;
			if (vel.z < floorHk) {
				if (s_chuteOpenTime < 0.35f) {
					//opening jerk
					float k = dt * 12.0f;
					vel.z += (floorHk - vel.z) * (k > 1.0f ? 1.0f : k);
				} else vel.z = floorHk;	//dictated, easing loses to gravity re-integration
			}
			else if (controls.fastDescend)
				vel.z = ParachutePolicy::IncreaseDescent(vel.z / units, sink,
					ParachutePolicy::kOpenFastSinkResponse, dt) * units;
			ParachutePolicy::HorizontalVelocity horizontal = { vel.x / units, vel.y / units };
			if (s_chuteFlare > 0)
				horizontal = ParachutePolicy::SteerHorizontal(horizontal, 0, 0, 0, 0,
					ParachutePolicy::kFlareBrakeResponse * s_chuteFlare, dt);
			else
				horizontal = ParachutePolicy::SteerHorizontal(horizontal,
					controls.worldX, controls.worldY, ParachutePolicy::kOpenHorizontalSpeed,
					ParachutePolicy::kOpenSteerResponse, ParachutePolicy::kOpenReleaseResponse, dt);
			vel.x = horizontal.x * units;
			vel.y = horizontal.y * units;
			SetWalkerVelocity(pc, vel.x, vel.y, vel.z);
			float sh = sinf(pc->rotation.z), ch = cosf(pc->rotation.z);
			float mag = std::hypot(controls.worldX, controls.worldY);
			ResetFallTime(pc, cc);
			//the live camera only follows min and max while they are rewritten each
			//frame, the drive camera does exactly this
			if (s_chuteCamPinned && !ChuteDriveCameraPinned()) {
				*(float*)(kSetting_ChaseCameraMax + 4) = 350.0f;
				*(float*)(kSetting_VanityWheelMin + 4) = 350.0f;
			}
			//a 3d rebuild mid-descent drops the spliced canopy with the old tree
			if (!FindCanopy(PlayerSceneRoot(pc))) SpliceCanopy(pc);
			//pendulum: canopy and rider swing as one, driven by steering and the snatch
			float rollTgt = 0, pitchTgt = 0;
			if (mag > 0.01f) {
				pitchTgt = (controls.worldX * sh + controls.worldY * ch) * 0.18f;
				rollTgt = (controls.worldX * ch - controls.worldY * sh) * 0.28f;
			}
			const float sw = 2.2f, sz = 0.3f;
			s_chuteSwayPv += ((pitchTgt - s_chuteSwayP) * sw * sw
				- 2.0f * sz * sw * s_chuteSwayPv) * dt;
			s_chuteSwayP += s_chuteSwayPv * dt;
			s_chuteSwayRv += ((rollTgt - s_chuteSwayR) * sw * sw
				- 2.0f * sz * sw * s_chuteSwayRv) * dt;
			s_chuteSwayR += s_chuteSwayRv * dt;
			NiNode* chuteRoot = PlayerSceneRoot(pc);
			if (NiAVObject* swayCanopy = FindCanopy(chuteRoot)) {
				((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(
					(float*)((UInt8*)swayCanopy + 0x34), s_chuteSwayP, 0, s_chuteSwayR);
				//straps meet the animated torso, spine tracked into root space
				NiAVObject* spine = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
					kAddr_GetObjectByName)((UInt8*)chuteRoot, "Bip01 Spine2");
				NiVector3 anchor = { 0, 0, 130.0f };
				if (spine) {
					float dx = spine->m_transformWorld.translate.x
						- chuteRoot->m_transformWorld.translate.x;
					float dy = spine->m_transformWorld.translate.y
						- chuteRoot->m_transformWorld.translate.y;
					float dz = spine->m_transformWorld.translate.z
						- chuteRoot->m_transformWorld.translate.z;
					NiMatrix33& rr = chuteRoot->m_transformWorld.rotate;
					anchor.x = rr.cr[0][0] * dx + rr.cr[1][0] * dy + rr.cr[2][0] * dz;
					anchor.y = rr.cr[0][1] * dx + rr.cr[1][1] * dy + rr.cr[2][1] * dz;
					anchor.z = rr.cr[0][2] * dx + rr.cr[1][2] * dy + rr.cr[2][2] * dz + 10.0f;
				}
				((void(__thiscall*)(NiAVObject*, const NiVector3*))
					kAddr_NiNodeSetLocalTranslate)(swayCanopy, &anchor);
				UpdateChuteWind(swayCanopy,
					std::hypot(vel.x, vel.y, vel.z) / units);
			}
			if (s_sndChuteFlutter.soundKey == 0xFFFFFFFF)
				StartLoopFile(&s_sndChuteFlutter,
					"Data\\Sound\\fx\\drivables\\chute\\canopy_flutter_lp.wav", 1.0f);
			SetLoopVolDb(s_sndChuteFlutter, -20.0f + (mag > 0.01f ? 4.0f : 0)
				+ fabsf(s_chuteSwayR) * 20.0f);
			SetChuteLandFlavour(false);
			SetChuteAnimSet(s_chuteOpenTime < kChuteOpenClipSeconds
				? kChuteAnimOpen : controls.fastDescend
					? kChuteAnimCrouch : kChuteAnimHang);
			MaintainChuteAnimation(pc, bcc);
			return;
		}
		//a stocked jumper falls at a filmable terminal velocity, chuteless stays
		//lethal. the dive key pitches head-down and buys the speed back. a cut-away
		//or blast ejection tumbles at real gravity until the ground or a fresh pull
		bool airborneFall = cc && ParachutePolicy::Freefall(s_chuteFall,
			unsupported, bcc->fallTimeElapsed);
		if (cc && bcc->surfaceInfo.supportedState != 0) s_chuteCutAway = false;
		bool tumbling = airborneFall && s_chuteCutAway;
		bool committedFall = airborneFall && !tumbling
			&& s_chuteState == kChuteStocked;
		bool diveHeld = committedFall && (controls.dive || controls.fastDescend);
		if (diveHeld != s_chuteDiving) {
			s_chuteDiving = diveHeld;
			if (committedFall) s_chuteDivePhase = 0.47f;	//transition clip length
		}
		if (s_chuteFall.armed && s_chuteState == kChuteStocked && !s_chuteCutAway && cc
			&& bcc->surfaceInfo.supportedState == 0) {
			float units = 70.0f * 0.0699219f;
			hkVector4 vel = ChuteVelocity(bcc);
			float sink = s_chuteDiving ? ParachutePolicy::kDiveSinkSpeed
				: ParachutePolicy::kFreefallSinkSpeed;
			vel.z = ParachutePolicy::RecoverDescent(vel.z / units, sink,
				ParachutePolicy::kFreefallVerticalResponse, dt) * units;
			ParachutePolicy::HorizontalVelocity horizontal = { vel.x / units, vel.y / units };
			horizontal = ParachutePolicy::SteerHorizontal(horizontal,
				controls.worldX, controls.worldY, ParachutePolicy::kFreefallHorizontalSpeed,
				ParachutePolicy::kFreefallSteerResponse,
				ParachutePolicy::kFreefallReleaseResponse, dt);
			vel.x = horizontal.x * units;
			vel.y = horizontal.y * units;
			SetWalkerVelocity(pc, vel.x, vel.y, vel.z);
		}
		if (tumbling) {
			SetChuteAnimSet(kChuteAnimTumble);
			s_chuteDiving = false;
			s_chuteDivePhase = 0;
		}
		else if (committedFall) {
			if (s_chuteDivePhase > 0) {
				s_chuteDivePhase -= dt;
				SetChuteAnimSet(s_chuteDiving ? kChuteAnimDiveIn : kChuteAnimDiveOut);
			} else
				SetChuteAnimSet(s_chuteDiving
					? kChuteAnimFreefallFast : kChuteAnimFreefall);
		}
		else {
			SetChuteAnimSet(kChuteAnimNone);
			s_chuteDiving = false;
			s_chuteDivePhase = 0;
		}
		if (tumbling || committedFall) MaintainChuteAnimation(pc, bcc);
		if (tumbling || committedFall) {
			float ms = -ChuteVelocity(bcc).z / (70.0f * 0.0699219f);
			if (ms < 0) ms = 0;
			if (s_sndChuteWind.soundKey == 0xFFFFFFFF)
				StartLoopFile(&s_sndChuteWind,
					"Data\\Sound\\fx\\drivables\\chute\\freefall_wind_lp.wav", 1.0f);
			SetLoopVolDb(s_sndChuteWind, -34.0f + 26.0f * (ms / 45.0f)
				+ (s_chuteDiving ? 4.0f : 0));
			SetChuteLandFlavour(tumbling
				|| s_fallPeakVz < -15.0f * 70.0f * 0.0699219f);
		}
		else StopChuteLoop(s_sndChuteWind);
		if (s_chuteState == kChuteStocked && ePressed && cc) {
			hkVector4 vel = ChuteVelocity(bcc);
			bool falling = unsupported
				&& bcc->fallTimeElapsed > 0.25f
				&& vel.z < -5.0f * 70.0f * 0.0699219f;
			Log("chute: deploy request, support %u fallTime %.2f vz %.1f -> %s",
				bcc->surfaceInfo.supportedState, bcc->fallTimeElapsed,
				vel.z, falling ? "deploy" : knocked ? "refused, knocked"
													: "refused");
			if (falling) {
				s_chuteSettleFrames = 0;
				DeployParachute(pc);
			}
		}
	}

	void UpdateParachuteHUD(float dt)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ConsoleIsOpen() || ConfigMenu::IsOpen()
			|| ChutePlayerDriving() || ChutePlayerMounting()
			|| (s_chuteState != kChuteOpen && s_chuteAnimSet == kChuteAnimNone)) {
			ParachuteHUD::Hide();
			return;
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bhkCharacterController* controller = pc && !pc->GetDead()
			? (bhkCharacterController*)GetCharCtrl(pc) : nullptr;
		if (!controller || controller->surfaceInfo.supportedState != 0
			|| (pc->actorMover && pc->IsPlayerSwimming())) {
			ParachuteHUD::Hide();
			return;
		}
		const char* mode = s_chuteState == kChuteOpen
			? (s_chuteFlare > 0 ? "FLARE" : s_chuteAnimSet == kChuteAnimCrouch ? "FAST DESCENT" : "CANOPY")
			: s_chuteCutAway ? "CUT AWAY" : s_chuteDiving ? "DIVE" : "FREEFALL";
		ParachuteHUD::Update(pc->refID, dt, ChuteVelocity(controller), mode);
	}

	void ClearChutePeak() { s_fallPeakVz = 0; }
	void TumbleChuteFall() { s_chuteCutAway = true; }
	bool ChuteFallActive() { return s_chuteFall.armed || s_chuteState == kChuteOpen; }
	bool ChuteCanopyOpen() { return s_chuteState == kChuteOpen; }
	bool ChuteStocked() { return s_chuteState == kChuteStocked; }
	bool ChuteCutAway() { return s_chuteCutAway; }
}

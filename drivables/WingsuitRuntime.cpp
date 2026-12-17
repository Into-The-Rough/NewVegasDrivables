#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "nvse/GameData.h"
#include "nvse/GameTasks.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "WingsuitRuntime.h"
#include "ParachuteRuntime.h"
#include "ParachuteAccess.h"
#include "ParachutePresentation.h"
#include "ParachutePolicy.h"
#include "RideControls.h"
#include "PlayerPov.h"
#include "PluginFiles.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "SpawnRetirement.h"
#include "HavokBodyApi.h"
#include "ActorAnimationApi.h"
#include "ActorVelocity.h"
#include "LivingMount.h"
#include "CameraSettings.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "AircraftDashboard.h"
#include "HorsePetting.h"
#include "Log.h"
#include "../audio/LoopApi.h"
#include "../audio/SessionAudio.h"
#include "../camera/RiderFirstPerson.h"
#include "../dynamics/ThermalField.h"
#include "../dynamics/WingsuitDynamics.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::WingsuitRuntime {
	constexpr const char* kWingsModelPath = "Meshes\\drivables\\wingsuit\\wingsuit_wings.nif";
	constexpr float kHavokUnitsPerMS = 70.0f * 0.0699219f;

	static const char* const kGlideKfs[5] = {
		"characters\\_male\\idleanims\\drivables\\wingsuit\\glide\\JumpLoop.kf",
		"characters\\_male\\idleanims\\drivables\\wingsuit\\glide\\JumpLoopForward.kf",
		"characters\\_male\\idleanims\\drivables\\wingsuit\\glide\\JumpLoopBackward.kf",
		"characters\\_male\\idleanims\\drivables\\wingsuit\\glide\\JumpLoopLeft.kf",
		"characters\\_male\\idleanims\\drivables\\wingsuit\\glide\\JumpLoopRight.kf",
	};

	struct Controls {
		float pitchIn = 0.0f; //+1 = S (flare/pull up), -1 = W (dive)
		float rollIn = 0.0f; //+1 = D (right), -1 = A (left)
		bool jump = false;
		bool airbornePress = false;
		bool togglePov = false;
		bool captured = false;
	};

	static WingsuitDynamics::Params s_params;
	static WingsuitDynamics::State s_state;
	static NiVector3 s_launchPosition;
	static Controls s_controls;
	static UInt32 s_wingsuitFormID = 0;
	static bool s_formResolved = false;
	static bool s_jumpLatch = false;
	static bool s_povLatch = false;
	static bool s_animOverrideOn = false;
	static bool s_animPlaying = false;
	static UInt32 s_animEpoch = 0;
	static NiAVObject* s_wings = nullptr;
	static bool s_splicing = false;
	static float s_retryAt = 0;
	static bool s_camPinned = false;
	static float s_savedChase = 0, s_savedVanity = 0, s_savedShoulderX = 0;
	static WingsuitDynamics::DeployInput s_deploy;
	static float s_lastMeasuredSpeed = 0;
	static float s_time = 0;
	static float s_flutterPhase = 0;
	static float s_fpLookYaw = 0.0f;
	static float s_lastAppliedYaw = 0.0f;
	static bool s_lastYawValid = false;
	static bool s_fpVisualActive = false;
	static RiderFirstPerson::FirstPersonBone s_firstPersonHead;

	struct HudView {
		char text[3][32] = {};
	};

	static SoundHandle s_sndWind, s_sndFlutter;
	static AircraftDashboard::Cache<HudView> s_hudCache;

	static void StopLoop(SoundHandle& h)
	{
		if (h.soundKey == 0xFFFFFFFF) return;
		((bool(__thiscall*)(SoundHandle*))kAddr_SoundStop)(&h);
		h.soundKey = 0xFFFFFFFF;
	}

	static UInt32 ResolveFormID()
	{
		if (s_formResolved) return s_wingsuitFormID;
		UInt8 index = PluginFiles::FullIndex("New Vegas Drivables.esm");
		if (index == 0xFF) return 0;
		s_wingsuitFormID = (static_cast<UInt32>(index) << 24) | kWingsuitBaseLow;
		s_formResolved = true;
		return s_wingsuitFormID;
	}

	static bool PlayerWearsWingsuit(PlayerCharacter* pc)
	{
		if (!pc) return false;
		UInt32 id = ResolveFormID();
		if (!id) return false;
		BipedAnim* biped = pc->GetBipedAnim();
		if (!biped) return false;
		TESForm* pack = biped->slotData[BipedAnim::kSlot_Backpack].item;
		return pack && pack->refID == id;
	}

	static float LiveGameHour()
	{
		if (Sky* sky = Sky::Get()) {
			float h = sky->gameHour;
			if (std::isfinite(h) && h >= 0.0f && h <= 24.0f) return h;
		}
		return 13.0f;
	}

	static NiNode* WingSocket(NiNode* root)
	{
		if (!root) return nullptr;
		NiFixedString key = NiFixedString::Intern("Bip01 Spine2");
		auto* spine = key ? root->GetObjectByName(&key) : nullptr;
		return spine ? spine->GetNiNode() : nullptr;
	}

	static NiAVObject* FindWings(NiNode* root)
	{
		return s_wings && s_wings->m_parent && s_wings->m_parent == WingSocket(root) ? s_wings : nullptr;
	}

	static NiFloatInterpolator* VapourRate(NiAVObject* root, const char* name)
	{
		if (!root) return nullptr;
		NiFixedString key = NiFixedString::Intern(name);
		NiAVObject* obj = root->GetObjectByName(&key);
		if (!obj || *(UInt32*)obj != kVtbl_BSStripParticleSystem) return nullptr;
		NiTimeController* ctlr = obj->m_controller;
		if (!ctlr || *(UInt32*)ctlr != kVtbl_NiPSysEmitterCtlr || ctlr->target != obj) return nullptr;
		NiInterpolator* interp = ((NiInterpController*)ctlr)->GetInterpolator(0);
		if (!interp || *(UInt32*)interp != kVtbl_NiFloatInterpolator) return nullptr;
		auto* rate = (NiFloatInterpolator*)interp;
		return rate->data ? nullptr : rate;
	}

	struct WingEffects {
		NiAVObject* ripples[4] = {};
		NiFloatInterpolator* vapour[2] = {};

		int Bind(NiAVObject* wings)
		{
			constexpr const char* names[] = {"DrvSuitRipple0", "DrvSuitRipple1", "DrvSuitRipple2", "DrvSuitRipple3"};
			int found = 0;
			for (unsigned i = 0; i < 4; ++i) {
				NiFixedString key = NiFixedString::Intern(names[i]);
				auto* bone = key ? wings->GetObjectByName(&key) : nullptr;
				if (!bone) continue;
				NiReplaceObject(&ripples[i], bone);
				bone->LocalTranslate().y = 0;
				++found;
			}
			NiReplaceObject(&vapour[0], VapourRate(wings, "WingsuitVapourL"));
			NiReplaceObject(&vapour[1], VapourRate(wings, "WingsuitVapourR"));
			return found;
		}

		void Release()
		{
			for (auto* bone : ripples)
				if (bone) NiReleaseObject(bone);
			for (auto* rate : vapour)
				if (rate) NiReleaseObject(rate);
		}
	};

	static WingEffects s_effects;

	static void UpdateFabric(NiAVObject* wings, float dt, float speedFrac, float gust)
	{
		if (!wings) return;
		float hz = 2.6f + 2.4f * speedFrac + 0.35f * gust;
		float amplitude = (0.8f + 0.9f * speedFrac + 0.25f * gust) * (std::min)(s_state.flightTime * 6.0f, 1.0f);
		s_flutterPhase = std::fmod(s_flutterPhase + WingsuitDynamics::kTwoPi * hz * (std::min)(dt, 0.05f), WingsuitDynamics::kTwoPi);
		float a = amplitude * std::sin(s_flutterPhase);
		float b = amplitude * std::cos(s_flutterPhase);
		float offsets[] = {a, -b, -a, b};
		for (unsigned i = 0; i < 4; ++i)
			if (auto* bone = s_effects.ripples[i]) bone->LocalTranslate().y = offsets[i];
	}

	static void UpdateVapour(NiAVObject* wings, float speed)
	{
		if (!wings) return;
		float births = speed > 24.0f ? WingsuitDynamics::Clamp((speed - 24.0f) / 22.0f, 0.0f, 1.0f) * 5.0f : 0.0f;
		for (auto* rate : s_effects.vapour)
			if (rate && !rate->data) rate->value = births;
	}

	static void UnspliceWings()
	{
		NiAVObject* wings = s_wings;
		s_wings = nullptr;
		s_retryAt = 0;
		if (!wings) return;
		WingEffects effects = s_effects;
		s_effects = {};
		effects.Release();
		if (wings->m_parent) wings->m_parent->RemoveObject(wings);
		NiReleaseObject(wings);
	}

	static void SpliceWings(PlayerCharacter* pc)
	{
		if (!pc || !s_state.active || s_splicing || s_state.flightTime < s_retryAt) return;
		auto* attach = WingSocket(PlayerSceneRoot(pc));
		if (attach && s_wings && s_wings->m_parent == attach) return;
		struct Guard {
			Guard() { s_splicing = true; }
			~Guard() { s_splicing = false; }
		} guard;
		UInt32 epoch = s_animEpoch;
		auto current = [&]() {
			return s_state.active && epoch == s_animEpoch && pc == PlayerCharacter::GetSingleton()
				&& WingSocket(PlayerSceneRoot(pc)) == attach;
		};
		UnspliceWings();
		if (!attach || !current()) return;

		ModelLoader* loader = ModelLoader::GetSingleton();
		NiNode* model = loader ? loader->LoadModel(kWingsModelPath, 0, true, false, false) : nullptr;
		NiAVObject* wings = nullptr;
		if (model) {
			NiReplaceObject(&wings, model->Clone());
			ThisCall<void>(0x445300, loader, kWingsModelPath, (UInt8)1, 1);
		}
		if (!wings) {
			if (current()) s_retryAt = s_state.flightTime + 1.0f;
			Log("wingsuit: model missing %s", kWingsModelPath);
			return;
		}
		if (current() && !wings->m_parent) {
			wings->LocalTranslate() = {0, 0, 0};
			ThisCall<void>(kAddr_MatrixFromEuler, &wings->LocalRotate(), 0.0f, 0.0f, 0.0f);
			WingEffects effects;
			int controls = effects.Bind(wings);
			if (current()) attach->AddObject(wings, true);
			if (current() && wings->m_parent == attach) {
				s_wings = wings;
				s_effects = effects;
				Log("wingsuit: fabric controls %d/4", controls);
				UpdateSceneObject((UInt8*)attach);
				return;
			}
			effects.Release();
			if (wings->m_parent == attach) attach->RemoveObject(wings);
		}
		NiReleaseObject(wings);
	}

	static void ClearBodyPivot(PlayerCharacter* pc)
	{
		NiNode* root = pc ? PlayerSceneRoot(pc) : nullptr;
		if (!root) return;
		if (NiAVObject* pivot = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
					kAddr_GetObjectByName)((UInt8*)root, kRiderPivotName)) {
			pivot->m_transformLocal.translate = {0, 0, 0};
			((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(
				(float*)((UInt8*)pivot + 0x34), 0, 0, 0);
			UpdateSceneObject((UInt8*)pivot);
		}
	}

	static NiAVObject* BodyHead(PlayerCharacter* pc)
	{
		if (!pc || !pc->baseProcess) return nullptr;
		NiNode* body = pc->GetRefNiNode();
		AnimData* anim = pc->baseProcess->GetAnimData();
		return body && anim && anim != pc->animData1stPerson && anim->nSceneRoot == body
			? anim->nHead
			: nullptr;
	}

	static void PinWingsuitCamera()
	{
		if (ChuteDriveCameraPinned() || s_camPinned) return;
		s_camPinned = true;
		s_savedChase = *(float*)(kSetting_ChaseCameraMax + 4);
		s_savedVanity = *(float*)(kSetting_VanityWheelMin + 4);
		s_savedShoulderX = *(float*)(kSetting_OverShoulderPosX + 4);
		*(float*)(kSetting_ChaseCameraMax + 4) = 270.0f;
		*(float*)(kSetting_VanityWheelMin + 4) = 270.0f;
		*(float*)(kSetting_OverShoulderPosX + 4) = 0.0f;
	}

	static void UnpinWingsuitCamera()
	{
		if (!s_camPinned) return;
		s_camPinned = false;
		ReturnChuteCamera(s_savedChase, s_savedVanity, s_savedShoulderX);
	}

	static void ApplyBodyAttitude(PlayerCharacter* pc)
	{
		NiNode* root = pc ? PlayerSceneRoot(pc) : nullptr;
		if (!root) return;
		NiNode* pivot = (NiNode*)SpliceNode((UInt8*)root, "Bip01 NonAccum", kRiderPivotName);
		if (!pivot) return;
		//pitch nose down/up around local X, bank around forward Y (negative bank rolls right wing down in actor +X right/+Y fwd frame)
		float visualPitch = (s_state.pitch + 0.14f) * 0.85f;
		float visualRoll = -s_state.bank * 0.90f;
		pivot->m_transformLocal.translate = {0, 0, 0};
		float att[9];
		((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(att, visualPitch, visualRoll, 0.0f);
		if (!pc->IsThirdPerson() && std::fabs(s_fpLookYaw) > 0.0001f) {
			//counter-rotate first-person free-look yaw so the prone body stays locked to flight heading
			float cancel[9], composed[9];
			((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(cancel, 0.0f, 0.0f, -s_fpLookYaw);
			((void(__thiscall*)(float*, float*, float*))kAddr_MatrixMultiply)(cancel, composed, att);
			memcpy((float*)((UInt8*)pivot + 0x34), composed, sizeof(composed));
		} else {
			memcpy((float*)((UInt8*)pivot + 0x34), att, sizeof(att));
		}
		UpdateSceneObject((UInt8*)pivot);
		UpdateVapour(s_wings, s_state.airspeed);
	}

	static void PlayGlideLoop(PlayerCharacter* pc)
	{
		if (!pc || s_animPlaying || !s_animOverrideOn) return;
		AnimData* animData = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		if (!animData) return;

		struct Guard {
			Guard() { s_animPlaying = true; }

			~Guard() { s_animPlaying = false; }
		} guard;

		UInt32 epoch = s_animEpoch;
		auto current = [&]() -> AnimData* {
			if (epoch != s_animEpoch || pc != PlayerCharacter::GetSingleton()
				|| !pc->baseProcess || ChutePlayerDriving() || ChutePlayerMounting() || pc->GetDead())
				return nullptr;
			auto* cc = (bhkCharacterController*)GetCharCtrl(pc);
			if (!cc || cc->surfaceInfo.supportedState != 0) return nullptr;
			AnimData* live = pc->baseProcess->GetAnimData();
			return live == animData ? live : nullptr;
		};
		constexpr UInt32 kModified_Animation = 0x10000000;
		ThisCall<void>(0x84A690, BGSSaveLoadGame::GetSingleton(), pc, kModified_Animation, 0);
		auto* accepted = ThisCall<BSAnimGroupSequence*>(kAddr_AnimDataPlayGroup,
			animData, LivingMount::kJumpLoopGroup, 1, UInt32(-1), UInt32(-1));
		AnimData* live = current();
		if (!live || !accepted || live->animGroupIDs[AnimData::kSequence_Movement] != LivingMount::kJumpLoopGroup
			|| live->animSequence[AnimData::kSequence_Movement] != accepted) return;
		QueueAnimAction(pc, kAnimAction_Force_Script_Anim, live->animSequence[AnimData::kSequence_Movement]);
		if (current()) pc->SetAltered(true);
	}

	static void SetGlideAnimOverride(bool on, bool restartLoop = true)
	{
		if (on == s_animOverrideOn) return;
		UInt32 epoch = ++s_animEpoch;
		BindChuteAnimations();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!GetChuteAnimOverride() || !pc) {
			s_animOverrideOn = on;
			return;
		}
		s_animOverrideOn = on;
		for (UInt32 i = 0; i < 5; ++i) {
			GetChuteAnimOverride()(pc, kGlideKfs[i], false, on, nullptr, false);
			if (epoch != s_animEpoch || pc != PlayerCharacter::GetSingleton()) return;
		}
		AnimData* animData = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		auto* cc = restartLoop ? (bhkCharacterController*)GetCharCtrl(pc) : nullptr;
		if (animData && cc && cc->surfaceInfo.supportedState == 0
			&& !ChutePlayerDriving() && !ChutePlayerMounting() && !pc->GetDead()) {
			if (on) PlayGlideLoop(pc);
			else pc->PlayAnimGroup(LivingMount::kJumpLoopGroup);
		}
		if (epoch != s_animEpoch) return;
		pc = PlayerCharacter::GetSingleton();
		animData = pc && pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
		if (!on && animData && IsChuteLoopGroup(animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF)
			&& pc->baseProcess->GetCurrentAction() == kAnimAction_Force_Script_Anim)
			QueueAnimAction(pc, kAnimAction_None, nullptr);
	}

	static float ProbeHeightAGL(PlayerCharacter* pc)
	{
		if (!pc) return -1.0f;
		const NiVector3& pos = pc->position;
		if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return -1.0f;
		GroundProbePolicy policy;
		policy.above = 0.0f;
		policy.below = 140000.0f;
		float ground = 0.0f;
		if (!ProbeGroundSelected(pos.x, pos.y, pos.z, VehicleFilterInfo(pc, LAYER_CAMERAPICK),
				&ground, nullptr, nullptr, pc, nullptr, nullptr, nullptr, nullptr, nullptr, &policy))
			return -1.0f;
		return (pos.z - ground) / 70.0f;
	}

	static bool WallAhead(PlayerCharacter* pc, float previous, float current)
	{
		const auto& pos = pc->position;
		if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return false;
		float x = std::sin(s_state.heading), y = std::cos(s_state.heading);
		NiVector3 from = {pos.x, pos.y, pos.z + 48.0f};
		NiVector3 to = {from.x + x * 42.0f, from.y + y * 42.0f, from.z};
		NiVector3 normal = {};
		float fraction = 1.0f;
		UInt32 owner = 0;
		SceneQueries::RayOutputs hit{&fraction};
		hit.normal = &normal;
		hit.ownerRefID = &owner;
		bool blocked = SceneQueries::ProbeRay({}, {from, to, VehicleFilterInfo(pc, LAYER_CAMERAPICK), false, pc->refID, 0, true}, hit)
			&& WingsuitDynamics::OpposingFace(x * normal.x + y * normal.y, normal.z);
		Log("wingsuit: speed %.1f -> %.1f, wall %u ref %08X fraction %.2f normal %.2f/%.2f/%.2f",
			previous, current, blocked ? 1u : 0u, owner, fraction, normal.x, normal.y, normal.z);
		return blocked;
	}

	void HideHUD()
	{
		if (s_hudCache.vehicleID || s_hudCache.panelIdentity || s_hudCache.missing)
			s_hudCache.Hide(HudRootTile(), "vehParachuteHUD");
	}

	static void Release(const char* why, bool restoreCamera)
	{
		bool wasActive = s_state.active;
		if (wasActive) {
			if (auto* pilot = PlayerCharacter::GetSingleton()) {
				const auto& end = pilot->position;
				float range = std::hypot(end.x - s_launchPosition.x, end.y - s_launchPosition.y);
				Log("wingsuit: flight %.2fs, displacement %.1fm, drop %.1fm", s_state.flightTime,
					range / 70.0f, (s_launchPosition.z - end.z) / 70.0f);
			}
		}
		s_state = WingsuitDynamics::State();
		s_flutterPhase = 0;
		s_lastMeasuredSpeed = 0.0f;
		s_deploy = {};
		s_fpLookYaw = 0.0f;
		s_lastYawValid = false;
		UnspliceWings();
		StopLoop(s_sndWind);
		StopLoop(s_sndFlutter);
		SetGlideAnimOverride(false, restoreCamera);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		EndFirstPersonView(pc);
		ClearBodyPivot(pc);
		UnpinWingsuitCamera();
		if (wasActive) {
			HideHUD();
			Log("wingsuit: ended (%s)", why);
		}
	}

	static void BeginFlight(PlayerCharacter* pc, bhkCharacterController* bcc)
	{
		UInt32 world = SpawnedActorWorld();
		ClearChuteFall("wingsuit deploy");
		ParachuteHUD::Hide();
		s_hudCache.Reset();
		if (world != SpawnedActorWorld() || SaveLoadWindowOpen() || pc != PlayerCharacter::GetSingleton()
			|| (bhkCharacterController*)GetCharCtrl(pc) != bcc || pc->GetDead()) return;
		hkVector4 vel = ChuteVelocity(bcc);
		s_launchPosition = pc->position;
		WingsuitDynamics::Launch(s_state, s_params, pc->rotation.z,
			vel.x / kHavokUnitsPerMS, vel.y / kHavokUnitsPerMS, vel.z / kHavokUnitsPerMS);
		s_state.progress = {pc->position.x, pc->position.y, pc->position.z};
		ResetFallTime(pc, (UInt8*)bcc);
		SetWalkerVelocity(pc, s_state.vx * kHavokUnitsPerMS, s_state.vy * kHavokUnitsPerMS, s_state.vz * kHavokUnitsPerMS);
		s_deploy = {};
		s_fpLookYaw = 0.0f;
		s_lastYawValid = false;
		if (pc->IsThirdPerson()) PinWingsuitCamera();
		SetGlideAnimOverride(true, true);
		if (!s_state.active || pc != PlayerCharacter::GetSingleton()) return;
		SpliceWings(pc);
		if (!s_state.active || pc != PlayerCharacter::GetSingleton()) return;
		ApplyBodyAttitude(pc);
		PlayOneShotVol("Data\\Sound\\fx\\drivables\\chute\\deploy_crack.wav", 0.9f, nullptr);
		Log("wingsuit: deployed %s speed %.1f m/s vz %.1f m/s",
			pc->IsThirdPerson() ? "3rd" : "1st", s_state.airspeed, s_state.vz);
	}

	void CaptureInput(OSInputGlobals* input)
	{
		s_controls = Controls();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!input || !pc || pc->GetDead() || ChutePlayerDriving() || ChutePlayerMounting()
			|| ChuteCanopyOpen() || !ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen())
			return;
		if (!s_state.active && !PlayerWearsWingsuit(pc)) return;

		bool fwd = RideControls::ControlKeyHeld(eCtrlID_Forward);
		bool back = RideControls::ControlKeyHeld(eCtrlID_Backward);
		bool right = RideControls::ControlKeyHeld(eCtrlID_Right);
		bool left = RideControls::ControlKeyHeld(eCtrlID_Left);
		float pitchIn = (back ? 1.0f : 0.0f) - (fwd ? 1.0f : 0.0f);
		float rollIn = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);

		const volatile XINPUT_GAMEPAD_EX* pad = (const volatile XINPUT_GAMEPAD_EX*)0x11F35A8;
		float stickX = pad->sThumbLX < 0 ? pad->sThumbLX * (1.0f / 32768.0f) : pad->sThumbLX * (1.0f / 32767.0f);
		float stickY = pad->sThumbLY < 0 ? pad->sThumbLY * (1.0f / 32768.0f) : pad->sThumbLY * (1.0f / 32767.0f);
		rollIn += ShapePadAxis(stickX);
		pitchIn -= ShapePadAxis(stickY);

		s_controls.pitchIn = WingsuitDynamics::Clamp(pitchIn, -1.0f, 1.0f);
		s_controls.rollIn = WingsuitDynamics::Clamp(rollIn, -1.0f, 1.0f);
		s_controls.jump = input->GetControlState(eCtrlID_Jump, kKeyState_Held) != 0;
		//poll before the engine turns the takeoff press into an airborne frame
		if (!s_state.active && s_controls.jump && !s_jumpLatch) {
			auto* cc = (bhkCharacterController*)GetCharCtrl(pc);
			s_controls.airbornePress = cc && cc->surfaceInfo.supportedState == 0;
		}
		s_controls.togglePov = input->GetControlState(eCtrlID_TogglePOV, kKeyState_Held) != 0;
		s_controls.captured = true;

		if (s_state.active) {
			SuppressMappedControl(input, eCtrlID_Forward);
			SuppressMappedControl(input, eCtrlID_Backward);
			SuppressMappedControl(input, eCtrlID_Left);
			SuppressMappedControl(input, eCtrlID_Right);
			SuppressMappedControl(input, eCtrlID_Jump);
			SuppressMappedControl(input, eCtrlID_Crouch);
			SuppressMappedControl(input, eCtrlID_Activate);
			SuppressMappedControl(input, eCtrlID_TogglePOV);
			SuppressMappedControl(input, eCtrlID_Attack);
			SuppressMappedControl(input, eCtrlID_AimBlock);
			SuppressMappedControl(input, eCtrlID_ReadyItem);
			SuppressMappedControl(input, eCtrlID_VATS_);
		}
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0.0f) return;
		s_time = std::fmod(s_time + dt, 3600.0f);

		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead() || ChutePlayerDriving() || ChutePlayerMounting() || ChuteCanopyOpen()) {
			if (s_state.active) Release("interrupted", true);
			s_deploy = {};
			s_jumpLatch = s_povLatch = true;
			return;
		}
		bool equipped = PlayerWearsWingsuit(pc);
		if (s_state.active && !equipped) {
			Release("unequipped", true);
			return;
		}

		bool jumpHeld = s_controls.captured && s_controls.jump;
		bool jumpPressed = jumpHeld && !s_jumpLatch;
		s_jumpLatch = !s_controls.captured || jumpHeld;

		bool povHeld = s_controls.captured && s_controls.togglePov;
		bool povPressed = povHeld && !s_povLatch;
		s_povLatch = povHeld;

		UInt8* cc = GetCharCtrl(pc);
		auto* bcc = (bhkCharacterController*)cc;
		bool knocked = pc->baseProcess && pc->baseProcess->GetKnockedState() > 0;
		bool unsupported = cc && bcc->surfaceInfo.supportedState == 0 && !knocked;
		bool swimming = cc && pc->actorMover && pc->IsPlayerSwimming();

		if (!s_state.active) {
			if (!equipped || !unsupported || swimming || !s_controls.captured) {
				s_deploy = {};
				return;
			}
			bool requested = s_deploy.Requested(dt, jumpPressed && s_controls.airbornePress, jumpHeld);
			if (requested && bcc->fallTimeElapsed >= WingsuitDynamics::kDeployMinFallTime) {
				float vzMS = ChuteVelocity(bcc).z / kHavokUnitsPerMS;
				float agl = vzMS <= -WingsuitDynamics::kDeployMinSinkSpeed ? ProbeHeightAGL(pc) : 0.0f;
				if (WingsuitDynamics::CanDeploy(bcc->fallTimeElapsed, vzMS, agl)) BeginFlight(pc, bcc);
			}
			return;
		}

		//active wingsuit flight
		if (!cc || knocked || swimming) {
			Release(swimming ? "water" : knocked ? "knocked"
												 : "no controller",
				true);
			return;
		}
		if (jumpPressed && s_state.flightTime > 0.35f) {
			//fold wings back into freefall
			Release("stowed mid-air", true);
			s_deploy.waitForRelease = true;
			PlayOneShotVol("Data\\Sound\\fx\\drivables\\chute\\cutaway_rip.wav", 0.85f, nullptr);
			ArmChuteFall(true, "wingsuit stow");
			return;
		}
		if (povPressed) {
			if (pc->IsThirdPerson()) {
				UnpinWingsuitCamera();
				((void(__thiscall*)(PlayerCharacter*, bool))kAddr_TogglePOV)(pc, true);
				s_fpLookYaw = 0.0f;
				s_lastYawValid = false;
				Log("wingsuit: camera 1st person");
			} else {
				EndFirstPersonView(pc);
				RequestThirdPerson(pc);
				PinWingsuitCamera();
				s_fpLookYaw = 0.0f;
				s_lastYawValid = false;
				Log("wingsuit: camera 3rd person");
			}
			if (!s_state.active) return;
			pc = PlayerCharacter::GetSingleton();
			cc = pc ? GetCharCtrl(pc) : nullptr;
			bcc = (bhkCharacterController*)cc;
			if (!pc || !cc) return;
		}

		//check touchdown or sudden cliff/wall collision
		hkVector4 measured = ChuteVelocity(bcc);
		float measHoriz = std::hypot(measured.x, measured.y) / kHavokUnitsPerMS;
		bool wallSlam = WingsuitDynamics::SuddenStop(s_state.flightTime, s_lastMeasuredSpeed, measHoriz)
			&& WallAhead(pc, s_lastMeasuredSpeed, measHoriz);
		s_lastMeasuredSpeed = measHoriz;
		//the controller can stay unsupported while the pilot is resting on a rock
		float sink = (std::max)(0.0f, -s_state.vz);
		float speed = std::hypot(s_state.vx, s_state.vy);
		auto& progress = s_state.progress;
		bool blocked = s_controls.captured && progress.Blocked(pc->position.x, pc->position.y, pc->position.z, dt, speed, sink);
		if (!unsupported || wallSlam || blocked) {
			if (progress.stopped > 0.0f) {
				speed = progress.contactSpeed;
				sink = progress.contactSink;
			}
			NiVector3 flightDir = {std::sin(s_state.heading), std::cos(s_state.heading), 0.0f};
			bool clean = !wallSlam && WingsuitDynamics::CleanLanding(s_params, speed, sink);
			Log("wingsuit: contact support %u stopped %.2fs speed %.1f sink %.1f",
				bcc->surfaceInfo.supportedState, s_state.progress.stopped, speed, sink);
			UInt32 world = SpawnedActorWorld();
			Release(wallSlam ? "wall impact" : clean ? "touchdown"
													 : "hard landing",
				true);
			if (world != SpawnedActorWorld() || SaveLoadWindowOpen() || s_state.active) return;
			s_deploy.waitForRelease = jumpHeld;
			pc = PlayerCharacter::GetSingleton();
			cc = pc ? GetCharCtrl(pc) : nullptr;
			if (!cc || pc->GetDead()) return;
			ResetFallTime(pc, cc);
			if (clean) {
				PlayOneShotVol("Data\\Sound\\fx\\drivables\\smallplane\\touchdown.wav", 0.7f, nullptr);
			} else {
				float impact = wallSlam ? speed : std::hypot(speed * 0.55f, sink);
				float dmg = WingsuitDynamics::LandingDamage(s_params, speed, sink, wallSlam);
				if (dmg < 1.0f) {
					pc->DamageHealthAndFatigue(dmg, 0, nullptr);
					return;
				}
				PlayOneShotVol("Data\\Sound\\fx\\drivables\\balloon\\basket_bump\\", 0.9f, nullptr);
				if (pc->baseProcess) {
					NiVector3 pushFrom = {
						pc->position.x - flightDir.x * 120.0f,
						pc->position.y - flightDir.y * 120.0f,
						pc->position.z - 25.0f};
					float force = WingsuitDynamics::Clamp(impact * 0.45f, 8.0f, 22.0f);
					pc->baseProcess->PushActorAway(pc, pushFrom.x, pushFrom.y, pushFrom.z, pc->AdjustPushForce(force));
				}
				pc = PlayerCharacter::GetSingleton();
				if (world == SpawnedActorWorld() && !SaveLoadWindowOpen() && pc && !pc->GetDead())
					pc->DamageHealthAndFatigue(dmg, 0, nullptr);
				if (world == SpawnedActorWorld() && !SaveLoadWindowOpen())
					CornerMessage(wallSlam ? "Wingsuit hit an obstacle." : "Hard landing.");
			}
			return;
		}

		float heightAGL = ProbeHeightAGL(pc);
		float heightUnits = heightAGL >= 0.0f ? heightAGL * 70.0f : 3500.0f;
		ThermalField::Sample therm = ThermalField::Evaluate(
			pc->position.x, pc->position.y, heightUnits, LiveGameHour(), 0.0f, 0.0f, s_time);

		WingsuitDynamics::Input in;
		in.dt = dt;
		in.pitchIn = s_controls.captured ? s_controls.pitchIn : 0.0f;
		in.rollIn = s_controls.captured ? s_controls.rollIn : 0.0f;
		in.thermalLift = therm.liftMS;
		in.heightAGL = heightAGL;
		WingsuitDynamics::Step(s_state, s_params, in);

		SetWalkerVelocity(pc, s_state.vx * kHavokUnitsPerMS, s_state.vy * kHavokUnitsPerMS, s_state.vz * kHavokUnitsPerMS);
		float curPitch = std::isfinite(pc->rotation.x) ? WingsuitDynamics::Clamp(pc->rotation.x, -1.15f, 1.35f) : 0.0f;
		if (!pc->IsThirdPerson()) {
			UnpinWingsuitCamera();
			if (s_lastYawValid && std::isfinite(pc->rotation.z)) {
				float dy = WingsuitDynamics::WrapAngle(pc->rotation.z - s_lastAppliedYaw);
				s_fpLookYaw = WingsuitDynamics::Clamp(s_fpLookYaw + dy, -1.25f, 1.25f);
			}
			float targetYaw = WingsuitDynamics::WrapAngle(s_state.heading + s_fpLookYaw);
			SetAngleZ(pc, curPitch, 0.0f, targetYaw);
			s_lastAppliedYaw = targetYaw;
			s_lastYawValid = true;
		} else {
			if (s_fpVisualActive || s_firstPersonHead.node) EndFirstPersonView(pc);
			PinWingsuitCamera();
			s_fpLookYaw = 0.0f;
			s_lastYawValid = false;
			SetAngleZ(pc, curPitch, 0.0f, s_state.heading);
		}
		ResetFallTime(pc, cc);

		//dynamic speed-scaled chase boom (pulls back smoothly in a high-speed dive)
		if (s_camPinned && !ChuteDriveCameraPinned()) {
			float speedFrac = WingsuitDynamics::Clamp((s_state.airspeed - 20.0f) / 34.0f, 0.0f, 1.0f);
			float dist = 255.0f + speedFrac * 95.0f;
			*(float*)(kSetting_ChaseCameraMax + 4) = dist;
			*(float*)(kSetting_VanityWheelMin + 4) = dist;
		}

		float spdNorm = WingsuitDynamics::Clamp((s_state.airspeed - 15.0f) / 38.0f, 0.0f, 1.0f);
		float gust = std::sin(s_time * 13.5f) * 0.6f + std::sin(s_time * 23.0f + 1.1f) * 0.4f;
		NiAVObject* wings = FindWings(PlayerSceneRoot(pc));
		if (!wings) {
			SpliceWings(pc);
			if (!s_state.active || pc != PlayerCharacter::GetSingleton()) return;
			wings = FindWings(PlayerSceneRoot(pc));
		}
		UpdateFabric(wings, dt, spdNorm, gust);
		ApplyBodyAttitude(pc);
		if (s_animOverrideOn) {
			AnimData* ad = pc->baseProcess ? pc->baseProcess->GetAnimData() : nullptr;
			if (ad && !IsChuteLoopGroup(ad->animGroupIDs[AnimData::kSequence_Movement]))
				PlayGlideLoop(pc);
			if (!s_state.active || pc != PlayerCharacter::GetSingleton()) return;
		}

		//high-speed wind rush + prominent speed-pitched canvas flapping audio
		if (s_sndWind.soundKey == 0xFFFFFFFF)
			StartLoopFile(&s_sndWind, "Data\\Sound\\fx\\drivables\\chute\\freefall_wind_lp.wav", 1.0f);
		SetLoopVolDb(s_sndWind, -24.0f + spdNorm * 16.0f + s_state.proximity * 5.0f);
		SetLoopPitchPct(s_sndWind, 92.0f + spdNorm * 45.0f + s_state.proximity * 15.0f);

		if (s_sndFlutter.soundKey == 0xFFFFFFFF)
			StartLoopFile(&s_sndFlutter, "Data\\Sound\\fx\\drivables\\chute\\canopy_flutter_lp.wav", 1.0f);
		float flutterDb = WingsuitDynamics::Clamp(
			-13.0f + spdNorm * 8.5f + std::fabs(s_state.bank) * 4.5f + s_state.proximity * 3.0f + gust * 2.2f,
			-18.0f, -1.0f);
		SetLoopVolDb(s_sndFlutter, flutterDb);
		SetLoopPitchPct(s_sndFlutter, 115.0f + spdNorm * 70.0f + std::fabs(s_state.bank) * 18.0f);
	}

	void UpdateHUD(float dt)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!(dt > 0) || !s_state.active || !ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen()) {
			HideHUD();
			return;
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead()) {
			HideHUD();
			return;
		}
		UInt8* root = HudRootTile();
		if (!root) {
			s_hudCache.Reset();
			return;
		}
		Tile* panel = s_hudCache.Poll(root, pc->refID, dt, "vehParachuteHUD");
		if (!panel) return;
		HudView view;
		float horizontal = std::hypot(s_state.vx, s_state.vy);
		const char* cue = WingsuitDynamics::LandingCue(s_params, s_state, horizontal);
		const char* mode = cue           ? cue
			: s_state.thermalLift > 1.5f ? "WINGSUIT THERMAL"
			: s_state.vz > 0.4f          ? "WINGSUIT SWOOP"
			: s_state.pitch < -0.35f     ? "WINGSUIT DIVE"
			: s_state.proximity > 0.35f  ? "PROXIMITY"
										 : "WINGSUIT";
		strcpy_s(view.text[0], mode);
		sprintf_s(view.text[1], "%.1f m/s", s_state.airspeed);
		if (s_state.vz >= 0.0f) sprintf_s(view.text[2], "+%.1f m/s", s_state.vz);
		else sprintf_s(view.text[2], "%.1f m/s", -s_state.vz);
		static const char* const texts[] = {"chuteMode", "chuteSpeed", "chuteDescent"};
		bool complete = true;
		for (unsigned i = 0; i < 3; ++i) {
			if (s_hudCache.valid && !strcmp(view.text[i], s_hudCache.previous.text[i])) continue;
			Tile* tile = AircraftDashboard::Child(panel, texts[i]);
			if (tile) TileString((UInt8*)tile, "string", view.text[i]);
			else complete = false;
		}
		if (!s_hudCache.valid || !complete) TileFloat((UInt8*)panel, "visible", complete ? 1.0f : 0.0f);
		s_hudCache.previous = view;
		s_hudCache.valid = complete;
	}

	void Reset()
	{
		++s_animEpoch;
		s_controls = Controls();
		s_jumpLatch = s_povLatch = false;
		s_formResolved = false;
		s_wingsuitFormID = 0;
		HideHUD();
		s_hudCache.Reset();
		Release("world reset", true);
	}

	bool Active() { return s_state.active; }

	bool Equipped() { return PlayerWearsWingsuit(PlayerCharacter::GetSingleton()); }

	bool FirstPersonView(PlayerCharacter* pc)
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return s_state.active && pc && !pc->IsThirdPerson() && !pc->GetDead()
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !VATSCameraData::Get()->mode;
	}

	bool HasFirstPersonOverride()
	{
		return s_fpVisualActive || s_firstPersonHead.node != nullptr;
	}

	void PrepareFirstPersonBody(PlayerCharacter* pc)
	{
		if (!pc || !s_state.active) return;
		SpliceWings(pc);
		if (!s_state.active || pc != PlayerCharacter::GetSingleton()) return;
		ApplyBodyAttitude(pc);
		ApplyFirstPersonVisibility(pc);
	}

	bool FirstPersonCamera(PlayerCharacter* pc, NiVector3& outEye, float& outRoll)
	{
		if (!pc || !s_state.active || pc->IsThirdPerson()) return false;
		NiNode* body = pc->GetRefNiNode();
		NiAVObject* head = BodyHead(pc);
		if (!body || !head) return false;
		float scale = body->m_transformWorld.scale;
		if (!std::isfinite(scale) || scale <= 0.0f) return false;
		float vp = (s_state.pitch + 0.14f) * 0.85f;
		float cp = std::cos(vp);
		float fx = std::sin(s_state.heading) * cp;
		float fy = std::cos(s_state.heading) * cp;
		float fz = std::sin(vp);
		//visor eye anchor ahead of prone Bip01 Head so wings/arms stay visible without collar clipping
		constexpr float kVisorForward = 16.0f;
		constexpr float kVisorUp = 8.0f;
		NiVector3 eye = head->m_transformWorld.translate;
		eye.x += fx * kVisorForward * scale;
		eye.y += fy * kVisorForward * scale;
		eye.z += (fz * kVisorForward + kVisorUp) * scale;
		if (!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(eye.z)) return false;
		outEye = eye;
		outRoll = -s_state.bank * 0.65f * std::cos(s_fpLookYaw);
		return true;
	}

	struct Visibility {
		NiAVObject* node = nullptr;
		bool original = false;
		bool forced = false;

		void Restore(bool changedView)
		{
			NiAVObject* old = node;
			if (!old) return;
			node = nullptr;
			if (!changedView && bool(old->m_flags & NiAVObject::kNiFlag_Hidden) == forced)
				old->SetHidden(original);
			NiReleaseObject(old);
		}

		void Apply(NiAVObject* object, bool hide)
		{
			if (node != object) {
				Restore(false);
				if (!object) return;
				NiReplaceObject(&node, object);
				original = (node->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
			}
			if (!node) return;
			forced = hide;
			node->SetHidden(hide);
		}
	};

	static Visibility s_arms, s_body, s_slots[20];

	void ApplyFirstPersonVisibility(PlayerCharacter* pc)
	{
		if (!pc || !s_state.active) return;
		s_arms.Apply(pc->node1stPerson, true);
		s_body.Apply(pc->GetRefNiNode(), false);
		for (UInt32 i = 0; i < 20; ++i) {
			auto* part = pc->bipedAnims ? pc->bipedAnims->slotData[i].object : nullptr;
			s_slots[i].Apply(part, false);
		}
		RiderFirstPerson::SetFirstPersonBone(s_firstPersonHead, BodyHead(pc), true);
		s_fpVisualActive = true;
	}

	void EndFirstPersonView(PlayerCharacter* pc)
	{
		RiderFirstPerson::SetFirstPersonBone(s_firstPersonHead, BodyHead(pc), false);
		if (!s_fpVisualActive) return;
		s_fpVisualActive = false;
		bool changedView = pc && pc->IsThirdPerson();
		for (unsigned i = 20; i; --i) s_slots[i - 1].Restore(changedView);
		s_body.Restore(changedView);
		s_arms.Restore(changedView);
	}
}

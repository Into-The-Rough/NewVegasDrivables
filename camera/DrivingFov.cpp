#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSettings.h"
#include "nvse/PluginAPI.h"
#include "DrivingFov.h"
#include "FovProbe.h"
#include "CameraMotionPolicy.h"
#include "drivables/Config.h"
#include "drivables/MissileCamera.h"
#include "drivables/MountInput.h"
#include "drivables/SightView.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::DrivingFov
{
	static State s_state;
	struct Snapshot {
		float world, firstPerson, defaultWorld, defaultFirstPerson, overShoulder;
	};
	constexpr uint32_t kV1Length = sizeof(float) * 4;
	//degrees per second, the native iron sights step at its default fIronSightsFOVTimeChange
	constexpr float kHandBackRate = 120.0f;
	static Snapshot s_boarding = {}, s_loaded = {};
	static bool s_boarded = false, s_loadPending = false;
	static bool s_handBack = false;
	static float s_handBackTarget = 0;
	static Setting* const s_defaultWorldFov = (Setting*)0x120315C;
	static Setting* const s_defaultFirstPersonFov = (Setting*)0x1203168;
	using DrivingDynamics::Approach;

	static void SetWorldFOV(float fov)
	{
		//raw worldfov writes are recomputed; the native chain updates its sources
		//0x5C5955..0x5C599C: scene projection, lod scale, player field, then setting
		SceneGraph* cam = ((SceneGraph*(__cdecl*)())0x45C670)();
		if (cam) cam->SetCameraFOV(fov, false, nullptr, false);
		((void(__cdecl*)(float))0xB54000)(fov);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (pc) ((void(__thiscall*)(PlayerCharacter*, float))0x5C59C0)(pc, fov);
		s_defaultWorldFov->data.f = fov;
	}

	const State& Read() { return s_state; }

	float DollyScale()
	{
		if (!s_boarded || s_state.zoomOn) return 1;
		constexpr float kHalfDegree = 0.00872665f;
		float base = s_boarding.world, current = base + s_state.applied;
		if (!(base > 1 && base < 170 && current > 1 && current < 170)) return 1;
		return tanf(base * kHalfDegree) / tanf(current * kHalfDegree);
	}

	void BeginRide(PlayerCharacter* pc)
	{
		if (!pc || s_boarded) return;
		s_boarding = {pc->worldFOV, pc->firstPersonFOV,
			s_defaultWorldFov->data.f, s_defaultFirstPersonFov->data.f,
			s_handBack ? s_handBackTarget : pc->overShoulderFOV};
		s_handBack = false;
		s_state = {};
		s_boarded = true;
		Log("fov: boarding world %.3f first %.3f defaults %.3f/%.3f shoulder %.3f",
			s_boarding.world, s_boarding.firstPerson,
			s_boarding.defaultWorld, s_boarding.defaultFirstPerson, s_boarding.overShoulder);
	}

	static void Restore(const Snapshot& saved, PlayerCharacter* pc)
	{
		if (pc) {
			SetWorldFOV(saved.world);
			pc = PlayerCharacter::GetSingleton();
			if (pc) pc->firstPersonFOV = saved.firstPerson;
		}
		//0x95de30 interpolates both player fovs towards these settings
		s_defaultWorldFov->data.f = saved.defaultWorld;
		s_defaultFirstPersonFov->data.f = saved.defaultFirstPerson;
		Log("fov: restored world %.3f first %.3f defaults %.3f/%.3f player %u",
			saved.world, saved.firstPerson, saved.defaultWorld,
			saved.defaultFirstPerson, pc ? 1u : 0u);
	}

	void EndRide(PlayerCharacter* pc)
	{
		if (!s_boarded) return;
		Snapshot saved = s_boarding;
		s_boarded = false;
		FovProbe::Arm("exit");
		s_state = {};
		Restore(saved, pc);
		if (!(saved.overShoulder > 0)) return;
		s_handBack = true;
		s_handBackTarget = saved.overShoulder;
		if (PlayerCharacter* player = PlayerCharacter::GetSingleton())
			player->overShoulderFOV = player->worldFOV;
	}

	void HandBack(PlayerCharacter* pc, float dt, bool viewSettling)
	{
		if (!s_handBack || !pc) return;
		//0x94ae40 frames third person and pov changes in flight with +0x678
		if (viewSettling || pc->is3rdPerson != pc->byte64C) {
			pc->overShoulderFOV = pc->worldFOV;
			return;
		}
		float step = kHandBackRate * dt;
		float gap = s_handBackTarget - pc->overShoulderFOV;
		if (pc->is3rdPerson && fabsf(gap) > step) {
			pc->overShoulderFOV += gap > 0 ? step : -step;
			return;
		}
		pc->overShoulderFOV = s_handBackTarget;
		s_handBack = false;
		Log("fov: shoulder handed back %.3f, 3rd %u", s_handBackTarget, pc->is3rdPerson ? 1u : 0u);
	}

	static void Drive(PlayerCharacter* pc, const Config& config, const Motion& motion)
	{
		float dt = motion.dt;
		if (!MissileCamera::Active()) {
			float speedFrac = fabsf(motion.speed) / config.topSpeed;
			if (speedFrac > 1.0f) speedFrac = 1.0f;
			float fovScale = CameraMotionPolicy::FovScale(config.cameraMotion,
				config.cameraDynamicFovEnabled);
			float fovTarget = speedFrac * speedFrac * config.speedFov * fovScale;
			//150 gu/s2 is a measured full throttle launch, gear 4 tapers to ~50
			float surge = motion.acceleration / 150.0f;
			if (surge < 0) surge = 0; else if (surge > 1.0f) surge = 1.0f;
			fovTarget += surge * config.camSurgeFov * motion.swingScale * fovScale;
			fovTarget += s_state.punch;
			if (motion.boosting) fovTarget += config.boostFov * fovScale;
			s_state.punch = Approach(s_state.punch, 0, 30.0f, dt);
			//rmb zoom snaps through the engine chain, edge-triggered both ways
			OSInputGlobals* zoomInput = OSInputGlobals::GetSingleton();
			bool gunZoom = !motion.aiDriving && (!config.fixedWing || pc->IsThirdPerson())
				&& ((config.weaponLow && !motion.weaponStowed
						&& zoomInput && MountInput::MouseHeld(1))
					|| SightView::Current() == SightView::Mode::Gunner);
			if (gunZoom && !s_state.zoomOn) {
				s_state.savedZoom = s_boarding.world + s_state.applied;
				s_state.currentZoom = s_state.savedZoom;
				s_state.zoomOn = true;
			}
			if (s_state.zoomOn) {
				float zTarget = gunZoom ? s_state.savedZoom / 3.0f : s_state.savedZoom;
				float zk = 12.0f * dt;
				if (zk > 1.0f) zk = 1.0f;
				s_state.currentZoom += (zTarget - s_state.currentZoom) * zk;
				if (!gunZoom && fabsf(s_state.currentZoom - s_state.savedZoom) < 0.2f) {
					EndZoom();
					return;
				}
				SetWorldFOV(s_state.currentZoom);
				return;
			}
			float fr = (fovTarget > s_state.applied ? 6.0f : 3.0f) * dt;
			if (fr > 1.0f) fr = 1.0f;
			s_state.applied += (fovTarget - s_state.applied) * fr;
			//0x95de30 steps worldFOV toward this setting every frame, so the setting is the only writer
			s_defaultWorldFov->data.f = s_boarding.defaultWorld + s_state.applied;
		}
	}

	void Update(PlayerCharacter* pc, const Config& config, const Motion& motion)
	{
		if (!pc || !s_boarded) return;
		if (!motion.aiDriving) Drive(pc, config, motion);
		//third person renders at +0x678, the ride frames every view at the world fov
		if (PlayerCharacter* player = PlayerCharacter::GetSingleton())
			player->overShoulderFOV = player->worldFOV;
	}

	void WeaponImpulse() { s_state.punch = 5.0f; }

	void EndZoom()
	{
		if (!s_state.zoomOn) return;
		s_state.zoomOn = false;
		s_state.currentZoom = s_state.savedZoom;
		SetWorldFOV(s_state.savedZoom);
		if (s_boarded) s_defaultWorldFov->data.f = s_boarding.defaultWorld;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_boarded && ser->OpenRecord(kRecordType, 2))
			ser->WriteRecordData(&s_boarding, sizeof(s_boarding));
	}

	void Load(NVSESerializationInterface* ser, uint32_t version, uint32_t length)
	{
		s_loadPending = false;
		Snapshot saved = {};
		uint32_t expected = version == 1 ? kV1Length : version == 2 ? (uint32_t)sizeof(saved)
																	: 0;
		if (!expected || length != expected
			|| ser->ReadRecordData(&saved, expected) != expected) return;
		if (version == 1) saved.overShoulder = s_handBack ? s_handBackTarget : -1;
		for (float value : {saved.world, saved.firstPerson, saved.defaultWorld, saved.defaultFirstPerson})
			if (!std::isfinite(value) || value <= 0 || value >= 180) return;
		if (version == 2 && !(saved.overShoulder > 0 && saved.overShoulder < 180)) return;
		s_loaded = saved;
		s_loadPending = true;
	}

	void ClearLoaded() { s_loadPending = false; }

	void RestoreLoaded(bool succeeded)
	{
		if (succeeded) FovProbe::Arm("load");
		bool pending = s_loadPending;
		Snapshot saved = s_loaded;
		s_loadPending = false;
		if (!succeeded || !pending) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Restore(saved, pc);
		pc = PlayerCharacter::GetSingleton();
		if (!pc || !(saved.overShoulder > 0)) return;
		pc->overShoulderFOV = saved.overShoulder;
		s_handBack = false;
	}
}

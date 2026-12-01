#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "TankTurret.h"
#include "TankTurretPolicy.h"
#include "CompanionPassenger.h"
#include "HudApi.h"
#include "TankFlamer.h"
#include "RideControls.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "VehiclePersistence.h"
#include "VehicleServiceAccess.h"
#include "VehicleCombat.h"
#include "RaceWeapons.h"
#include "MissileCamera.h"
#include "MissileFlightRuntime.h"
#include "MissileRideAccess.h"
#include "DashboardRuntime.h"
#include "CameraShakeApi.h"
#include "audio/CueApi.h"
#include "audio/LoopApi.h"
#include "nvse/GameSound.h"
#include "Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::TankTurret
{
	constexpr float kDeg = 0.0174532925f;
	constexpr float kSalvoArcCos = 0.866f;		//30 degrees off the barrel
	constexpr float kDeniedGain = 0.398f;
	constexpr float kReloadCueDelay = 1.0f;		//s after the shot before the loader is heard
	constexpr float kTraverseRate = 0.035f;		//rad/s of turret slew that counts as moving

	static UInt32 s_vehicle;
	static float s_yaw, s_pitch;				//turret and gun, radians, hull relative
	static float s_aim[3];
	static bool s_aimValid;
	static float s_barrel[3];
	static bool s_barrelValid;
	static float s_reload, s_missileTimer;
	static bool s_payloadPrev;
	static bool s_gunnerDenied;
	static float s_reloadCue;
	static float s_slewRate;
	static SoundHandle s_traverse;
	static bool s_traverseOn;

	static NiAVObject* Find(UInt8* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, name) : nullptr;
	}

	using TankTurretPolicy::Wrap;
	using TankTurretPolicy::Slew;

	void Steer(TESObjectREFR* veh, const Config& c, float heading, float dt,
		const SceneQueries::Context& context)
	{
		if (!veh || MissileCamera::Active()) return;
		UInt8* root = GetVehicleNode(veh);
		NiAVObject* turret = Find(root, "Turret");
		NiAVObject* gun = Find(root, "Gun");
		NiAVObject* muzzle = Find(root, "ProjectileNode");
		if (!turret || !gun || !turret->m_parent) { s_barrelValid = false; return; }
		if (s_vehicle != veh->refID) {
			s_vehicle = veh->refID;
			s_yaw = s_pitch = 0;
			s_barrelValid = false;
		}
		s_aimValid = DrivingWeapons::CameraAim(veh, muzzle ? &muzzle->m_transformWorld.translate : nullptr,
			s_aim, heading, context);
		if (s_aimValid) {
			//the parent carries the hull's heading, pitch and roll, the aim reads in its frame
			const NiMatrix33& p = turret->m_parent->m_transformWorld.rotate;
			float lx = p.cr[0][0] * s_aim[0] + p.cr[1][0] * s_aim[1] + p.cr[2][0] * s_aim[2];
			float ly = p.cr[0][1] * s_aim[0] + p.cr[1][1] * s_aim[1] + p.cr[2][1] * s_aim[2];
			float lz = p.cr[0][2] * s_aim[0] + p.cr[1][2] * s_aim[1] + p.cr[2][2] * s_aim[2];
			float flat = sqrtf(lx * lx + ly * ly);
			if (flat > 1.0e-4f) {
				float wantYaw = atan2f(ly, lx);
				float wantPitch = atan2f(lz, flat);
				float up = c.gunElevationMax * kDeg, down = -c.gunDepressionMax * kDeg;
				if (wantPitch > up) wantPitch = up; else if (wantPitch < down) wantPitch = down;
				float before = s_yaw;
				s_yaw = TankTurretPolicy::Traverse(s_yaw, wantYaw, c.turretYawMax, c.turretYawRate * kDeg, dt);
				s_pitch = Slew(s_pitch, wantPitch, c.gunPitchRate * kDeg, dt);
				s_slewRate = dt > 0 ? fabsf(Wrap(s_yaw - before)) / dt : 0;
			}
		}
		//the hydraulic traverse hums while the turret moves and fades when it settles
		bool slewing = s_slewRate > kTraverseRate && !SoundDisabled(c.sndTurretTraverse);
		if (slewing && !s_traverseOn) {
			if (s_traverse.soundKey == 0xFFFFFFFF) StartLoopFile(&s_traverse, c.sndTurretTraverse, 1.0f);
			s_traverseOn = true;
		}
		if (s_traverse.soundKey != 0xFFFFFFFF) SetLoopVolDb(s_traverse, slewing ? -3.0f : -100.0f);
		if (!slewing) s_traverseOn = false;
		float cy = cosf(s_yaw), sy = sinf(s_yaw);
		float* t = (float*)&turret->m_transformLocal.rotate;
		t[0] = cy; t[1] = -sy; t[2] = 0; t[3] = sy; t[4] = cy; t[5] = 0; t[6] = 0; t[7] = 0; t[8] = 1;
		//x forward, a positive rotation about y drops the muzzle, so elevation is the negative angle
		float cp = cosf(-s_pitch), sp = sinf(-s_pitch);
		float* g = (float*)&gun->m_transformLocal.rotate;
		g[0] = cp; g[1] = 0; g[2] = sp; g[3] = 0; g[4] = 1; g[5] = 0; g[6] = -sp; g[7] = 0; g[8] = cp;
		UpdateSceneObject((UInt8*)turret);
		const NiMatrix33& w = gun->m_transformWorld.rotate;
		s_barrel[0] = w.cr[0][0]; s_barrel[1] = w.cr[1][0]; s_barrel[2] = w.cr[2][0];
		float l = sqrtf(s_barrel[0] * s_barrel[0] + s_barrel[1] * s_barrel[1] + s_barrel[2] * s_barrel[2]);
		s_barrelValid = l > 0.5f;
		if (s_barrelValid) { s_barrel[0] /= l; s_barrel[1] /= l; s_barrel[2] /= l; }
	}

	bool Pose(TESObjectREFR* veh, const Config& c, const float* worldAim, float& yaw, float& pitch,
		float dt, float* outBarrel)
	{
		UInt8* root = veh ? GetVehicleNode(veh) : nullptr;
		NiAVObject* turret = Find(root, "Turret");
		NiAVObject* gun = Find(root, "Gun");
		if (!turret || !gun || !turret->m_parent) return false;
		if (worldAim) {
			const NiMatrix33& p = turret->m_parent->m_transformWorld.rotate;
			float lx = p.cr[0][0] * worldAim[0] + p.cr[1][0] * worldAim[1] + p.cr[2][0] * worldAim[2];
			float ly = p.cr[0][1] * worldAim[0] + p.cr[1][1] * worldAim[1] + p.cr[2][1] * worldAim[2];
			float lz = p.cr[0][2] * worldAim[0] + p.cr[1][2] * worldAim[1] + p.cr[2][2] * worldAim[2];
			float flat = sqrtf(lx * lx + ly * ly);
			if (flat > 1.0e-4f) {
				float wantYaw = atan2f(ly, lx);
				float wantPitch = atan2f(lz, flat);
				float up = c.gunElevationMax * kDeg, down = -c.gunDepressionMax * kDeg;
				if (wantPitch > up) wantPitch = up;
				else if (wantPitch < down) wantPitch = down;
				yaw = TankTurretPolicy::Traverse(yaw, wantYaw, c.turretYawMax, c.turretYawRate * kDeg, dt);
				pitch = Slew(pitch, wantPitch, c.gunPitchRate * kDeg, dt);
			}
		}
		float cy = cosf(yaw), sy = sinf(yaw);
		float* t = (float*)&turret->m_transformLocal.rotate;
		t[0] = cy;
		t[1] = -sy;
		t[2] = 0;
		t[3] = sy;
		t[4] = cy;
		t[5] = 0;
		t[6] = 0;
		t[7] = 0;
		t[8] = 1;
		float cp = cosf(-pitch), sp = sinf(-pitch);
		float* g = (float*)&gun->m_transformLocal.rotate;
		g[0] = cp;
		g[1] = 0;
		g[2] = sp;
		g[3] = 0;
		g[4] = 1;
		g[5] = 0;
		g[6] = -sp;
		g[7] = 0;
		g[8] = cp;
		UpdateSceneObject((UInt8*)turret);
		const NiMatrix33& w = gun->m_transformWorld.rotate;
		float b[3] = {w.cr[0][0], w.cr[1][0], w.cr[2][0]};
		float l = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
		if (!(l > 0.5f)) return false;
		if (outBarrel) {
			outBarrel[0] = b[0] / l;
			outBarrel[1] = b[1] / l;
			outBarrel[2] = b[2] / l;
		}
		return true;
	}

	static bool Fire(TESObjectREFR*& veh, PlayerCharacter*& pc, const Config& c, float& recoil)
	{
		TESForm* weapon = LookupForm(SiblingFormID(veh, c.weaponLow));
		if (!weapon || weapon->typeID != kFormType_TESObjectWEAP) {
			Log("turret: main gun form %08X unavailable", c.weaponLow);
			s_reload = 1.0f;
			return true;
		}
		MissileRideAccess::Token ride = MissileRideAccess::Capture(veh);
		bool fired = MissileFlightRuntime::Fire(veh, weapon, s_barrel, s_barrelValid, 0, VertibirdHardpoints::kGuided);
		TESObjectREFR* current = MissileRideAccess::Resolve(ride);
		if (!current) return false;
		veh = current;
		pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		s_reload = fired ? c.turretReloadTime : 0.5f;
		if (fired) {
			recoil -= 3.0f;
			TriggerCameraShake(0.7f, 0.35f, -1.0f, 0);
			if (!SoundDisabled(c.sndTurretGun)) PlayAttachedVehicleSound(c.sndTurretGun, 1.0f);
			s_reloadCue = SoundDisabled(c.sndTurretReload) ? 0 : kReloadCueDelay;
			Log("turret: main gun fired yaw %.1f pitch %.1f barrel %.2f/%.2f/%.2f",
				s_yaw / kDeg, s_pitch / kDeg, s_barrel[0], s_barrel[1], s_barrel[2]);
		}
		return true;
	}

	static bool Salvo(TESObjectREFR*& veh, PlayerCharacter*& pc, const Config& c)
	{
		const char* refusal = nullptr;
		float along = s_aimValid && s_barrelValid
			? s_aim[0] * s_barrel[0] + s_aim[1] * s_barrel[1] + s_aim[2] * s_barrel[2] : -1.0f;
		if (s_missileTimer > 0) refusal = "WAIT";
		else if (along < kSalvoArcCos) refusal = "ARC";
		if (refusal) {
			if (strcmp(refusal, "WAIT") == 0)
				PlayOneShotVol("Data\\Sound\\fx\\ui\\menu\\ui_menu_cancel.wav", kDeniedGain);
			else {
				PlayOneShotVol("Data\\Sound\\fx\\drivables\\vertibird\\missile_denied.wav", kDeniedGain);
				DashboardRuntime::MissileCue(refusal, 0.8f);
			}
			Log("turret: salvo refused %s cooldown %.1f along %.2f", refusal, s_missileTimer, along);
			return true;
		}
		TESForm* weapon = LookupForm(SiblingFormID(veh, c.missileLow));
		if (!weapon || weapon->typeID != kFormType_TESObjectWEAP) {
			DashboardRuntime::MissileCue("FAIL", 1.2f);
			Log("turret: missile form %08X unavailable", c.missileLow);
			return true;
		}
		float aim[3] = { s_aim[0], s_aim[1], s_aim[2] };
		UInt32 weaponID = weapon->refID, hullID = veh->refID;
		MissileRideAccess::Token ride = MissileRideAccess::Capture(veh);
		bool fired = MissileFlightRuntime::Fire(veh, weapon, aim, true, 0, VertibirdHardpoints::kGuided);
		TESObjectREFR* current = MissileRideAccess::Resolve(ride);
		if (!current) return false;
		veh = current;
		pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		if (fired) {
			s_missileTimer = VertibirdHardpoints::Cooldown(VertibirdHardpoints::kGuided);
			MissileFlightRuntime::Queue(hullID, weaponID, 0, VertibirdHardpoints::kGuided, aim);
		}
		return true;
	}

	bool Update(TESObjectREFR*& veh, PlayerCharacter*& pc, const Config& c,
		const DrivingWeapons::Input& input, float& recoil)
	{
		if (input.aiDriving) return true;
		float dt = input.dt;
		s_reload -= dt;
		s_missileTimer -= dt;
		if (s_reloadCue > 0) {
			s_reloadCue -= dt;
			if (s_reloadCue <= 0) PlayAttachedVehicleSound(c.sndTurretReload, 0.9f);
		}
		bool open = ConsoleIsOpen() || ConfigMenu::IsOpen() || MissileCamera::Active();
		bool armed = c.weaponLow && Persist(input.vehicleID, c).tier >= c.weaponTier
			&& input.mountPhase == 0 && !open && !RaceWeapons::Blocked(pc) && !DriveByArmed(pc);
		bool fireHeld = armed && RideControls::Held(RideControls::Action::Fire);
		if (!fireHeld) s_gunnerDenied = false;
		if (fireHeld && s_reload <= 0 && s_barrelValid) {
			if (c.requireCompanionGunner && !HasCompanionGunner(input.vehicleID)) {
				if (!s_gunnerDenied) {
					s_gunnerDenied = true;
					CornerMessage("Gunner required.");
				}
			}
			else {
				s_gunnerDenied = false;
				if (!Fire(veh, pc, c, recoil)) return false;
			}
		}
		if (c.flamerLow) {
			armed = c.weaponLow && Persist(input.vehicleID, c).tier >= c.weaponTier
				&& input.mountPhase == 0 && !ConsoleIsOpen() && !ConfigMenu::IsOpen()
				&& !MissileCamera::Active() && !RaceWeapons::Blocked(pc) && !DriveByArmed(pc);
			return TankFlamer::Update(veh, pc, c, dt, RideControls::Held(RideControls::Action::Payload), armed);
		}
		bool payload = armed && c.missileLow && RideControls::Held(RideControls::Action::Payload);
		bool payloadPress = payload && !s_payloadPrev;
		s_payloadPrev = payload;
		if (payloadPress) {
			if (!Salvo(veh, pc, c)) return false;
		}
		return true;
	}

	void BeginPlayer()
	{
		TankFlamer::BeginPlayer();
		s_reload = 0;
		s_missileTimer = 0;
		s_payloadPrev = false;
		s_gunnerDenied = false;
		s_reloadCue = 0;
		s_slewRate = 0;
		if (s_traverse.soundKey != 0xFFFFFFFF) StopLoopHandle(s_traverse);
		s_traverse.soundKey = 0xFFFFFFFF;
		s_traverseOn = false;
	}

	float MissileCooldown() { return s_missileTimer; }
	float Reload() { return s_reload; }
	float Yaw() { return s_yaw; }
	float ReloadFraction(const Config& c)
	{
		if (s_reload <= 0 || c.turretReloadTime <= 0.01f) return 1.0f;
		float f = 1.0f - s_reload / c.turretReloadTime;
		return f < 0 ? 0 : f;
	}
}

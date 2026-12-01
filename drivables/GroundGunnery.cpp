#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameSound.h"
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
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/CoreState.h"
#include "drivables/GroundGunnery.h"
#include "drivables/AiGunnery.h"
#include "drivables/TankTurret.h"
#include "drivables/ShipWeapons.h"
#include "drivables/RaceWeapons.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Drivables::GroundGunnery {
	constexpr float kFireCone = 0.06f; //rad between the barrel and the lead before a shot
	constexpr float kNoseCone = 0.35f; //rad off the nose a fixed gun still fires at
	constexpr float kVelocityTau = 0.3f;
	constexpr float kTurretInterval = 4.0f;
	constexpr float kGunInterval = 0.15f;
	constexpr float kLogPeriod = 2.0f;
	constexpr float kTargetHeight = 70.0f;
	constexpr unsigned kLogShots = 40;

	struct State {
		UInt32 vehID = 0;
		float yaw = 0, pitch = 0;
		NiVector3 lastTarget = {};
		NiVector3 targetVel = {};
		bool haveLast = false;
		float fireTimer = 0;
		float burstLeft = 0;
		float pause = 1.0f;
		float logTimer = 0;
		unsigned shots = 0;
	};

	static State s_states[kMaxAiSessions];

	void Reset()
	{
		for (State& s : s_states) s = State();
	}

	static NiAVObject* Find(UInt8* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, name) : nullptr;
	}

	static float Jitter()
	{
		return ((float)std::rand() / (float)RAND_MAX) * 2.0f - 1.0f;
	}

	static bool Normalise(float* v)
	{
		float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
		if (!(n > 1.0e-3f) || !std::isfinite(n)) return false;
		v[0] /= n;
		v[1] /= n;
		v[2] /= n;
		return true;
	}

	static void Scatter(const float* aim, float yaw, float pitch, float* out)
	{
		float cy = std::cos(yaw), sy = std::sin(yaw);
		float x = aim[0] * cy + aim[1] * sy, y = aim[1] * cy - aim[0] * sy, z = aim[2];
		float h = std::sqrt(x * x + y * y);
		float cp = std::cos(pitch), sp = std::sin(pitch);
		float h2 = h * cp - z * sp, z2 = h * sp + z * cp;
		float scale = h > 1.0e-4f ? h2 / h : 0;
		out[0] = x * scale;
		out[1] = y * scale;
		out[2] = z2;
		Normalise(out);
	}

	//the player is hunted through whatever they ride
	static TESObjectREFR* TargetRef(UInt32 id)
	{
		if (!id) return nullptr;
		if (id == 0x14 && s_playerSession.driving && s_playerSession.vehRefID) id = s_playerSession.vehRefID;
		TESForm* form = LookupForm(id);
		TESObjectREFR* ref = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		if (!ref || !ref->parentCell) return nullptr;
		if (ref->IsActor() && ((Actor*)ref)->GetDead()) return nullptr;
		return ref;
	}

	void Update(TESObjectREFR* veh, float dt)
	{
		if (!veh || !s_aiDriving || !IsAiBank(s_cur) || !s_cfg.weaponLow || IsVtolAircraft(s_cfg) || s_cfg.fixedWing) return;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		unsigned slot = (unsigned)(s_cur - s_aiSessions);
		if (slot >= kMaxAiSessions) return;
		State& st = s_states[slot];
		if (st.vehID != veh->refID) {
			st = State();
			st.vehID = veh->refID;
		}
		st.fireTimer -= dt;
		if (st.pause > 0) st.pause -= dt;
		st.logTimer += dt;
		UInt32 targetID = s_cur->navigation.chaseTargetID ? s_cur->navigation.chaseTargetID : s_cur->navigation.huntTargetID;
		TESObjectREFR* target = TargetRef(targetID);
		bool turret = UsesTankTurret(s_cfg);
		if (!target) {
			st.haveLast = false;
			st.burstLeft = 0;
			if (turret) TankTurret::Pose(veh, s_cfg, nullptr, st.yaw, st.pitch, dt, nullptr);
			return;
		}
		NiVector3 at = target->position;
		at.z += kTargetHeight;
		if (st.haveLast && dt > 0) {
			float k = 1.0f - std::exp(-dt / kVelocityTau);
			st.targetVel.x += ((at.x - st.lastTarget.x) / dt - st.targetVel.x) * k;
			st.targetVel.y += ((at.y - st.lastTarget.y) / dt - st.targetVel.y) * k;
			st.targetVel.z += ((at.z - st.lastTarget.z) / dt - st.targetVel.z) * k;
		}
		st.lastTarget = at;
		st.haveLast = true;
		Actor* driver = s_aiNpc.Resolve();
		if (driver && RaceWeapons::Blocked(driver)) return;
		NiAVObject* muzzle = Find(GetVehicleNode(veh), "ProjectileNode");
		NiVector3 origin = muzzle ? muzzle->m_transformWorld.translate
								  : NiVector3(veh->position.x, veh->position.y, veh->position.z + 120.0f);
		float dx = at.x - origin.x, dy = at.y - origin.y, dz = at.z - origin.z;
		float range = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!(range > 1.0f) || !std::isfinite(range)) return;
		const Config& g = s_cfgGlobal;
		float tof = g.aiGunProjectileSpeed > 1 ? range / g.aiGunProjectileSpeed : 0;
		float aim[3] = {dx + st.targetVel.x * tof, dy + st.targetVel.y * tof, dz + st.targetVel.z * tof};
		if (!Normalise(aim)) return;
		float fx = std::sin(s_heading), fy = std::cos(s_heading);
		float dir[3] = {fx, fy, 0};
		bool onTarget = false;
		float off = 0;
		if (turret) {
			float barrel[3];
			if (TankTurret::Pose(veh, s_cfg, aim, st.yaw, st.pitch, dt, barrel)) {
				float dot = barrel[0] * aim[0] + barrel[1] * aim[1] + barrel[2] * aim[2];
				off = std::acos(dot < -1 ? -1 : dot > 1 ? 1
														: dot);
				onTarget = off <= kFireCone;
				dir[0] = barrel[0];
				dir[1] = barrel[1];
				dir[2] = barrel[2];
			}
		} else {
			//a fixed gun fires along the nose with the lead's elevation
			float planar = std::sqrt(aim[0] * aim[0] + aim[1] * aim[1]);
			float bearingCos = planar > 1.0e-3f ? (aim[0] * fx + aim[1] * fy) / planar : 1.0f;
			off = std::acos(bearingCos < -1 ? -1 : bearingCos > 1 ? 1
																  : bearingCos);
			onTarget = off <= kNoseCone;
			dir[2] = aim[2];
			Normalise(dir);
		}
		bool inRange = range <= g.aiGunRange;
		TESForm* gunForm = LookupForm(SiblingFormID(veh, s_cfg.weaponLow));
		TESObjectWEAP* gun = gunForm && gunForm->typeID == kFormType_TESObjectWEAP ? (TESObjectWEAP*)gunForm : nullptr;
		if (st.logTimer >= kLogPeriod) {
			st.logTimer = 0;
			Log("ground gun: %08X target %08X range %.0f off %.2f on %u near %u yaw %.2f pitch %.2f gun %08X",
				veh->refID, targetID, range, off, onTarget ? 1u : 0u, inRange ? 1u : 0u, st.yaw, st.pitch,
				gun ? gun->refID : 0);
		}
		if (!gun || !onTarget || !inRange) {
			if (!turret) st.burstLeft = 0;
			return;
		}
		if (!turret) {
			if (st.burstLeft <= 0 && st.pause <= 0) {
				st.burstLeft = g.aiGunBurst;
				st.pause = g.aiGunBurst + g.aiGunPause;
			}
			if (st.burstLeft <= 0) return;
			st.burstLeft -= dt;
		}
		if (st.fireTimer > 0) return;
		st.fireTimer = s_cfg.aiFireInterval > 0 ? s_cfg.aiFireInterval : turret ? kTurretInterval
																				: kGunInterval;
		float spread = g.aiGunSpread * (turret ? 0.3f : 1.0f);
		float shot[3];
		Scatter(dir, Jitter() * spread, Jitter() * spread * 0.6f, shot);
		UInt32 vehID = veh->refID;
		NiVector3 at3 = veh->position;
		bool shotSound = s_cfg.sndGunShot[0] && _stricmp(s_cfg.sndGunShot, "none") != 0;
		char soundPath[260];
		strncpy_s(soundPath, s_cfg.sndGunShot, _TRUNCATE);
		ShipWeapons::LaunchOptions options;
		options.payload = true;
		//projectile events can end this ride, nothing below touches the vehicle
		ShipWeapons::Shot fired = ShipWeapons::Fire(veh, driver, gun, shot, false, 0, options);
		AiGunnery::NoteShot(fired.refID);
		st.shots++;
		if (fired.refID && shotSound) PlayOneShotVol(soundPath, 0.8f, &at3);
		if (st.shots <= kLogShots)
			Log("ground gun: %08X shot %u at %08X range %.0f off %.2f", vehID, st.shots, targetID, range, off);
	}
}

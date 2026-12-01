#include "RideControls.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "nvse/GameData.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "nvse/PluginAPI.h"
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
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/CoreState.h"
#include "drivables/AiGunnery.h"
#include "drivables/DrivingWeapons.h"
#include "drivables/Log.h"
#include "drivables/ParachuteAccess.h"
#include "drivables/RaceWeapons.h"
#include "drivables/ShipWeapons.h"
#include "dynamics/VertibirdHardpoints.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::AiGunnery
{
	constexpr float kGatlingInterval = 0.12f;
	constexpr float kPlasmaInterval = 0.45f;
	constexpr float kSpreadSettle = 3.0f;		//s in the cone before the spread reaches its floor
	constexpr float kSpreadFloor = 0.15f;		//share of the opening spread that always remains
	constexpr float kVerticalCone = 0.61f;		//radians off level the gun still fires at
	constexpr unsigned kLogBursts = 40;

	constexpr unsigned kShotLedger = 64;
	static UInt32 s_shots[kShotLedger];
	static unsigned s_shotNext = 0;

	void NoteShot(UInt32 projectileRefID)
	{
		if (!projectileRefID) return;
		s_shots[s_shotNext++ % kShotLedger] = projectileRefID;
	}

	bool AiShot(UInt32 projectileRefID)
	{
		if (!projectileRefID) return false;
		for (UInt32 id : s_shots)
			if (id == projectileRefID) return true;
		return false;
	}

	static float Jitter()
	{
		return ((float)std::rand() / (float)RAND_MAX) * 2.0f - 1.0f;
	}

	static bool Normalise(float* v)
	{
		float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
		if (!(n > 1.0e-3f) || !std::isfinite(n)) return false;
		v[0] /= n; v[1] /= n; v[2] /= n;
		return true;
	}

	//rotates the aim by a yaw and a pitch, both in radians, keeps it unit length
	static void Scatter(const float* aim, float yaw, float pitch, float* out)
	{
		float cy = std::cos(yaw), sy = std::sin(yaw);
		float x = aim[0] * cy + aim[1] * sy, y = aim[1] * cy - aim[0] * sy, z = aim[2];
		float h = std::sqrt(x * x + y * y);
		float cp = std::cos(pitch), sp = std::sin(pitch);
		float h2 = h * cp - z * sp, z2 = h * sp + z * cp;
		float scale = h > 1.0e-4f ? h2 / h : 0;
		out[0] = x * scale; out[1] = y * scale; out[2] = z2;
		Normalise(out);
	}

	//guidance needs an actor: the target itself, or a ride's driver, whose aim point the combat code moves onto the hull
	static UInt32 DriverOf(UInt32 vehicleID)
	{
		if (!vehicleID) return 0;
		TESForm* form = LookupForm(vehicleID);
		if (form && form->IsActor()) return vehicleID;
		if (s_playerSession.driving && s_playerSession.vehRefID == vehicleID) return 0x14;
		VehicleSessionState* bank = SessionForVehicle(vehicleID);
		return bank && IsAiBank(bank) ? bank->aiNpc.RefID() : 0;
	}

	static TESForm* Weapon(TESObjectREFR* vehicle, UInt32 low)
	{
		TESForm* form = low ? LookupForm(SiblingFormID(vehicle, low)) : nullptr;
		return form && form->typeID == kFormType_TESObjectWEAP ? form : nullptr;
	}

	void Update(State& s, TESObjectREFR* vehicle, Actor* driver, const Config& config,
		const Target& target, bool allowed, float heading, float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		s.fireTimer -= dt;
		s.missileTimer -= dt;
		s.salvoTimer -= dt;
		if (s.pause > 0) s.pause -= dt;
		if (!vehicle || !target.valid || !allowed || (driver && RaceWeapons::Blocked(driver))) {
			s.coneTime = 0;
			s.burstLeft = 0;
			s.salvoLeft = 0;
			return;
		}
		const Config& g = s_cfgGlobal;
		float dx = target.position.x - vehicle->position.x;
		float dy = target.position.y - vehicle->position.y;
		float dz = target.position.z - vehicle->position.z;
		float range = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!(range > 1.0f) || !std::isfinite(range)) return;
		float tof = g.aiGunProjectileSpeed > 1 ? range / g.aiGunProjectileSpeed : 0;
		float aim[3] = { dx + target.velocity.x * tof, dy + target.velocity.y * tof, dz + target.velocity.z * tof };
		if (!Normalise(aim)) return;
		float fx = std::sin(heading), fy = std::cos(heading);
		float planar = std::sqrt(aim[0] * aim[0] + aim[1] * aim[1]);
		float bearingCos = planar > 1.0e-3f ? (aim[0] * fx + aim[1] * fy) / planar : 1.0f;
		float angle = std::acos(bearingCos < -1 ? -1 : bearingCos > 1 ? 1 : bearingCos);
		float cone = g.aiGunCone * 3.14159265f / 180.0f;
		bool level = std::fabs(std::atan2(aim[2], planar)) <= kVerticalCone;
		bool inCone = angle <= cone && level && range <= g.aiGunRange;
		s.coneTime = inCone ? s.coneTime + dt : 0;

		//nose gun in bursts, the spread tightens the longer the target stays in the cone
		bool plasma = UsesRotorcraftPresentation(config)
			&& VertibirdHardpoints::Nose(config.vertibirdGun) == VertibirdHardpoints::kPlasma;
		TESForm* gun = Weapon(vehicle, plasma ? VertibirdHardpoints::kPlasmaWeapon : config.weaponLow);
		if (gun && inCone) {
			if (s.burstLeft <= 0 && s.pause <= 0) {
				s.burstLeft = g.aiGunBurst;
				s.pause = g.aiGunBurst + g.aiGunPause;
				s.bursts++;
				if (!plasma)
					PlayOneShotVol("Data\\Sound\\fx\\drivables\\vertibird\\gun_fire_lp.wav", 0.7f, &vehicle->position);
				if (s.bursts <= kLogBursts)
					Log("air gun: %08X burst %u at %08X range %.0f angle %.1f cone %.1fs", vehicle->refID,
						s.bursts, target.refID, range, angle * 180.0f / 3.14159265f, s.coneTime);
			}
			if (s.burstLeft > 0 && s.fireTimer <= 0) {
				s.fireTimer = plasma ? kPlasmaInterval : kGatlingInterval;
				float settle = s.coneTime / kSpreadSettle;
				if (settle > 1) settle = 1;
				float spread = g.aiGunSpread * (kSpreadFloor + (1.0f - kSpreadFloor) * (1.0f - settle));
				float dir[3];
				Scatter(aim, Jitter() * spread, Jitter() * spread * 0.6f, dir);
				ShipWeapons::LaunchOptions options;
				options.payload = !plasma;
				NoteShot(ShipWeapons::Fire(vehicle, driver, (TESObjectWEAP*)gun, dir, false, 0, options).refID);
				//projectile events can end this ride, nothing below touches the vehicle
				return;
			}
		}
		if (s.burstLeft > 0) s.burstLeft -= dt;

		//payload on its cooldown, unguided at the lead point, from mid range only
		if (!DrivingWeapons::PayloadFitted(config)) return;
		VertibirdHardpoints::Payload payload = DrivingWeapons::Payload(config);
		if (payload == VertibirdHardpoints::kNuke) return;
		TESForm* launcher = Weapon(vehicle, payload == VertibirdHardpoints::kRockets
			? VertibirdHardpoints::kRocketWeapon : config.missileLow);
		if (!launcher) return;
		if (s.salvoLeft == 0 && s.missileTimer <= 0 && inCone && angle <= cone * 0.6f
			&& range >= g.aiMissileMinRange && range <= g.aiMissileRange) {
			s.salvoLeft = VertibirdHardpoints::Rounds(payload);
			s.salvoTimer = 0;
			s.missileTimer = VertibirdHardpoints::Cooldown(payload);
			Log("air missile: %08X salvo %u at %08X (driver %08X) range %.0f", vehicle->refID, s.salvoLeft,
				target.refID, DriverOf(target.refID), range);
		}
		if (s.salvoLeft && s.salvoTimer <= 0) {
			unsigned round = VertibirdHardpoints::Rounds(payload) - s.salvoLeft;
			s.salvoLeft--;
			s.salvoTimer = VertibirdHardpoints::Interval(payload);
			float dir[3];
			VertibirdHardpoints::Spread(aim, payload, round, dir);
			ShipWeapons::LaunchOptions options;
			options.payload = true;
			UInt32 lock = payload == VertibirdHardpoints::kGuided ? DriverOf(target.refID) : 0;
			ShipWeapons::Fire(vehicle, driver, (TESObjectWEAP*)launcher, dir, true, lock, options);
		}
	}
}

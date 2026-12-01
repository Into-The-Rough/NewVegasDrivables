#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "drivables/Log.h"
#include "drivables/ConfigKeys.h"
#include "drivables/DriveBy.h"
#include "drivables/InsaneMode.h"
#include "drivables/RaceWeapons.h"
#include "drivables/SessionLimits.h"
#include "drivables/WeaponFire.h"
#include "dynamics/InsaneModePolicy.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace Drivables
{
	namespace DriveBy
	{
		constexpr UInt32 kMaxStates = kMaxAiSessions;
		constexpr float kMuzzleAdvance = 340.0f;	//clears the longest registered hull
		constexpr float kMuzzleHeight = 70.0f;		//window line above the hull datum
		constexpr float kConeCos = -0.342f;		//cos 110 degrees, the rear quadrant never fires through the cab
		constexpr float kLeadMax = 1.2f;
		constexpr float kRefusalLogGap = 3.0f;

		enum Refusal : UInt8
		{
			kRefuse_None = 0,
			kRefuse_NoTarget,
			kRefuse_TargetDead,
			kRefuse_GhostRide,
			kRefuse_DriverNotReady,
			kRefuse_NoWeapon,
			kRefuse_TooFar,
			kRefuse_TooClose,
			kRefuse_BehindCab
		};

		static const char* kRefusalNames[] = {
			"", "no target", "target dead", "ghost ride", "driver not ready",
			"no usable gun", "beyond fMaxRange", "inside fMinRange", "behind the cab cone"
		};

		struct ShotState
		{
			UInt32 vehID;
			float cooldown;
			NiVector3 prevTarget;
			UInt32 prevTargetID;
			bool hasPrev;
			UInt32 shots;
			UInt8 lastReason;
			float reasonTimer;
			UInt32 stamp;
		};

		static ShotState s_states[kMaxStates];
		static UInt32 s_stateCount = 0;
		static UInt32 s_stamp = 0;

		static bool s_enabled = false;
		static float s_interval = 1.6f;
		static float s_maxRange = 4500.0f;
		static float s_minRange = 400.0f;
		static float s_spread = 4.0f;
		static char s_fallbackSpec[0x80] = "WeapNVLightMachineGun";
		static TESObjectWEAP* s_fallbackWeap = nullptr;
		static bool s_fallbackResolved = false;

		static float IniFloat(const char* path, const char* key, float def)
		{
			char buf[64], defBuf[64];
			snprintf(defBuf, sizeof defBuf, "%g", def);
			GetPrivateProfileStringA("DriveBy", key, defBuf, buf, sizeof buf, path);
			return (float)atof(buf);
		}

		void Init()
		{
			char path[MAX_PATH];
			GetModuleFileNameA(nullptr, path, MAX_PATH);
			char* slash = strrchr(path, '\\');
			if (slash) *slash = '\0';
			strcat_s(path, "\\Data\\config\\DrivablesDriveBy.ini");
			s_enabled = GetPrivateProfileIntA("DriveBy", "bAiDriveBy", 0, path) != 0;
			s_interval = IniFloat(path, "fInterval", 1.6f);
			if (s_interval < 0.2f) s_interval = 0.2f;
			s_maxRange = IniFloat(path, "fMaxRange", 4500.0f);
			s_minRange = IniFloat(path, "fMinRange", 400.0f);
			if (s_minRange < kMuzzleAdvance + 60.0f) s_minRange = kMuzzleAdvance + 60.0f;
			if (s_maxRange < s_minRange + 200.0f) s_maxRange = s_minRange + 200.0f;
			s_spread = IniFloat(path, "fSpread", 4.0f);
			if (s_spread < 0) s_spread = 0;
			if (s_spread > 15.0f) s_spread = 15.0f;
			GetPrivateProfileStringA("DriveBy", "sFallbackWeapon", "WeapNVLightMachineGun",
				s_fallbackSpec, sizeof s_fallbackSpec, path);
			s_fallbackResolved = false;
			s_fallbackWeap = nullptr;
			if (!s_enabled) {
				Log("driveby ai: disabled");
				return;
			}
			Log("driveby ai: enabled, interval %.1fs range %.0f-%.0f spread %.1f fallback '%s'",
				s_interval, s_minRange, s_maxRange, s_spread, s_fallbackSpec);
		}

		//editor ids resolve lazily, the runtime map is only complete once data has loaded
		static TESObjectWEAP* FallbackWeapon()
		{
			if (s_fallbackResolved) return s_fallbackWeap;
			s_fallbackResolved = true;
			if (!s_fallbackSpec[0]) return nullptr;
			TESForm* form = nullptr;
			UInt32 formID = 0;
			//a full hex form id resolves without depending on runtime editor id retention
			if (ParseConfigUInt(s_fallbackSpec, 16, formID) && formID > 0xFF)
				form = ((TESForm*(__cdecl*)(UInt32))0x4839C0)(formID);	//LookupFormByID
			//0x483A00 = console editor-id lookup, same resolution the traffic module uses
			if (!form) form = ((TESForm*(__cdecl*)(const char*))0x483A00)(s_fallbackSpec);
			if (WeaponFire::GunUsable(form)) {
				s_fallbackWeap = (TESObjectWEAP*)form;
				Log("driveby ai: fallback weapon '%s' resolved to %08X",
					s_fallbackSpec, form->refID);
			} else Log("driveby ai: fallback weapon '%s' %s", s_fallbackSpec,
				form ? "is not a usable gun" : "not found");
			return s_fallbackWeap;
		}

		static ShotState& StateFor(UInt32 vehID)
		{
			UInt32 now = ++s_stamp;
			for (UInt32 i = 0; i < s_stateCount; i++) {
				if (s_states[i].vehID == vehID) {
					s_states[i].stamp = now;
					return s_states[i];
				}
			}
			UInt32 slot = s_stateCount;
			if (slot >= kMaxStates) {
				//evict the stalest inactive slot so active rides never lose their cooldown
				slot = 0;
				for (UInt32 i = 1; i < kMaxStates; i++)
					if (s_states[i].stamp < s_states[slot].stamp) slot = i;
			} else {
				s_stateCount++;
			}
			ShotState& st = s_states[slot];
			st = ShotState();
			st.vehID = vehID;
			st.stamp = now;
			return st;
		}

		static void Refuse(ShotState& st, UInt8 reason, TESObjectREFR* veh)
		{
			if (reason == st.lastReason && st.reasonTimer > 0) return;
			st.lastReason = reason;
			st.reasonTimer = kRefusalLogGap;
			Log("driveby ai: %08X holding fire, %s", veh->refID, kRefusalNames[reason]);
		}

		static void FireShot(Actor* driver, TESObjectWEAP* weap,
			const NiVector3& muzzle, const NiVector3& dir, float spread)
		{
			if (RaceWeapons::Blocked(driver)) return;
			//0x523150 sums minSpread into the cone unscaled by actor condition, dictate it
			float savedMin = weap->minSpread, savedSpread = weap->spread;
			weap->minSpread = spread;
			weap->spread = 0;
			WeaponFire::Options options;
			options.spare = true;
			WeaponFire::Fire(driver, weap, &muzzle, &dir, options);
			weap->minSpread = savedMin;
			weap->spread = savedSpread;
		}

		void UpdateForSession(TESObjectREFR* veh, Actor* driver, TESObjectREFR* target, float dt)
		{
			if (!veh) return;
			bool insane = InsaneMode::OwnsVehicle(veh->refID);
			if (!s_enabled && !insane) return;
			ShotState& st = StateFor(veh->refID);
			if (st.cooldown > 0) st.cooldown -= dt;
			if (st.reasonTimer > 0) st.reasonTimer -= dt;
			if (!target || !target->parentCell || target == veh) {
				Refuse(st, kRefuse_NoTarget, veh);
				return;
			}
			if (target->IsActor() && ((Actor*)target)->GetDead()) {
				Refuse(st, kRefuse_TargetDead, veh);
				return;
			}
			if (!driver) {
				Refuse(st, kRefuse_GhostRide, veh);
				return;
			}
			//process fields 0x114/0x118 only exist from middle high up
			if (driver->GetDead() || !driver->baseProcess
				|| driver->baseProcess->processLevel > 1 || driver == (Actor*)target) {
				Refuse(st, kRefuse_DriverNotReady, veh);
				return;
			}
			TESObjectWEAP* weap = nullptr;
			ContChangesEntry* info = driver->baseProcess->GetWeaponInfo();
			if (info && WeaponFire::GunUsable(info->type)) weap = (TESObjectWEAP*)info->type;
			if (!weap) weap = FallbackWeapon();
			if (!weap) {
				Refuse(st, kRefuse_NoWeapon, veh);
				return;
			}
			NiVector3 aim = target->position;
			aim.z += target->IsActor() ? 72.0f : 40.0f;
			NiVector3 vel = { 0, 0, 0 };
			if (st.hasPrev && st.prevTargetID == target->refID && dt > 0.0001f) {
				vel.x = (target->position.x - st.prevTarget.x) / dt;
				vel.y = (target->position.y - st.prevTarget.y) / dt;
				vel.z = (target->position.z - st.prevTarget.z) / dt;
				//a teleport frame reads as an absurd velocity, drop the lead
				if (vel.x * vel.x + vel.y * vel.y + vel.z * vel.z > 5000.0f * 5000.0f)
					vel = { 0, 0, 0 };
			}
			st.prevTarget = target->position;
			st.prevTargetID = target->refID;
			st.hasPrev = true;
			NiVector3 origin = veh->position;
			origin.z += kMuzzleHeight;
			float dx = aim.x - origin.x, dy = aim.y - origin.y, dz = aim.z - origin.z;
			float dist = sqrtf(dx * dx + dy * dy + dz * dz);
			if (dist > s_maxRange) {
				Refuse(st, kRefuse_TooFar, veh);
				return;
			}
			if (dist < s_minRange) {
				Refuse(st, kRefuse_TooClose, veh);
				return;
			}
			float projSpeed = weap->projectile ? weap->projectile->speed : 0;
			if (projSpeed > 100.0f) {
				float t = dist / projSpeed;
				if (t > kLeadMax) t = kLeadMax;
				aim.x += vel.x * t;
				aim.y += vel.y * t;
				aim.z += vel.z * t;
				dx = aim.x - origin.x;
				dy = aim.y - origin.y;
				dz = aim.z - origin.z;
				dist = sqrtf(dx * dx + dy * dy + dz * dz);
				if (dist < 1.0f) return;
			}
			float fwdX = sinf(veh->rotation.z), fwdY = cosf(veh->rotation.z);
			float flat = sqrtf(dx * dx + dy * dy);
			if (flat > 1.0f && (fwdX * dx + fwdY * dy) / flat < kConeCos) {
				Refuse(st, kRefuse_BehindCab, veh);
				return;
			}
			if (st.cooldown > 0) return;
			st.cooldown = insane ? InsaneModePolicy::kDriveByInterval : s_interval;
			st.lastReason = kRefuse_None;
			NiVector3 dir = { dx / dist, dy / dist, dz / dist };
			NiVector3 muzzle = { origin.x + dir.x * kMuzzleAdvance,
				origin.y + dir.y * kMuzzleAdvance, origin.z + dir.z * kMuzzleAdvance };
			FireShot(driver, weap, muzzle, dir, insane ? InsaneModePolicy::kDriveBySpread : s_spread);
			st.shots++;
			if (!insane)
				Log("driveby ai: shot %u veh %08X driver %08X weap %08X target %08X dist %.0f",
					st.shots, veh->refID, driver->refID, weap->refID, target->refID, dist);
		}

		void Forget(UInt32 vehID)
		{
			if (!vehID) return;
			for (UInt32 i = 0; i < s_stateCount; i++) {
				if (s_states[i].vehID != vehID) continue;
				s_states[i] = s_states[s_stateCount - 1];
				s_states[--s_stateCount] = ShotState();
				return;
			}
		}

		void Reset()
		{
			for (UInt32 i = 0; i < s_stateCount; i++) s_states[i] = ShotState();
			s_stateCount = 0;
			s_stamp = 0;
		}
	}
}

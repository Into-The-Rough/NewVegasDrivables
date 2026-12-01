#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "MissileFlightRuntime.h"
#include "MissileRideAccess.h"
#include "BombSight.h"
#include "ConfigMenu.h"
#include "DashboardRuntime.h"
#include "SceneApi.h"
#include "VehicleCombat.h"
#include "VehicleServiceAccess.h"
#include "Log.h"
#include "audio/CueApi.h"
#include "audio/LoopApi.h"
#include "audio/SoundPlayback.h"
#include <cmath>

namespace Drivables::MissileFlightRuntime
{
	constexpr UInt32 kBackblastLow = 0x000B60;
	constexpr float kDeniedGain = 0.398f;
	struct Flight { ShipWeapons::Shot shot; SoundHandle loop; };
	static Flight s_flights[ShipWeapons::kFlightCount] = {};
	static float s_rippleTimer = 0;
	static float s_rippleDir[3] = {};
	static UInt32 s_rippleTarget = 0;
	static UInt32 s_rippleHull = 0, s_rippleWeapon = 0;
	static unsigned s_rippleCount = 0, s_rippleShot = 0;
	static VertibirdHardpoints::Payload s_ripplePayload = VertibirdHardpoints::kGuided;

	static NiVector3 PodPosition(TESObjectREFR* vehicle)
	{
		UInt8* root = GetVehicleNode(vehicle);
		//native c-string lookup interns the name and checks the animation root before this node
		NiAVObject* node = root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)(root, "ProjectileNode") : nullptr;
		if (node) return node->m_transformWorld.translate;
		NiVector3 at = vehicle->position;
		at.z += 300.0f;
		return at;
	}

	bool Fire(TESObjectREFR* vehicle, TESForm* weapon, const float* direction,
		bool valid, UInt32 targetID, VertibirdHardpoints::Payload payload, bool loadedBomb)
	{
		MissileRideAccess::Token ride = MissileRideAccess::Capture(vehicle);
		UInt32 sourceID = ride.vehicleID;
		bool bomb = payload == VertibirdHardpoints::kNuke;
		NiVector3 pod = PodPosition(vehicle);
		ShipWeapons::LaunchOptions options;
		float release[3] = {};
		if (bomb) {
			if (!loadedBomb) {
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				TESForm* ammo = LookupForm(VertibirdHardpoints::kNukeAmmo);
				if (!pc || !ammo || RefItemCount(pc, ammo) < 1) return false;
			}
			NiVector3 origin;
			BombSight::Release(vehicle, origin, release, options.speed);
			options.overrideOrigin = true;
			options.origin = { origin.x, origin.y, origin.z };
			pod = origin;
			direction = release;
			valid = true;
		}
		ShipWeapons::Shot shot = MissileRideAccess::FireAimed(vehicle, weapon, direction, valid, targetID, options);
		//native projectile events may stop or replace this ride even when creation fails
		if (!MissileRideAccess::Resolve(ride)) return false;
		if (!shot.refID) {
			DashboardRuntime::MissileCue("FAIL", 1.2f);
			PlayOneShotVol("Data\\Sound\\fx\\drivables\\vertibird\\missile_denied.wav", kDeniedGain);
			return false;
		}
		vehicle = (TESObjectREFR*)LookupForm(sourceID);
		if (!bomb) if (TESForm* blast = LookupForm(SharedVehicleForm(kBackblastLow))) {
			//placeatme is cdecl with six stack arguments and can execute placed inventory scripts
			TESObjectREFR* fx = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*,
				UInt32, UInt32, UInt32, float))kAddr_PlaceAtMe)(vehicle, blast, 1, 0, 0, 0);
			if (!MissileRideAccess::Resolve(ride)) return false;
			if (fx) fx->position = pod;
		}
		MissileRideAccess::ApplyRecoil(bomb);
		PlayAttachedVehicleSound(bomb ? "Data\\Sound\\fx\\wpn\\fatman\\wpn_fatman_fire_3d.wav"
			: "Data\\Sound\\fx\\wpn\\missilelauncher\\fire\\wpn_missilelauncher_fire_3d.wav", 1.0f);
		if (!bomb) for (Flight& flight : s_flights) {
			if (flight.shot.refID) continue;
			flight.shot = shot;
			SoundPlayback::StartLoop3DAt(&flight.loop, "Data\\Sound\\fx\\drivables\\vertibird\\missile_motor_lp.wav", 1.0f, pod);
			break;
		}
		if (payload == VertibirdHardpoints::kGuided)
			MissileRideAccess::OnGuidedLaunch(sourceID, shot);
		if (bomb) BombSight::NoteRelease(shot.refID);
		Log("vertibird hardpoint fired: hull %08X fitting %s shot %u projectile %08X target %08X",
			sourceID, VertibirdHardpoints::Label(payload), shot.serial, shot.refID, targetID);
		if (bomb && !loadedBomb) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			TESForm* ammo = LookupForm(VertibirdHardpoints::kNukeAmmo);
			if (pc && ammo) RefRemoveItem(pc, ammo, 1);
		}
		return MissileRideAccess::Resolve(ride) != nullptr;
	}

	void Stop()
	{
		for (Flight& flight : s_flights) {
			if (flight.shot.refID) StopLoopHandle(flight.loop);
			flight.shot = {};
		}
		s_rippleTimer = 0;
		s_rippleTarget = 0;
		s_rippleCount = s_rippleShot = 0;
		s_rippleHull = s_rippleWeapon = 0;
		DashboardRuntime::ResetWeapons();
	}

	void Queue(UInt32 vehicleID, UInt32 weaponID, UInt32 targetID,
		VertibirdHardpoints::Payload payload, const float* direction)
	{
		s_rippleTarget = targetID;
		s_rippleHull = vehicleID;
		s_rippleWeapon = weaponID;
		s_ripplePayload = payload;
		s_rippleCount = VertibirdHardpoints::Rounds(payload) - 1;
		s_rippleShot = 1;
		for (int i = 0; i < 3; ++i) s_rippleDir[i] = direction[i];
		s_rippleTimer = VertibirdHardpoints::Interval(payload);
	}

	void CancelRipple()
	{
		s_rippleCount = 0;
	}

	bool Update(TESObjectREFR*& vehicle, PlayerCharacter*& player, float dt,
		VertibirdHardpoints::Payload currentPayload, bool gunStowed, bool mounting)
	{
		MissileRideAccess::Token ride = MissileRideAccess::Capture(vehicle);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return true;
		for (Flight& flight : s_flights) {
			if (!flight.shot.refID) continue;
			NiVector3 position;
			if (!ShipWeapons::Position(flight.shot, position)) {
				StopLoopHandle(flight.loop);
				flight.shot = {};
				continue;
			}
			if (flight.loop.soundKey == 0xFFFFFFFF) continue;
			SoundPlayback::SetPosition(flight.loop, position);
			float dx = position.x - pc->position.x;
			float dy = position.y - pc->position.y;
			float dz = position.z - pc->position.z;
			SoundPlayback::SetVolume(flight.loop,
				SoundPlayback::ListenerGain(sqrtf(dx * dx + dy * dy + dz * dz)));
		}
		if (ShipWeapons::TakeImpactCue(vehicle->refID)) {
			DashboardRuntime::MissileCue("IMPACT", 0.8f);
		}
		if (s_rippleCount) {
			if (ConfigMenu::IsOpen() || s_rippleHull != vehicle->refID || s_ripplePayload != currentPayload
				|| gunStowed || mounting || DriveByArmed(pc)) {
				s_rippleCount = 0;
				return true;
			}
			s_rippleTimer -= dt;
			if (s_rippleTimer > 0) return true;
			TESForm* weapon = LookupForm(s_rippleWeapon);
			UInt32 targetID = s_rippleTarget;
			float aim[3];
			VertibirdHardpoints::Spread(s_rippleDir, s_ripplePayload, s_rippleShot, aim);
			if (targetID) {
				NiVector3 target;
				if (!ShipWeapons::TargetPoint(targetID, target)) {
					Log("missile ripple cancelled: target %08X unavailable", targetID);
					s_rippleCount = 0;
					return true;
				}
				NiVector3 pod = PodPosition(vehicle);
				float dx = target.x - pod.x, dy = target.y - pod.y, dz = target.z - pod.z;
				float distance = sqrtf(dx * dx + dy * dy + dz * dz);
				if (!std::isfinite(distance) || distance < 1.0f) { s_rippleCount = 0; return true; }
				aim[0] = dx / distance; aim[1] = dy / distance; aim[2] = dz / distance;
			}
			--s_rippleCount;
			++s_rippleShot;
			s_rippleTimer = VertibirdHardpoints::Interval(s_ripplePayload);
			if (!weapon || weapon->typeID != kFormType_TESObjectWEAP) {
				s_rippleCount = 0;
				return true;
			}
			bool fired = Fire(vehicle, weapon, aim, true, targetID, s_ripplePayload);
			TESObjectREFR* current = MissileRideAccess::Resolve(ride);
			if (!current) return false;
			vehicle = current;
			player = PlayerCharacter::GetSingleton();
			if (!player) return false;
			if (!fired) s_rippleCount = 0;
		}
		return true;
	}
}

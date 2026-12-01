#include "VehicleProfiles.h"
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
#include "drivables/MissileWarning.h"
#include "drivables/InboundSlow.h"
#include "drivables/DashboardRuntime.h"
#include "drivables/Log.h"
#include "audio/SoundPlayback.h"
#include "drivables/ParachuteAccess.h"
#include "drivables/SceneApi.h"
#include "drivables/ShipWeapons.h"
#include <cmath>
#include <cstdio>

namespace Drivables::MissileWarning
{
	constexpr UInt32 kPlayerRefID = 0x14;
	constexpr UInt32 kFlareEffectLow = 0x000C6E;		//DrvFlare, the stun grenade flash with no force
	constexpr float kWarnPeriod = 0.55f;
	constexpr float kWarnHoldSeconds = 1.2f;		//the tone runs on this long after the last missile clears
	constexpr float kFlareBurst = 3;
	constexpr float kFlareSpacing = 0.25f;
	//the flares burst beside the hull where the chase camera sees them, then fall away
	//so a seduced missile dives under the hull
	constexpr float kFlareDrop = 60.0f;
	constexpr float kFlareFall = 240.0f;
	constexpr float kFlareTrail = 100.0f;
	constexpr float kFlareSide = 150.0f;
	constexpr float kDecoySeconds = 4.0f;
	//a two note warble of its own, the thermal cues are too short and quiet to carry over the rotors
	constexpr const char* kWarnSound = "Data\\Sound\\fx\\drivables\\vertibird\\thermal\\inbound.wav";
	constexpr const char* kFlareSound = "Data\\Sound\\fx\\drivables\\vertibird\\missile_denied.wav";

	static float s_warnTimer;
	static float s_cooldown;
	static float s_burstTimer;
	static unsigned s_burstLeft;
	static bool s_keyPrev;
	static bool s_inboundPrev;
	static bool s_inbound;
	static float s_warnHold;
	static Sound s_warnTone;

	bool Inbound() { return s_inbound; }

	//the same 2d path the thermal cues use, a positioned one-shot never reached the ear.
	//the warble loops for as long as a missile is on the ride, and a moment past it,
	//since a fast missile can arrive inside one repeat
	static void StopWarnTone()
	{
		if (s_warnTone.soundKey == 0xFFFFFFFF) return;
		ThisCall<bool>(0xAD88F0, &s_warnTone);
		s_warnTone = Sound();
	}

	static void StartWarnTone()
	{
		if (s_warnTone.soundKey != 0xFFFFFFFF) return;
		if (!SoundPlayback::StartCueLoop(s_warnTone, kWarnSound, s_cfgGlobal.missileWarnDb))
			Log("missile warning: tone unavailable %s", kWarnSound);
	}

	void Reset()
	{
		s_warnTimer = s_cooldown = s_burstTimer = 0;
		s_burstLeft = 0;
		s_keyPrev = s_inboundPrev = s_inbound = false;
		s_warnHold = 0;
		StopWarnTone();
		InboundSlow::Reset();
	}

	static void Pop(TESObjectREFR* veh, unsigned index)
	{
		TESForm* fx = LookupForm(SharedVehicleForm(kFlareEffectLow));
		if (!fx) return;
		float sh = std::sin(s_heading), ch = std::cos(s_heading);
		float back = kFlareTrail * (float)(index + 1);
		float side = index == 0 ? kFlareSide : index == 1 ? -kFlareSide : 0;
		NiVector3 at = { veh->position.x - sh * back + ch * side, veh->position.y - ch * back - sh * side,
			veh->position.z - kFlareDrop - kFlareFall * (float)index };
		TESObjectREFR* placed = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float))
			kAddr_PlaceAtMe)(veh, fx, 1, 0, 0, 0);
		if (placed) placed->position = at;
		if (index + 1 == (unsigned)kFlareBurst) ShipWeapons::Decoy(kPlayerRefID, at, kDecoySeconds, s_cfgGlobal.flareDecoyChance);
	}

	void Update(TESObjectREFR* veh, float dt)
	{
		if (!veh || !std::isfinite(dt) || dt < 0) return;
		s_warnTimer -= dt;
		s_cooldown -= dt;
		s_burstTimer -= dt;
		NiVector3 from;
		float seconds = 0;
		bool inbound = ShipWeapons::Inbound(kPlayerRefID, &from, &seconds);
		if (inbound && !s_inboundPrev) Log("missile warning: inbound on the player, %.1fs", seconds);
		s_inbound = inbound;
		s_inboundPrev = inbound;
		if (inbound) {
			s_warnHold = kWarnHoldSeconds;
			StartWarnTone();
		}
		else if (s_warnHold > 0) s_warnHold -= dt;
		else StopWarnTone();
		if (inbound && s_warnTimer <= 0) {
			s_warnTimer = kWarnPeriod;
			DashboardRuntime::MissileCue("INBOUND", kWarnPeriod);
		}
		bool key = RideControls::Held(RideControls::Action::Flare);
		bool press = key && !s_keyPrev;
		s_keyPrev = key;
		bool flared = false;
		if (press && s_mountPhase == 0) {
			if (s_cooldown > 0) DashboardRuntime::MissileCue("FL WAIT", 0.8f);
			else {
				flared = true;
				s_cooldown = s_cfgGlobal.flareCooldown;
				s_burstLeft = (unsigned)kFlareBurst;
				s_burstTimer = 0;
				DashboardRuntime::MissileCue("FLARES", 0.8f);
				PlayOneShotVol(kFlareSound, 1.0f, nullptr);
				Log("missile warning: flares, inbound %u", inbound ? 1u : 0u);
			}
		}
		if (s_burstLeft && s_burstTimer <= 0) {
			Pop(veh, (unsigned)kFlareBurst - s_burstLeft);
			s_burstLeft--;
			s_burstTimer = kFlareSpacing;
		}
		InboundSlow::Update(inbound, flared);
	}
}

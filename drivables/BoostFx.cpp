#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "drivables/Log.h"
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
#include "audio/LoopApi.h"
#include "audio/CueApi.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include <cmath>
#include "drivables/CoreState.h"
#include "drivables/CameraShakeApi.h"
#include "drivables/RideControls.h"
#include "drivables/BoostFx.h"

namespace Drivables::BoostFx
{
	//cdecl(strength, ramp up, start, ramp down, down start, const float centre[2], seconds), the
	//SetGlobalRadialBlur console path, 0 seconds holds until removed
	constexpr UInt32 kFunc_AddRadialBlur = 0x52A440;
	constexpr UInt32 kFunc_RemoveImodInstance = 0x5293F0;	//walks the live list, a stale pointer is a no-op
	//the vats projectile camera's streak
	constexpr float kBlurRampUp = 0.15f;
	constexpr float kBlurStart = 0.28f;
	constexpr int kBlurSteps = 5;
	constexpr float kEngageRate = 4.0f;
	constexpr float kReleaseRate = 2.5f;
	constexpr float kLoopFloorDb = -40.0f;

	static void* s_blur = nullptr;
	static int s_blurStep = 0;
	static float s_blend = 0;
	static UInt32 s_vehicle = 0;
	static bool s_active = false;
	static bool s_blocked = false;
	static bool s_key = false;
	static float s_charge = 100.0f;
	static float s_refused = 0;
	static Sound s_loop;

	//a live instance is never written, a new strength is a new instance
	static void Blur(int step, float strength)
	{
		if (step == s_blurStep) return;
		if (s_blur) CdeclCall(kFunc_RemoveImodInstance, s_blur);
		s_blur = nullptr;
		s_blurStep = step;
		if (step <= 0 || strength <= 0) return;
		const float centre[2] = { 0.5f, 0.5f };
		s_blur = ((void*(__cdecl*)(float, float, float, float, float, const float*, float))kFunc_AddRadialBlur)(
			strength * step / kBlurSteps, kBlurRampUp, kBlurStart, 0, 0, centre, 0);
	}

	static void StopLoop()
	{
		if (s_loop.soundKey != 0xFFFFFFFF) StopLoopHandle(s_loop);
		s_loop = Sound();
	}

	static void Cue(const char* path, float volume)
	{
		if (!SoundDisabled(path)) PlayAttachedVehicleSound(path, volume);
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		const VehicleSessionState& session = s_playerSession;
		const Config& config = session.cfg;
		if (!session.driving || !config.boostOn) {
			if (s_vehicle) Release();
			return;
		}
		bool key = RideControls::Held(RideControls::Action::Boost);
		if (s_vehicle != session.vehRefID) {
			if (s_vehicle) Release();
			s_vehicle = session.vehRefID;
			s_active = session.boostActive;
			s_blocked = session.boostBlocked;
			s_charge = session.boostCharge;
			s_key = key;
		}
		if (session.boostActive && !s_active) {
			Cue(config.sndBoostStart, 1.0f);
			if (config.boostShake > 0) TriggerCameraShake(config.boostShake, 0.35f, -0.6f, 0);
			Log("boost: engage %08X charge %.0f", session.vehRefID, session.boostCharge);
		}
		else if (!session.boostActive && s_active) {
			Cue(config.sndBoostEnd, 0.8f);
			Log("boost: release %08X charge %.0f", session.vehRefID, session.boostCharge);
		}
		//no gauge on a craft without instruments, the drive says when it is spent and when it is full
		if (session.boostBlocked && !s_blocked) {
			Cue(config.sndBoostSpent, 1.0f);
			Log("boost: spent %08X", session.vehRefID);
		}
		else if (session.boostBlocked && key && !s_key) Cue(config.sndBoostSpent, 0.5f);
		if (session.boostCharge >= 100.0f && s_charge < 100.0f) Cue(config.sndBoostReady, 0.8f);
		//a press that never engages names the gates it saw, once per press
		float refused = key && !session.boostBlocked && !session.boostActive ? s_refused + dt : 0;
		if (refused >= 0.25f && s_refused < 0.25f)
			Log("boost: key held without boost %08X engine %d airborne %d flight %d charge %.0f",
				session.vehRefID, session.engineDemand.running ? 1 : 0, session.airborne ? 1 : 0,
				session.flightAuthority ? 1 : 0, session.boostCharge);
		s_refused = refused;
		s_active = session.boostActive;
		s_blocked = session.boostBlocked;
		s_charge = session.boostCharge;
		s_key = key;

		s_blend += (s_active ? kEngageRate : -kReleaseRate) * dt;
		s_blend = s_blend < 0 ? 0 : s_blend > 1.0f ? 1.0f : s_blend;
		Blur((int)(s_blend * kBlurSteps + 0.5f), config.boostBlur);
		if (SoundDisabled(config.sndBoostLoop)) return;
		if (s_blend > 0 && s_loop.soundKey == 0xFFFFFFFF) StartLoopFile(&s_loop, config.sndBoostLoop, 0);
		if (s_loop.soundKey == 0xFFFFFFFF) return;
		if (s_blend <= 0) StopLoop();
		else {
			float db = 20.0f * std::log10(s_blend);
			SetLoopVolDb(s_loop, db < kLoopFloorDb ? kLoopFloorDb : db);
		}
	}

	void Release()
	{
		Blur(0, 0);
		StopLoop();
		s_blend = 0;
		s_vehicle = 0;
	}

	void Reset()
	{
		Release();
		s_active = s_blocked = s_key = false;
		s_charge = 100.0f;
		s_refused = 0;
	}
}

#include <windows.h>
#include "RideControls.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "nvse/GameData.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "nvse/GameUI.h"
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
#include "drivables/InboundSlow.h"
#include "drivables/MissileCamera.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::InboundSlow
{
	constexpr UInt32 kSetTimeMultiplier = 0xAA4DB0;
	constexpr UInt32 kTimeMultiplierCurrent = 0x11AC3A0;
	constexpr UInt32 kTimeMultiplierTarget = 0x11AC3A4;
	constexpr float kTimeTolerance = 0.0001f;
	constexpr float kEaseSeconds = 0.25f;		//real seconds over which time returns to full speed
	constexpr float kMaxRealStep = 0.1f;

	static bool s_owned, s_used, s_inboundPrev;
	static float s_elapsed, s_restore, s_lastSet, s_began;
	static LARGE_INTEGER s_clock, s_frequency;

	bool Active() { return s_owned; }
	static bool Allowed();
	static bool Defended();

	static float RealStep()
	{
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		if (!s_frequency.QuadPart) QueryPerformanceFrequency(&s_frequency);
		float step = s_clock.QuadPart && s_frequency.QuadPart
			? (float)(now.QuadPart - s_clock.QuadPart) / (float)s_frequency.QuadPart : 0;
		s_clock = now;
		return step > 0 && step < kMaxRealStep ? step : 0;
	}

	static void Set(float scale)
	{
		s_lastSet = scale;
		ThisCall<void>(kSetTimeMultiplier, TimeGlobal::Get(), scale, (char)1);
	}

	//the clock is only put back when it still reads what this window last set
	static void Release(const char* reason)
	{
		if (!s_owned) return;
		s_owned = false;
		bool restore = std::fabs(*(float*)kTimeMultiplierTarget - s_lastSet) < kTimeTolerance
			&& !VATSCameraData::Get()->mode;
		if (restore) Set(s_restore);
		Log("inbound slow: time %s (%s) after %.2fs", restore ? "restored" : "yielded", reason, s_elapsed);
	}

	static void Begin(float scale)
	{
		float current = *(float*)kTimeMultiplierCurrent, target = *(float*)kTimeMultiplierTarget;
		//another effect's slow clock stays its own
		if (!std::isfinite(current) || !std::isfinite(target)
			|| std::fabs(current - 1.0f) >= kTimeTolerance || std::fabs(target - 1.0f) >= kTimeTolerance) {
			Log("inbound slow: time unchanged current %.3f target %.3f", current, target);
			return;
		}
		s_restore = target;
		s_elapsed = 0;
		s_owned = true;
		Set(scale);
		Log("inbound slow: time %.2f for %.1fs", scale, s_cfgGlobal.inboundSlowSeconds);
	}

	void Reset()
	{
		Release("reset");
		s_used = s_inboundPrev = false;
		s_clock.QuadPart = 0;
	}

	void Update(bool inbound, bool flared)
	{
		float step = RealStep();
		bool edge = inbound && !s_inboundPrev;
		s_inboundPrev = inbound;
		if (!inbound) s_used = false;
		if (s_owned) {
			s_elapsed += step;
			float seconds = s_cfgGlobal.inboundSlowSeconds, scale = s_began;
			if (MissileCamera::Active()) { Release("missile camera"); return; }
			if (flared) { Release("flares"); return; }
			if (!inbound) { Release("missile cleared"); return; }
			if (s_elapsed >= seconds) { Release("elapsed"); return; }
			//the clock is read back so a window another effect has taken over is let go
			if (std::fabs(*(float*)kTimeMultiplierTarget - s_lastSet) >= kTimeTolerance) { Release("taken over"); return; }
			float remaining = seconds - s_elapsed;
			float eased = remaining < kEaseSeconds ? scale + (1.0f - scale) * (1.0f - remaining / kEaseSeconds) : scale;
			if (std::fabs(eased - s_lastSet) >= kTimeTolerance) Set(eased);
			return;
		}
		if (!edge || s_used || !Allowed() || !Defended()) return;
		s_used = true;
		s_began = s_cfgGlobal.inboundSlowScale;
		Begin(s_began);
	}

	static bool Allowed()
	{
		return s_cfgGlobal.inboundSlow && s_cfgGlobal.inboundSlowSeconds > 0
			&& s_cfgGlobal.inboundSlowScale > 0 && s_cfgGlobal.inboundSlowScale < 1.0f && !MissileCamera::Active();
	}

	//the clock is set so the missile's whole flight takes the window in real time, the
	//configured scale is the deepest it goes
	//the window exists to reach the flares, so only a player flying a rotorcraft gets one
	static bool Defended()
	{
		return s_playerSession.driving && IsVtolAircraft(s_playerSession.cfg);
	}

	void Launch(float flightSeconds)
	{
		if (s_owned || s_used || !Allowed() || !Defended() || !std::isfinite(flightSeconds) || flightSeconds <= 0) return;
		float scale = flightSeconds / s_cfgGlobal.inboundSlowSeconds;
		if (scale < s_cfgGlobal.inboundSlowScale) scale = s_cfgGlobal.inboundSlowScale;
		if (scale >= 1.0f) return;
		s_used = true;
		s_inboundPrev = true;
		s_began = scale;
		Begin(scale);
	}
}

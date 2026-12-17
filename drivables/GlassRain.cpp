#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "GlassRain.h"
#include "UserSettings.h"
#include "GlassRainPolicy.h"
#include "RoadWetness.h"
#include "PostFx.h"
#include "Log.h"
#include <Windows.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Drivables::GlassRain {
	static GlassRainPolicy::Tuning s_tuning;
	static float s_wet = 0, s_seconds = 0, s_run = 0;
	static bool s_shown = false;

	static float Read(const char* path, const char* key, float fallback, float low, float high)
	{
		char text[32];
		if (!GetPrivateProfileStringA("Glass", key, "", text, sizeof text, path)) return fallback;
		float value = static_cast<float>(std::atof(text));
		return std::isfinite(value) && value >= low && value <= high ? value : fallback;
	}

	void LoadTuning()
	{
		char path[MAX_PATH];
		DWORD length = GetModuleFileNameA(nullptr, path, sizeof path);
		char* slash = length && length < sizeof path ? std::strrchr(path, '\\') : nullptr;
		if (!slash) return;
		slash[1] = 0;
		if (strcat_s(path, "Data\\config\\DrivablesWeather.ini")) return;
		GlassRainPolicy::Tuning tuning;
		tuning.enabled = GetPrivateProfileIntA("Glass", "bGlassRain", tuning.enabled, path) != 0;
		tuning.strength = Read(path, "fGlassRainStrength", tuning.strength, 0.0f, 1.0f);
		tuning.wetSeconds = Read(path, "fGlassWetSeconds", tuning.wetSeconds, 0.0f, 600.0f);
		tuning.drySeconds = Read(path, "fGlassDrySeconds", tuning.drySeconds, 0.0f, 600.0f);
		tuning.holdSpeed = Read(path, "fGlassHoldSpeed", tuning.holdSpeed, 0.0f, 200.0f);
		tuning.blowSpeed = Read(path, "fGlassBlowSpeed", tuning.blowSpeed, 0.0f, 200.0f);
		tuning.runDown = Read(path, "fGlassRunDown", tuning.runDown, 0.0f, 5.0f);
		tuning.runUp = Read(path, "fGlassRunUp", tuning.runUp, 0.0f, 5.0f);
		s_tuning = tuning;
		Log("glass rain: %s, strength %.2f, wet %.0fs dry %.0fs, drops held from %.0f and blown at %.0f m/s, run %.2f down %.2f up",
			tuning.enabled ? "on" : "off", tuning.strength, tuning.wetSeconds, tuning.drySeconds, tuning.holdSpeed,
			tuning.blowSpeed, tuning.runDown, tuning.runUp);
	}

	void Update(bool glazed, float speed, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		if (!std::isfinite(speed)) speed = 0;
		s_wet = GlassRainPolicy::Wet(s_wet, RoadWetness::Raining(), dt, s_tuning);
		if (UserSettings::PotatoMode()) {
			if (s_shown) Hide();
			return;
		}
		float air = GlassRainPolicy::Air(speed, s_tuning);
		float rate = GlassRainPolicy::Rate(air, s_tuning);
		s_seconds = GlassRainPolicy::Wrap(s_seconds + dt);
		s_run = GlassRainPolicy::Wrap(s_run + rate * dt);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		float shown = GlassRainPolicy::Shown(s_wet, glazed && pc && !pc->IsThirdPerson(), s_tuning);
		if ((shown > 0) != s_shown) {
			s_shown = shown > 0;
			Log("glass rain: %s, wet %.2f, air %.2f at %.1f m/s", s_shown ? "shown" : "hidden", s_wet, air, speed);
		}
		PostFx::SetGlassRain(shown, s_seconds, s_run, air, GlassRainPolicy::Trail(rate, s_tuning));
	}

	void Hide()
	{
		if (s_shown) {
			s_shown = false;
			Log("glass rain: hidden, the game stands still");
		}
		PostFx::SetGlassRain(0, s_seconds, s_run, 0, 0);
	}

	void Reset()
	{
		s_wet = s_seconds = s_run = 0;
		s_shown = false;
		PostFx::SetGlassRain(0, 0, 0, 0, 0);
	}
}

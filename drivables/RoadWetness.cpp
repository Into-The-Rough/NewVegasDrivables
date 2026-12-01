#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "RoadWetness.h"
#include "HorseCoatWeather.h"
#include "Log.h"
#include <Windows.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Drivables::RoadWetness {
	constexpr float kSampleSeconds = 0.25f;
	static float s_sample = 0;
	static bool s_raining = false;

	static float Read(const char* path, const char* key, float fallback, float low, float high)
	{
		char text[32];
		if (!GetPrivateProfileStringA("Wet", key, "", text, sizeof text, path)) return fallback;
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
		Tuning tuning;
		tuning.grip[0] = Read(path, "fWetGripSoft", tuning.grip[0], 0.2f, 1.0f);
		tuning.grip[1] = Read(path, "fWetGripHard", tuning.grip[1], 0.2f, 1.0f);
		tuning.grip[2] = Read(path, "fWetGripMetal", tuning.grip[2], 0.2f, 1.0f);
		tuning.grip[3] = Read(path, "fWetGripWood", tuning.grip[3], 0.2f, 1.0f);
		tuning.steeringShare = Read(path, "fWetSteeringShare", tuning.steeringShare, 0.0f, 1.0f);
		tuning.tractionAid = Read(path, "fWetTractionAid", tuning.tractionAid, 0.0f, 1.0f);
		tuning.tractionSlip = Read(path, "fWetTractionSlip", tuning.tractionSlip, 0.2f, 3.0f);
		tuning.soakSeconds = Read(path, "fWetSoakSeconds", tuning.soakSeconds, 0.0f, 3600.0f);
		tuning.drySeconds = Read(path, "fWetDrySeconds", tuning.drySeconds, 0.0f, 3600.0f);
		g_tuning = tuning;
		Log("road wetness: grip soft %.2f hard %.2f metal %.2f wood %.2f, steering share %.2f, traction aid %.2f holding %.2f, soak %.0fs dry %.0fs",
			tuning.grip[0], tuning.grip[1], tuning.grip[2], tuning.grip[3], tuning.steeringShare, tuning.tractionAid, tuning.tractionSlip, tuning.soakSeconds,
			tuning.drySeconds);
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		s_sample -= dt;
		if (s_sample <= 0) {
			s_sample = kSampleSeconds;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			Sky* sky = Sky::Get();
			bool outside = pc && pc->parentCell && !pc->parentCell->IsInterior();
			bool raining = outside && HorseCoatWeather::Raining();
			if (raining != s_raining) {
				s_raining = raining;
				//with no weather on the way out nothing blended in, the rain was already here or was set
				bool set = !sky || !sky->transWeather;
				if (set) g_amount = raining ? 1.0f : 0.0f;
				Log("road wetness: rain %s, %s", raining ? "on" : "off", set ? "set at once" : "blending");
			}
		}
		g_amount = Advance(g_amount, s_raining, dt, g_tuning);
	}

	bool Raining() { return s_raining; }

	void Reset()
	{
		g_amount = 0;
		s_sample = 0;
		s_raining = false;
	}
}

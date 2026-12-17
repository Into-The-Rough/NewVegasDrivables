#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "RaceFloodlights.h"
#include "UserSettings.h"
#include "RaceFloodlightPolicy.h"
#include "Racing.h"
#include "HeadlightRuntime.h"
#include "VehicleProfiles.h"
#include "SceneApi.h"
#include "Log.h"
#include "internal/netimmerse.h"
#include <Windows.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Drivables::RaceFloodlights {
	using namespace RaceFloodlightPolicy;
	//the arena mast's record lends the base form
	constexpr UInt32 kLightForm = 0x000DFD;
	//seconds for the lamps to come up at dusk, and how far off the course the player is before it is searched again
	constexpr float kWarmSeconds = 2.0f, kLost = 3000.0f;
	//the scene's lists of what each lamp lights are refreshed this often, not every frame
	constexpr float kRefreshSeconds = 0.066f;

	static Tuning s_tuning;
	static NiPointLight* s_lamps[kMaxLamps];
	static bool s_tried = false, s_lit = false;
	static float s_warm = 0, s_along = 0, s_refresh = 0;

	static float Read(const char* path, const char* key, float fallback, float low, float high)
	{
		char text[32];
		if (!GetPrivateProfileStringA("Night", key, "", text, sizeof text, path)) return fallback;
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
		tuning.spacing = Read(path, "fFloodlightSpacing", tuning.spacing, 500.0f, 20000.0f);
		tuning.height = Read(path, "fFloodlightHeight", tuning.height, 100.0f, 6000.0f);
		tuning.radius = Read(path, "fFloodlightRadius", tuning.radius, 500.0f, 20000.0f);
		tuning.strength = Read(path, "fFloodlightStrength", tuning.strength, 0.0f, 10.0f);
		tuning.lamps = static_cast<unsigned>(Read(path, "iFloodlights", static_cast<float>(tuning.lamps), 0.0f, kMaxLamps));
		tuning.red = Read(path, "fFloodlightRed", tuning.red, 0.0f, 1.0f);
		tuning.green = Read(path, "fFloodlightGreen", tuning.green, 0.0f, 1.0f);
		tuning.blue = Read(path, "fFloodlightBlue", tuning.blue, 0.0f, 1.0f);
		s_tuning = tuning;
		Log("race floodlights: %u lamps every %.0f at %.0f high, reach %.0f, strength %.2f", tuning.lamps, tuning.spacing,
			tuning.height, tuning.radius, tuning.strength);
	}

	static bool Ready()
	{
		if (s_tried) return s_lamps[0] != nullptr;
		s_tried = true;
		TESForm* form = LookupForm(SharedVehicleForm(kLightForm));
		if (!form || form->typeID != kFormType_TESObjectLIGH) {
			Log("race floodlights: light record missing, the course stays unlit");
			return false;
		}
		for (NiPointLight*& lamp : s_lamps) lamp = CreateStandaloneHeadlight((TESObjectLIGH*)form, s_tuning.radius, 0);
		return s_lamps[0] != nullptr;
	}

	static void Dark()
	{
		if (s_lit) {
			for (NiPointLight* lamp : s_lamps) PlaceStandaloneLight(lamp, nullptr);
			Log("race floodlights: off");
		}
		s_lit = false;
	}

	//the player's place along the course, searched across the whole of it when the last place no longer holds
	static float Along(const RaceCore::Track& track, const RaceCore::Point& p)
	{
		RaceCore::Sample sample = RaceCore::Project(track, p, s_along);
		if (sample.error > kLost) {
			float reach = 40.0f * track.length / track.count;
			for (float hint = 0; hint < track.length; hint += reach) {
				RaceCore::Sample other = RaceCore::Project(track, p, hint);
				if (other.error < sample.error) sample = other;
			}
		}
		return sample.distance;
	}

	void Update(float dt)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		const RaceCore::Track* track = Racing::LoadedCourse();
		bool wanted = !UserSettings::PotatoMode() && pc && pc->parentCell && track && track->count > 1 && track->length > 0 && s_tuning.lamps
			&& s_tuning.strength > 0 && AutomaticHeadlightsWanted(pc);
		if (!std::isfinite(dt) || dt <= 0) return;
		s_warm = Warm(s_warm, wanted, dt / kWarmSeconds);
		if (!track || !pc || !(s_warm > 0) || !Ready()) {
			Dark();
			return;
		}
		s_refresh -= dt;
		if (s_refresh > 0) return;
		s_refresh = kRefreshSeconds;
		s_along = Along(*track, {pc->position.x, pc->position.y, pc->position.z});
		Layout layout = Lay(s_tuning, track->length, s_along);
		if (!s_lit) {
			RaceCore::Point p = RaceCore::At(*track, s_along).p;
			Log("race floodlights: on, player %.0f along a course of %.0f, road there at %.0f/%.0f/%.0f, player at %.0f/%.0f/%.0f",
				s_along, track->length, p.x, p.y, p.z, pc->position.x, pc->position.y, pc->position.z);
		}
		for (unsigned i = 0; i < kMaxLamps; ++i) {
			NiPointLight* lamp = s_lamps[i];
			if (!lamp) continue;
			if (i >= layout.lamps) {
				PlaceStandaloneLight(lamp, nullptr);
				continue;
			}
			Slot slot = SlotFor(layout, i);
			RaceCore::Point p = RaceCore::At(*track, slot.distance).p;
			NiVector3 at(p.x, p.y, p.z + s_tuning.height);
			lamp->diffuseColor = NiColor(s_tuning.red, s_tuning.green, s_tuning.blue);
			lamp->radius = s_tuning.radius;
			lamp->fadeValue = s_tuning.strength * slot.level * s_warm;
			PlaceStandaloneLight(lamp, lamp->fadeValue > 0 ? &at : nullptr);
		}
		s_lit = true;
	}

	void Reset()
	{
		Dark();
		s_warm = 0;
		s_along = 0;
		s_refresh = 0;
	}
}

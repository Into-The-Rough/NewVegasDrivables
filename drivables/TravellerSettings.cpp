#include <windows.h>
#include "TravellerSettings.h"
#include "Log.h"
#include "UserSettings.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Drivables::TravellerSettings
{
	constexpr const char* kSection = "MountedTravellers";
	static Values s_current, s_requested;
	static std::vector<std::string> s_plugins, s_factions;
	static bool s_pending = false, s_reloaded = false, s_saved = true;

	static float Chance(float value)
	{
		return !std::isfinite(value) ? 10.0f : value < 0 ? 0.0f : value > 100 ? 100.0f : value;
	}

	static void Split(const char* text, std::vector<std::string>& list)
	{
		list.clear();
		while (*text) {
			while (*text == ',' || *text == ' ' || *text == '\t') ++text;
			const char* first = text;
			while (*text && *text != ',') ++text;
			const char* end = text;
			while (end > first && (end[-1] == ' ' || end[-1] == '\t')) --end;
			if (end > first) list.emplace_back(first, end);
		}
	}

	static bool Write(const Values& values)
	{
		char chance[32];
		sprintf_s(chance, "%g", Chance(values.chance));
		UserSettings::Set(UserSettings::kTravellersEnabled, values.enabled ? "1" : "0");
		UserSettings::Set(UserSettings::kTravellersCivilian, values.civilian ? "1" : "0");
		UserSettings::Set(UserSettings::kTravellersNCR, values.ncr ? "1" : "0");
		UserSettings::Set(UserSettings::kTravellersLegion, values.legion ? "1" : "0");
		UserSettings::Set(UserSettings::kTravellersChance, chance);
		return UserSettings::Flush();
	}

	void Reload()
	{
		char path[MAX_PATH] = {};
		if (!UserSettings::ConfigPath(UserSettings::kTrafficFile, path)) {
			s_saved = false;
			Log("travellers: cannot read traffic settings path");
			return;
		}
		s_current.enabled = UserSettings::ReadInt(UserSettings::kTravellersEnabled) != 0;
		s_current.civilian = UserSettings::ReadInt(UserSettings::kTravellersCivilian) != 0;
		s_current.ncr = UserSettings::ReadInt(UserSettings::kTravellersNCR) != 0;
		s_current.legion = UserSettings::ReadInt(UserSettings::kTravellersLegion) != 0;
		s_current.chance = Chance(UserSettings::ReadFloat(UserSettings::kTravellersChance));
		char list[8192];
		GetPrivateProfileStringA(kSection, "sPlugins", "TLD_Travelers.esm,FalloutNV.esm", list, sizeof list, path);
		Split(list, s_plugins);
		GetPrivateProfileStringA(kSection, "sFactions", "", list, sizeof list, path);
		Split(list, s_factions);
		s_requested = s_current;
		s_pending = false;
		s_reloaded = true;
		Log("travellers: enabled %u civilians %u ncr %u legion %u chance %.1f plugins %u factions %u",
			s_current.enabled, s_current.civilian, s_current.ncr, s_current.legion, s_current.chance,
			(unsigned)s_plugins.size(), (unsigned)s_factions.size());
	}

	void Init() { Reload(); }

	void Queue(const Values& values)
	{
		s_requested = values;
		s_requested.chance = Chance(values.chance);
		s_pending = true;
	}

	bool ProcessPending()
	{
		bool changed = s_reloaded;
		s_reloaded = false;
		if (!s_pending) return changed;
		LogScope scope;
		s_current = s_requested;
		s_pending = false;
		s_saved = Write(s_current);
		Log("travellers: settings applied, saved %u", s_saved);
		return true;
	}

	const Values& Current() { return s_current; }
	const Values& Requested() { return s_pending ? s_requested : s_current; }
	const std::vector<std::string>& Plugins() { return s_plugins; }
	const std::vector<std::string>& Factions() { return s_factions; }
	bool Pending() { return s_pending; }
	bool Saved() { return s_saved; }
}

#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "WorldProfiles.h"
#include "FormSpec.h"
#include "RideShares.h"
#include "SceneApi.h"
#include "Log.h"
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace Drivables::WorldProfiles {
	constexpr const char* kPrefix = "World.";

	struct Profile {
		std::string worldSpec;
		std::vector<std::string> riderSpecs;
		std::vector<UInt32> riders;
		RideShares::Table shares;
		bool hasShares = false;
		float fuelMin = -1, fuelMax = -1;
		UInt32 world = 0;
	};

	static std::vector<Profile> s_profiles;
	static bool s_resolved = false;
	static UInt32 s_world = 0;
	static const Profile* s_current = nullptr;

	void ReadSettings(const char* path)
	{
		RideShares::SetWorldTable(nullptr);
		s_profiles.clear();
		s_resolved = false;
		s_world = 0;
		s_current = nullptr;
		static char names[8192];
		DWORD length = GetPrivateProfileSectionNamesA(names, sizeof names, path);
		for (const char* name = names; length && *name; name += strlen(name) + 1) {
			if (_strnicmp(name, kPrefix, strlen(kPrefix)) != 0) continue;
			Profile profile;
			profile.worldSpec = RideShares::Trim(name + strlen(kPrefix));
			if (profile.worldSpec.empty()) continue;
			char value[1024];
			GetPrivateProfileStringA(name, "sRiders", "", value, sizeof value, path);
			FormSpec::Split(value, profile.riderSpecs);
			GetPrivateProfileStringA(name, "sRideShares", "", value, sizeof value, path);
			if (*value) {
				unsigned bad = RideShares::Parse(value, profile.shares);
				profile.hasShares = !profile.shares.groups.empty();
				if (bad) Log("world %s: sRideShares skipped %u malformed pairs", profile.worldSpec.c_str(), bad);
			}
			GetPrivateProfileStringA(name, "fFactionFuelMin", "", value, sizeof value, path);
			if (*value) profile.fuelMin = (float)atof(value);
			GetPrivateProfileStringA(name, "fFactionFuelMax", "", value, sizeof value, path);
			if (*value) profile.fuelMax = (float)atof(value);
			if (!(profile.fuelMin >= 0) || !(profile.fuelMin <= 1)) profile.fuelMin = -1;
			if (profile.fuelMin >= 0 && (!(profile.fuelMax >= profile.fuelMin) || profile.fuelMax > 1)) profile.fuelMax = profile.fuelMin;
			Log("world %s: %u rider specs, %s", profile.worldSpec.c_str(), (UInt32)profile.riderSpecs.size(),
				profile.hasShares ? "own ride shares" : "global ride shares");
			s_profiles.push_back(profile);
		}
	}

	//editor ids resolve lazily, the runtime map is only complete once data has loaded
	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		for (Profile& profile : s_profiles) {
			TESForm* world = FormSpec::Resolve(profile.worldSpec);
			profile.world = world && world->typeID == kFormType_TESWorldSpace ? world->refID : 0;
			if (!profile.world) Log("world %s: worldspace not loaded, its profile is idle", profile.worldSpec.c_str());
			profile.riders.clear();
			for (const std::string& spec : profile.riderSpecs) {
				TESForm* form = FormSpec::Resolve(spec);
				bool rider = form
					&& (form->typeID == kFormType_TESNPC || form->typeID == kFormType_TESLevCharacter);
				if (rider) profile.riders.push_back(form->refID);
				else if (profile.world) Log("world %s: rider '%s' is not a loaded npc or leveled npc list", profile.worldSpec.c_str(), spec.c_str());
			}
		}
	}

	void Update()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		UInt32 id = world ? world->refID : 0;
		if (!id || id == s_world) return;
		Resolve();
		s_world = id;
		s_current = nullptr;
		for (const Profile& profile : s_profiles)
			if (profile.world == id) s_current = &profile;
		RideShares::SetWorldTable(s_current && s_current->hasShares ? &s_current->shares : nullptr);
		if (s_current)
			Log("world %08X: %s profile, %u riders, %s", id, s_current->worldSpec.c_str(), (UInt32)s_current->riders.size(),
				s_current->hasShares ? "own ride shares" : "global ride shares");
	}

	float FactionFuelShare()
	{
		if (!s_current || s_current->fuelMin < 0) return -1;
		float roll = (float)rand() / ((float)RAND_MAX + 1.0f);
		return s_current->fuelMin + (s_current->fuelMax - s_current->fuelMin) * roll;
	}

	TESForm* PickRider()
	{
		if (!s_current || s_current->riders.empty()) return nullptr;
		return LookupForm(s_current->riders[rand() % s_current->riders.size()]);
	}
}

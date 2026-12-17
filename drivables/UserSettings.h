#pragma once

#include <string>

//the one player settings file, never shipped, so under MO2 it always lands in overwrite
namespace Drivables::UserSettings {
	constexpr const char* kFileName = "NewVegasDrivables_settings.ini";
	constexpr const char* kTrafficFile = "DrivablesTraffic.ini";

	//a player setting layered over a shipped ini: the user file, then the shipped file, then fallback
	struct Key {
		const char* section;
		const char* key;
		const char* shipped;
		const char* fallback;
	};

	constexpr Key kTravellersEnabled = {"MountedTravellers", "bEnabled", kTrafficFile, "1"};
	constexpr Key kTravellersCivilian = {"MountedTravellers", "bCivilianHorses", kTrafficFile, "1"};
	constexpr Key kTravellersNCR = {"MountedTravellers", "bNCRHorses", kTrafficFile, "1"};
	constexpr Key kTravellersLegion = {"MountedTravellers", "bLegionHorses", kTrafficFile, "1"};
	constexpr Key kTravellersChance = {"MountedTravellers", "fHorseGroupChance", kTrafficFile, "15"};
	constexpr Key kTrafficDensity = {"Traffic", "iDensity", kTrafficFile, "1"};
	constexpr Key kTrafficEnabled = {"Traffic", "bTraffic", kTrafficFile, "1"};
	constexpr Key kTrafficRides = {"Traffic", "iRides", kTrafficFile, "0"};
	//empty falls back to the shipped [Traffic] sRideShares, which RideShares reads with its own default
	constexpr Key kTrafficShares = {"Traffic", "sRideShares", kTrafficFile, ""};
	constexpr Key kJourneys = {"Journeys", "bJourneys", kTrafficFile, "1"};

	//the F10 keys older versions wrote into the shipped DrivablesTraffic.ini
	constexpr Key kTrafficKeys[] = {kTravellersEnabled, kTravellersCivilian, kTravellersNCR, kTravellersLegion,
		kTravellersChance, kTrafficDensity, kJourneys};
	constexpr const char* kTrafficMigration = "bTrafficKeys";

	//<game folder>\Data\config\<name>, never the working directory
	bool ConfigPath(const char* name, char* path, size_t size);

	template<size_t N>
	bool ConfigPath(const char* name, char (&path)[N]) { return ConfigPath(name, path, N); }

	//player files saved under the mod's DrivablesNVSE name are copied to their own names once
	void CarryOldNames();

	std::string Read(const Key& key);
	int ReadInt(const Key& key);
	float ReadFloat(const Key& key);
	//a value equal to the shipped layer is dropped from the user file so it follows later defaults
	void Set(const Key& key, const char* value);
	void Put(const char* section, const char* key, const char* value);
	void Erase(const char* section, const char* key);
	//the sections this module keeps, other readers of the file skip them
	bool Owned(const char* section);
	//writes every marked change in one replace, false keeps them marked
	bool Flush();
	bool Dirty();
	bool PotatoMode();
	bool SetPotatoMode(bool enabled);
	//a .tmp beside the target then one rename, no write-through
	bool WriteText(const char* path, const std::string& text);
}

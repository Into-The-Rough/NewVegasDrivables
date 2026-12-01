#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "JourneyContent.h"
#include "JourneyLedger.h"
#include "SceneApi.h"
#include "Racing.h"
#include "Log.h"
#include "UserSettings.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

namespace Drivables::JourneyContent
{
	constexpr const char* kJourneys = ".\\Data\\config\\drivables\\journeys\\";
	constexpr const char* kIndex = ".\\Data\\config\\drivables\\journeys\\catalogues.ini";
	constexpr const char* kLegacyManifest = ".\\Data\\config\\drivables\\journeys\\novac188.ini";
	constexpr const char* kGeneratedManifest = ".\\Data\\config\\drivables\\journeys\\novac188-auto.ini";
	//the journey quest and the four shared stop markers placed by New Vegas Drivables.esm
	constexpr const char* kPlugin = "New Vegas Drivables.esm";
	constexpr unsigned kQuest = 0x47B41E, kMarkers[2][2] = { { 0x47B41F, 0x47B420 }, { 0x47B421, 0x47B422 } };
	constexpr unsigned kMaxTrips = 512;

	struct World {
		unsigned id = 0;
		std::vector<Catalogue> catalogues;
		std::vector<std::string> directories;
		std::vector<Trip> trips;
		const char* manifest = kGeneratedManifest;
		bool legacy = false;
		const char* failure = "Journey road data is unavailable.";
	};

	//catalogues and trip roads never change while the game runs, so each world builds once a session
	static std::deque<World> s_worlds;
	static World* s_active = nullptr;
	static Catalogue s_noCatalogue;
	static Trip s_none;
	static unsigned s_selected = 0, s_requested = 0;
	static bool s_loaded = false;
	static bool s_enabled = true, s_settingsLoaded = false;
	static Settings s_population;
	static char s_directory[260] = {};
	static const char* s_failure = "Journey road data is unavailable.";

	static bool Reject(const char* reason)
	{
		s_failure = reason;
		if (s_active) s_active->failure = reason;
		const char* manifest = s_active ? s_active->manifest : kGeneratedManifest;
		Log("journey: %s (%s)", reason, s_directory[0] ? s_directory : manifest);
		return false;
	}
	static unsigned FormOf(const char* value)
	{
		char copy[260];
		snprintf(copy, sizeof copy, "%s", value);
		char* colon = strchr(copy, ':');
		if (!colon || !colon[1]) return 0;
		*colon++ = 0;
		char* end = nullptr;
		unsigned long low = strtoul(colon, &end, 16);
		return end && !*end && low && low <= 0xFFFFFF ? Racing::ResolveForm(copy, low) : 0;
	}
	static unsigned Form(const char* section, const char* key, const char* file)
	{
		char value[260] = {};
		GetPrivateProfileStringA(section, key, "", value, sizeof value, file);
		return FormOf(value);
	}
	static bool Point(const char* section, const char* key, const char* file, float* out)
	{
		char value[260] = {};
		GetPrivateProfileStringA(section, key, "", value, sizeof value, file);
		char* end = nullptr;
		float x = strtof(value, &end);
		if (!end || *end != ',') return false;
		float y = strtof(end + 1, &end);
		if (!end || *end != ',') return false;
		float z = strtof(end + 1, &end);
		if (!end || *end || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
		out[0] = x; out[1] = y; out[2] = z;
		return true;
	}
	static TESObjectREFR* Reference(unsigned id)
	{
		TESForm* f = id ? LookupForm(id) : nullptr;
		if (!f || !f->GetIsReference()) return nullptr;
		auto ref = static_cast<TESObjectREFR*>(f);
		return ref->IsDeleted() || ref->GetDisabled() ? nullptr : ref;
	}
	static bool Marker(unsigned id, unsigned world, bool placed)
	{
		TESForm* f = id ? LookupForm(id) : nullptr;
		if (!f || !f->GetIsReference()) {
			Log("journey: missing stop reference %08X", id);
			return Reject("A journey stop reference is missing.");
		}
		auto ref = static_cast<TESObjectREFR*>(f);
		if (ref->IsDeleted() || ref->GetDisabled()) return Reject("A journey stop is disabled or deleted.");
		TESWorldSpace* parent = ref->GetParentWorld();
		Log("journey: stop %08X loaded-cell %08X world %08X expected %08X", id,
			ref->parentCell ? ref->parentCell->refID : 0, parent ? parent->refID : 0, world);
		//a shared marker is moved into the trip's world when the trip is chosen
		if (!placed) return parent != nullptr || Reject("A journey stop has no world.");
		return parent && parent->refID == world ? true : Reject("A journey stop is in another world or has no world.");
	}
	static bool Road(Trip& trip, unsigned direction, const char* path)
	{
		FILE* file = nullptr;
		fopen_s(&file, path, "r");
		if (!file) {
			Log("journey: cannot open road %s", path);
			return Reject("A journey road file could not be opened.");
		}
		auto& route = trip.roads[direction];
		route.nodes.clear();
		trip.lanes[direction] = {};
		char line[256];
		bool valid = true;
		unsigned lineNumber = 0;
		while (fgets(line, sizeof line, file)) {
			++lineNumber;
			if (line[0] == '#' || line[0] == ';' || line[0] == '\n' || line[0] == '\r') continue;
			RoadSectionFollow::Node node;
			unsigned passing = 0;
			char extra = 0;
			if (sscanf_s(line, "%f %f %f %f %f %f %u %c", &node.point.x, &node.point.y, &node.point.z,
				&node.halfWidth, &node.heightTolerance, &node.speedLimit, &passing, &extra, 1u) != 7
				|| passing > 1 || route.nodes.size() >= 4096) {
				Log("journey: malformed road %s line %u", path, lineNumber);
				valid = false; break;
			}
			node.passing = passing != 0;
			route.nodes.push_back(node);
		}
		valid = valid && !ferror(file);
		fclose(file);
		if (!valid) return Reject("A journey road file could not be read.");
		//riders both ways share these roads, each keeps to its own side so two never meet nose to nose
		route.keepRight = true;
		if (const char* reason = RoadSectionFollow::Prepare(route)) {
			Log("journey: road %s rejected: %s", path, reason);
			return Reject("A journey road has invalid points.");
		}
		auto& times = trip.travelSeconds[direction];
		times.assign(route.nodes.size(), 0);
		for (unsigned i = 1; i < times.size(); ++i)
			times[i] = times[i - 1] + (route.distance[i] - route.distance[i - 1]) / (70 * std::fmin(trip.cruise, route.nodes[i - 1].speedLimit));
		for (unsigned end = 0; end < 2; ++end) {
			const float* parking = trip.stops[end ^ direction].parkingAt;
			const auto& point = end ? route.nodes.back().point : route.nodes.front().point;
			if (std::hypot(point.x-parking[0], point.y-parking[1]) > 120 || std::fabs(point.z-parking[2]) > 120) {
				Log("journey: road %s endpoint %u does not meet parking %.0f/%.0f/%.0f", path, end, parking[0], parking[1], parking[2]);
				return Reject("A journey road does not meet its parking stop.");
			}
		}
		return true;
	}
	static bool LoadRoads(World& w, Trip& trip)
	{
		if (trip.roads[0].ready && trip.roads[1].ready) return true;
		char path[2][300];
		const char* directory = trip.line < w.directories.size() ? w.directories[trip.line].c_str() : "";
		if (!directory[0]) {
			sprintf_s(path[0], "%s%s-0.txt", kJourneys, w.legacy ? "novac188" : "novac188-auto");
			sprintf_s(path[1], "%s%s-1.txt", kJourneys, w.legacy ? "novac188" : "novac188-auto");
		} else {
			char section[16];
			sprintf_s(section, "Trip%u", trip.index);
			char name[2][120] = {};
			GetPrivateProfileStringA(section, "sOutward", "", name[0], sizeof name[0], directory);
			GetPrivateProfileStringA(section, "sReturn", "", name[1], sizeof name[1], directory);
			for (unsigned i = 0; i < 2; ++i) {
				if (!name[i][0] || strpbrk(name[i], "\\/:")) return Reject("A journey road file name is invalid.");
				const char* slash = strrchr(directory, '\\');
				sprintf_s(path[i], "%.*s%s", int(slash - directory + 1), directory, name[i]);
			}
		}
		return Road(trip, 0, path[0]) && Road(trip, 1, path[1]);
	}
	static void SelectManifest(World& w)
	{
		w.legacy = true;
		for (const char* stop : { "Novac", "188" }) {
			for (const char* key : { "sParking", "sActivity" }) {
				char value[260] = {};
				w.legacy = GetPrivateProfileStringA(stop, key, "", value, sizeof value, kLegacyManifest) != 0 && w.legacy;
			}
		}
		w.manifest = w.legacy ? kLegacyManifest : kGeneratedManifest;
	}
	static void LoadLegacy(World& w)
	{
		s_directory[0] = 0;
		SelectManifest(w);
		Trip trip;
		trip.quest = Form("Trip", "sQuest", w.manifest);
		trip.world = Form("Trip", "sWorld", w.manifest);
		trip.revision = GetPrivateProfileIntA("Trip", "iRevision", 0, w.manifest);
		bool approved = GetPrivateProfileIntA("Trip", "bApproved", 0, w.manifest) == 1;
		const char* names[] = { "Novac", "188" };
		bool valid = trip.quest && trip.world && trip.revision;
		TESForm* quest = LookupForm(trip.quest);
		TESForm* world = LookupForm(trip.world);
		valid = valid && quest && quest->typeID == kFormType_TESQuest && world && world->typeID == kFormType_TESWorldSpace;
		if (!valid) {
			Log("journey: manifest quest %08X world %08X revision %u", trip.quest, trip.world, trip.revision);
			Reject("The journey manifest has an invalid quest, world or revision.");
		}
		for (unsigned i = 0; i < 2; ++i) {
			auto& stop = trip.stops[i];
			stop.parking = Form(names[i], "sParking", w.manifest);
			stop.activity = Form(names[i], "sActivity", w.manifest);
			stop.seconds = float(GetPrivateProfileIntA(names[i], "iStopSeconds", 90, w.manifest));
			valid = valid && Marker(stop.parking, trip.world, true) && Marker(stop.activity, trip.world, true);
			if (valid) {
				TESObjectREFR* parking = Reference(stop.parking);
				TESObjectREFR* activity = Reference(stop.activity);
				stop.parkingAt[0] = parking->position.x; stop.parkingAt[1] = parking->position.y; stop.parkingAt[2] = parking->position.z;
				stop.activityAt[0] = activity->position.x; stop.activityAt[1] = activity->position.y; stop.activityAt[2] = activity->position.z;
			}
			if (valid && (stop.seconds < 15 || stop.seconds > 3600)) valid = Reject("The journey stop duration is invalid.");
		}
		trip.name = "Novac to the 188";
		trip.valid = valid;
		trip.approved = approved;
		trip.line = unsigned(w.catalogues.size());
		Catalogue catalogue;
		catalogue.quest = trip.quest;
		catalogue.world = trip.world;
		catalogue.revision = trip.revision;
		catalogue.approved = approved;
		catalogue.valid = valid;
		catalogue.count = 1;
		catalogue.first = unsigned(w.trips.size());
		w.trips.push_back(trip);
		w.catalogues.push_back(catalogue);
		w.directories.emplace_back();
		Log("journey: Novac-188 %s, approval %u, enabled %u, %s", valid ? "loaded" : "awaiting road data and stops",
			approved, s_enabled, w.legacy ? "local survey" : "generated roads");
	}
	//a catalogue names the quest that rides it, the bicycle journey when it names none
	static bool LoadCatalogue(World& w, unsigned world, const char* directory, unsigned questID)
	{
		sprintf_s(s_directory, "%s%s\\catalogue.ini", kJourneys, directory);
		Catalogue line;
		line.first = unsigned(w.trips.size());
		line.world = Form("Catalogue", "sWorld", s_directory);
		line.quest = questID ? questID : Racing::ResolveForm(kPlugin, kQuest);
		line.revision = GetPrivateProfileIntA("Catalogue", "iRevision", 0, s_directory);
		line.approved = GetPrivateProfileIntA("Catalogue", "bApproved", 0, s_directory) == 1;
		char pace[32] = {};
		GetPrivateProfileStringA("Catalogue", "fCruise", "4", pace, sizeof pace, s_directory);
		float cruise = strtof(pace, nullptr);
		line.cruise = std::isfinite(cruise) ? std::clamp(cruise, 1.0f, 20.0f) : 4.0f;
		unsigned count = GetPrivateProfileIntA("Catalogue", "iTrips", 0, s_directory);
		TESForm* quest = LookupForm(line.quest);
		TESForm* worldForm = LookupForm(line.world);
		if (line.world != world || !line.revision || !count || count > kMaxTrips || w.trips.size() + count > kMaxTrips
			|| !quest || quest->typeID != kFormType_TESQuest || !worldForm || worldForm->typeID != kFormType_TESWorldSpace) {
			Log("journey: catalogue %s world %08X revision %u trips %u", s_directory, line.world, line.revision, count);
			return Reject("The journey catalogue has an invalid world, revision or trip count.");
		}
		unsigned markers[2][2];
		for (unsigned i = 0; i < 2; ++i)
			for (unsigned j = 0; j < 2; ++j) {
				markers[i][j] = Racing::ResolveForm(kPlugin, kMarkers[i][j]);
				if (!Marker(markers[i][j], world, false)) return false;
			}
		unsigned loaded = 0;
		for (unsigned index = 0; index < count; ++index) {
			char section[16];
			sprintf_s(section, "Trip%u", index);
			Trip trip;
			trip.index = index;
			trip.quest = line.quest;
			trip.world = world;
			trip.revision = line.revision;
			trip.approved = line.approved;
			trip.line = unsigned(w.catalogues.size());
			trip.cruise = line.cruise;
			char name[120] = {};
			GetPrivateProfileStringA(section, "sName", "", name, sizeof name, s_directory);
			trip.name = name;
			char faction[40] = {};
			GetPrivateProfileStringA(section, "sFaction", "", faction, sizeof faction, s_directory);
			trip.faction = faction;
			trip.bounded = Point(section, "fBoundsLow", s_directory, trip.low) && Point(section, "fBoundsHigh", s_directory, trip.high);
			char width[24] = {};
			GetPrivateProfileStringA(section, "fRideHalfWidth", "35", width, sizeof width, s_directory);
			trip.rideHalfWidth = strtof(width, nullptr);
			trip.mounts = GetPrivateProfileIntA(section, "bMounts", 0, s_directory) != 0;
			trip.stops[0].anchor = Form(section, "sStart", s_directory);
			trip.stops[1].anchor = Form(section, "sEnd", s_directory);
			float seconds = float(GetPrivateProfileIntA(section, "iStopSeconds", 90, s_directory));
			//a stop a rider only breaks at keeps him a shorter while than one he came for
			float stays[2] = {float(GetPrivateProfileIntA(section, "iStopSecondsStart", int(seconds), s_directory)),
				float(GetPrivateProfileIntA(section, "iStopSecondsEnd", int(seconds), s_directory))};
			bool valid = name[0] != 0 && seconds >= 15 && seconds <= 3600 && stays[0] >= 15 && stays[0] <= 3600 && stays[1] >= 15 && stays[1] <= 3600
				&& Point(section, "fParkingStart", s_directory, trip.stops[0].parkingAt)
				&& Point(section, "fParkingEnd", s_directory, trip.stops[1].parkingAt)
				&& Point(section, "fActivityStart", s_directory, trip.stops[0].activityAt)
				&& Point(section, "fActivityEnd", s_directory, trip.stops[1].activityAt);
			for (unsigned i = 0; i < 2 && valid; ++i) {
				trip.stops[i].parking = markers[i][0];
				trip.stops[i].activity = markers[i][1];
				trip.stops[i].seconds = stays[i];
				TESObjectREFR* anchor = Reference(trip.stops[i].anchor);
				TESWorldSpace* parent = anchor ? anchor->GetParentWorld() : nullptr;
				valid = parent && parent->refID == world;
			}
			if (!valid) Log("journey: catalogue trip %u (%s) is invalid and is skipped", index, name);
			trip.valid = valid;
			loaded += valid;
			w.trips.push_back(trip);
		}
		line.count = unsigned(w.trips.size()) - line.first;
		line.valid = loaded > 0;
		if (!line.valid) {
			w.trips.resize(line.first);
			return Reject("The journey catalogue has no usable trip.");
		}
		w.catalogues.push_back(line);
		w.directories.emplace_back(s_directory);
		Log("journey: catalogue %s quest %08X pace %.1f, %u of %u trips usable, approval %u, revision %u", s_directory, line.quest,
			line.cruise, loaded, count, line.approved, line.revision);
		return true;
	}
	static const Catalogue& Find(unsigned quest)
	{
		if (!s_active) return s_noCatalogue;
		for (Catalogue& catalogue : s_active->catalogues) {
			catalogue.enabled = s_enabled;
			if (!quest || catalogue.quest == quest) return catalogue;
		}
		return s_noCatalogue;
	}
	static World& Built(unsigned world)
	{
		for (World& existing : s_worlds)
			if (existing.id == world) return existing;
		s_worlds.emplace_back();
		World& built = s_worlds.back();
		built.id = world;
		World* previous = s_active;
		s_active = &built;
		for (unsigned i = 0; i < 64 && world; ++i) {
			char section[16], directory[120] = {};
			sprintf_s(section, "Catalogue%u", i);
			if (Form(section, "sWorld", kIndex) != world) continue;
			GetPrivateProfileStringA(section, "sDirectory", "", directory, sizeof directory, kIndex);
			if (!directory[0] || strpbrk(directory, "\\/:.")) continue;
			unsigned questID = Form(section, "sQuest", kIndex);
			bool taken = false;
			for (const Catalogue& catalogue : built.catalogues) taken |= catalogue.quest == (questID ? questID : Racing::ResolveForm(kPlugin, kQuest));
			if (taken) {
				Log("journey: catalogue %s repeats a quest and is skipped", directory);
				continue;
			}
			LoadCatalogue(built, world, directory, questID);
		}
		if (built.catalogues.empty()) LoadLegacy(built);
		s_active = previous;
		return built;
	}
	const Catalogue& Load(unsigned world, unsigned quest)
	{
		if (!s_settingsLoaded) ReloadSettings();
		if (s_loaded && (!world || s_requested == world)) return Find(quest);
		s_active = &Built(world);
		s_loaded = true;
		s_requested = world;
		s_selected = 0;
		return Find(quest);
	}
	void Prebuild()
	{
		if (!s_settingsLoaded) ReloadSettings();
		const auto started = std::chrono::steady_clock::now();
		unsigned worlds = 0, roads = 0;
		for (unsigned i = 0; i < 64; ++i) {
			char section[16];
			sprintf_s(section, "Catalogue%u", i);
			unsigned world = Form(section, "sWorld", kIndex);
			if (!world) continue;
			bool seen = false;
			for (const World& existing : s_worlds)
				if (existing.id == world) {
					seen = true;
					break;
				}
			if (seen) continue;
			World& built = Built(world);
			World* previous = s_active;
			s_active = &built;
			++worlds;
			for (Trip& trip : built.trips) {
				if (!trip.valid) continue;
				if (LoadRoads(built, trip)) ++roads;
				else trip.valid = false;
			}
			s_active = previous;
		}
		const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
		Log("journey: catalogue and %u trip roads read in %.1f ms (%u worlds)", roads, elapsed, worlds);
	}
	const Trip& At(unsigned index)
	{
		if (!s_loaded) Load(0);
		return s_active && index < s_active->trips.size() ? s_active->trips[index] : s_none;
	}
	unsigned Count()
	{
		if (!s_loaded) Load(0);
		return s_active ? unsigned(s_active->trips.size()) : 0;
	}

	bool Select(unsigned index)
	{
		if (!s_loaded) Load(0);
		if (!s_active || index >= s_active->trips.size() || !s_active->trips[index].valid) return false;
		s_selected = index;
		return LoadRoads(*s_active, s_active->trips[index]);
	}
	const Trip& Roads(unsigned index)
	{
		if (!s_loaded) Load(0);
		if (!s_active || index >= s_active->trips.size()) return s_none;
		Trip& trip = s_active->trips[index];
		if (trip.valid && !(trip.roads[0].ready && trip.roads[1].ready) && !LoadRoads(*s_active, trip)) trip.valid = false;
		trip.enabled = s_enabled;
		return trip;
	}
	unsigned Edges(unsigned anchor, unsigned* out, unsigned max, unsigned quest)
	{
		if (!s_loaded) Load(0);
		unsigned count = 0;
		if (!s_active) return 0;
		for (unsigned i = 0; anchor && i < s_active->trips.size() && count < max; ++i) {
			const Trip& trip = s_active->trips[i];
			if (trip.valid && (!quest || trip.quest == quest) && (trip.stops[0].anchor == anchor || trip.stops[1].anchor == anchor)) out[count++] = i;
		}
		return count;
	}
	const Settings& Population() { if (!s_settingsLoaded) ReloadSettings(); return s_population; }
	const Trip& Get()
	{
		if (!s_loaded) Load(0);
		if (!s_active || s_selected >= s_active->trips.size()) return s_none;
		Trip& trip = s_active->trips[s_selected];
		if (trip.valid && !(trip.roads[0].ready && trip.roads[1].ready) && !LoadRoads(*s_active, trip)) trip.valid = false;
		trip.enabled = s_enabled;
		return trip;
	}
	const char* Failure() { return Get().valid ? nullptr : (s_active ? s_active->failure : s_failure); }
	bool ForQuest(unsigned quest) { return quest && Load(0, quest).quest == quest; }
	bool Enabled() { if (!s_settingsLoaded) ReloadSettings(); return s_enabled; }
	void ReloadSettings()
	{
		s_settingsLoaded = true;
		s_enabled = UserSettings::ReadInt(UserSettings::kJourneys) != 0;
		for (World& world : s_worlds)
			for (Catalogue& catalogue : world.catalogues) catalogue.enabled = s_enabled;
		char path[MAX_PATH] = {};
		UserSettings::ConfigPath(UserSettings::kTrafficFile, path);
		Settings p;
		p.journeys = std::clamp(GetPrivateProfileIntA("Journeys", "iJourneys", JourneyLedger::kMaxEntries, path), 1u, JourneyLedger::kMaxEntries);
		p.loaded = std::clamp(GetPrivateProfileIntA("Journeys", "iLoadedJourneys", 4, path), 1u, p.journeys);
		p.legsMin = std::clamp(GetPrivateProfileIntA("Journeys", "iLegsMin", 2, path), 1u, 16u);
		p.legsMax = std::clamp(GetPrivateProfileIntA("Journeys", "iLegsMax", 4, path), p.legsMin, 16u);
		p.detours = GetPrivateProfileIntA("Journeys", "bDetours", 1, path) != 0;
		s_population = p;
	}
	bool SetEnabled(bool enabled)
	{
		s_settingsLoaded = true;
		s_enabled = enabled;
		for (World& world : s_worlds)
			for (Catalogue& catalogue : world.catalogues) catalogue.enabled = enabled;
		UserSettings::Set(UserSettings::kJourneys, enabled ? "1" : "0");
		bool saved = UserSettings::Flush();
		Log("journey: setting %s, %s", enabled ? "on" : "off", saved ? "saved" : "write failed");
		return saved;
	}
	void Reset()
	{
		s_worlds.clear();
		s_active = nullptr;
		s_selected = s_requested = 0;
		s_loaded = false;
		s_directory[0] = 0;
		s_failure = "Journey road data is unavailable.";
	}
}

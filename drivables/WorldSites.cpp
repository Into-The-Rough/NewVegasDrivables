#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/PluginAPI.h"
#include "WorldSites.h"
#include "AiVehiclePolicy.h"
#include "Config.h"
#include "SpawnRetirement.h"
#include "VehicleProfiles.h"
#include "FormSpec.h"
#include "HorseOwnershipPolicy.h"
#include "OneBody.h"
#include "ParkedDiscovery.h"
#include "ReferenceMoveApi.h"
#include "RideShares.h"
#include "SceneApi.h"
#include "SpawnSafety.h"
#include "Traffic.h"
#include "VehicleDelivery.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace Drivables::WorldSites {
	constexpr float kPollSeconds = 1.0f;
	constexpr float kCellUnits = 4096.0f;
	constexpr UInt32 kRecordVersion = 1;
	constexpr UInt32 kMaxSites = 256;

	struct Site {
		std::string name;
		std::string worldSpec, vehicleSpec;
		NiVector3 at;
		float heading = 0;
		UInt32 key = 0;
		UInt32 world = 0;
		UInt32 vehicle = 0;
		UInt32 created = 0;
	};

	static std::vector<Site> s_sites;
	static bool s_read = false, s_resolved = false;
	static float s_poll = 0;
	static bool s_loading = false;
	static std::vector<UInt32> s_before;
	static HorseOwnershipPolicy::LoadState s_load;

	//fnv-1a of the site name, its identity in the co-save
	static UInt32 Key(const std::string& name)
	{
		UInt32 hash = 2166136261u;
		for (char c : name) hash = (hash ^ (UInt8)c) * 16777619u;
		return hash;
	}

	static void Read()
	{
		if (s_read) return;
		s_read = true;
		char exe[MAX_PATH], path[MAX_PATH];
		GetModuleFileNameA(nullptr, exe, MAX_PATH);
		char* slash = strrchr(exe, '\\');
		if (slash) *slash = '\0';
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", exe);
		static char section[16384];
		DWORD length = GetPrivateProfileSectionA("WorldSites", section, sizeof section, path);
		for (const char* line = section; length && *line && s_sites.size() < kMaxSites; line += strlen(line) + 1) {
			std::string text = line;
			size_t equals = text.find('=');
			if (text.empty() || text[0] == ';' || equals == std::string::npos) continue;
			std::vector<std::string> fields;
			FormSpec::Split(text.substr(equals + 1).c_str(), fields);
			Site site;
			site.name = RideShares::Trim(text.substr(0, equals));
			if (site.name.empty() || fields.size() != 6) {
				Log("world sites: row '%s' skipped, it needs worldspace,vehicle,x,y,z,heading", site.name.c_str());
				continue;
			}
			site.worldSpec = fields[0];
			site.vehicleSpec = fields[1];
			site.at.x = (float)atof(fields[2].c_str());
			site.at.y = (float)atof(fields[3].c_str());
			site.at.z = (float)atof(fields[4].c_str());
			site.heading = (float)atof(fields[5].c_str());
			site.key = Key(site.name);
			s_sites.push_back(site);
		}
		Log("world sites: %u sites", (UInt32)s_sites.size());
	}

	//editor ids resolve lazily, the runtime map is only complete once data has loaded
	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		for (Site& site : s_sites) {
			TESForm* world = FormSpec::Resolve(site.worldSpec);
			TESForm* vehicle = FormSpec::Resolve(site.vehicleSpec);
			site.world = world && world->typeID == kFormType_TESWorldSpace ? world->refID : 0;
			site.vehicle = vehicle && ProfileForForm(vehicle->refID) ? vehicle->refID : 0;
			if (site.world && !site.vehicle) Log("world sites: %s vehicle '%s' is not a registered vehicle", site.name.c_str(), site.vehicleSpec.c_str());
		}
	}

	static bool CellLoaded(UInt32 world, const NiVector3& at)
	{
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (!grid || !grid->gridCells) return false;
		int x = (int)floorf(at.x / kCellUnits), y = (int)floorf(at.y / kCellUnits);
		UInt32 cells = grid->gridSize * grid->gridSize;
		for (UInt32 i = 0; i < cells; i++) {
			TESObjectCELL* cell = grid->gridCells[i];
			if (cell && !cell->IsInterior() && cell->exteriorCoords && cell->worldSpace && cell->worldSpace->refID == world
				&& cell->exteriorCoords->x == x && cell->exteriorCoords->y == y)
				return true;
		}
		return false;
	}

	//the traffic placement sequence for a parked vehicle, fitted to clear ground round the site's spot
	static UInt32 Create(PlayerCharacter* pc, Site& site)
	{
		TESForm* base = LookupForm(site.vehicle);
		Config* profile = base ? ProfileForForm(base->refID) : nullptr;
		if (!profile) return 0;
		NiVector3 at = site.at;
		float pitch = 0, roll = 0, plane = at.z;
		if (!VehicleDelivery::ClearGround(pc, base, *profile, at, site.heading, kFitSearch, 0, &pitch, &roll, &plane)) {
			Log("world sites: %s has no clear footprint within %.0f of %.0f %.0f", site.name.c_str(), kFitSearch, site.at.x, site.at.y);
			return 0;
		}
		if (SpawnSafety::PointInView(at)) return 0;
		auto* veh = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, pc, base, 1, 0, 0, 0.0f);
		if (!veh) return 0;
		Traffic::ForgetRecycledID(veh->refID);
		MoveToRef(veh, pc, at.x - pc->position.x, at.y - pc->position.y, at.z - pc->position.z);
		bool hull = OneBody::EnsureHull(veh);
		AiVehiclePolicy::VehicleKind kind = AiVehiclePolicy::Classify(IsRegisteredVehicleActor(veh) || IsLivingMountActor(veh), hull);
		if (kind == AiVehiclePolicy::kInvalid) {
			Log("world sites: %s created %08X, not a vehicle", site.name.c_str(), veh->refID);
			SafeDeleteSpawnedRef(veh);
			return 0;
		}
		SetAngleZ(veh, 0, 0, AiVehiclePolicy::ReferenceYaw(site.heading, kind));
		if (hull) {
			at.z = VehicleDelivery::RestZ(base, *profile, plane, veh);
			OneBody::Relocate(veh, at, site.heading, pitch, roll);
		}
		NoteSeenVehicle(veh->refID);
		Log("world sites: %s holds %08X at %.0f %.0f %.0f, %.0f from its spot", site.name.c_str(), veh->refID, at.x, at.y, at.z,
			std::sqrt((at.x - site.at.x) * (at.x - site.at.x) + (at.y - site.at.y) * (at.y - site.at.y)));
		return veh->refID;
	}

	void Update(const Config& global, float dt)
	{
		s_poll -= dt;
		if (s_poll > 0) return;
		s_poll = kPollSeconds;
		if (!global.worldSites || s_loading) return;
		Read();
		if (s_sites.empty()) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || pc->parentCell->IsInterior() || !pc->parentCell->worldSpace) return;
		Resolve();
		UInt32 world = pc->parentCell->worldSpace->refID;
		for (Site& site : s_sites) {
			if (site.created || site.world != world || !site.vehicle) continue;
			float dx = site.at.x - pc->position.x, dy = site.at.y - pc->position.y;
			if (dx * dx + dy * dy > kCreateReach * kCreateReach || !CellLoaded(world, site.at)) continue;
			site.created = Create(pc, site);
			//one creation a poll keeps the frame cost of fitting and placing small
			if (site.created) break;
		}
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord(kRecordType, kRecordVersion)) return;
		UInt32 count = 0;
		for (const Site& site : s_sites) count += site.created ? 1 : 0;
		ser->WriteRecordData(&count, sizeof count);
		for (const Site& site : s_sites) {
			if (!site.created) continue;
			ser->WriteRecordData(&site.key, sizeof site.key);
			ser->WriteRecordData(&site.created, sizeof site.created);
		}
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!s_load.ClaimRecord() || version != kRecordVersion) {
			Log("world sites: rejected save record version %u length %u", version, length);
			return;
		}
		Read();
		for (Site& site : s_sites) site.created = 0;
		UInt32 count = 0;
		if (ser->ReadRecordData(&count, sizeof count) != sizeof count || count > kMaxSites) return;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 key = 0, saved = 0, id = 0;
			if (ser->ReadRecordData(&key, sizeof key) != sizeof key || ser->ReadRecordData(&saved, sizeof saved) != sizeof saved) return;
			//a site whose vehicle is gone stays filled, the save already had it
			if (!ser->ResolveRefID(saved, &id) || !id) id = saved;
			for (Site& site : s_sites)
				if (site.key == key) site.created = id;
		}
	}

	void PrepareLoad()
	{
		s_load.CallbackStarted();
		for (Site& site : s_sites) site.created = 0;
	}

	void OnWorldReset(bool loadingSave)
	{
		s_poll = 0;
		s_loading = loadingSave;
		if (loadingSave) {
			s_before.clear();
			for (const Site& site : s_sites) s_before.push_back(site.created);
			s_load.BeginAttempt();
		} else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		s_loading = false;
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore)
			for (size_t i = 0; i < s_sites.size() && i < s_before.size(); i++) s_sites[i].created = s_before[i];
		else if (action == HorseOwnershipPolicy::kLoadFinishClear)
			for (Site& site : s_sites) site.created = 0;
	}

	void ClearPersistent(bool loadingSave)
	{
		for (Site& site : s_sites) site.created = 0;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before.clear();
		s_load.Reset();
	}
}

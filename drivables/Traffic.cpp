#include "nvse/GameAPI.h"
#include "drivables/RiderOutfit.h"
#include "VehicleProfiles.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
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
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include "drivables/CoreState.h"
#include "drivables/OneBody.h"
#include "drivables/VehiclePersistence.h"
#include "drivables/AiVehiclePolicy.h"
#include "drivables/RideApi.h"
#include "drivables/Traffic.h"
#include "drivables/UserSettings.h"
#include "drivables/PlacementCensus.h"
#include "drivables/CensusKinds.h"
#include "drivables/WorldProfiles.h"
#include "drivables/HuntSquads.h"
#include "drivables/InsaneMode.h"
#include "drivables/CensusRiders.h"
#include "drivables/SpawnRings.h"
#include "drivables/SpawnRoads.h"
#include "drivables/CapturedFuel.h"
#include "drivables/RiderOrders.h"
#include "RiderJourneys.h"
#include "JourneyContent.h"
#include "drivables/MountedTravellers.h"
#include "drivables/SpawnSafety.h"
#include "drivables/PatrolRoads.h"
#include "drivables/PatrolHalts.h"
#include "drivables/VehicleAccess.h"
#include "drivables/NativeOwnership.h"
#include "drivables/VehicleDelivery.h"
#include "drivables/RideRequests.h"
#include "drivables/TrafficGates.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/OrphanHorses.h"
#include "drivables/RiderWalks.h"
#include "drivables/RiderStepsAside.h"
#include "drivables/TrafficNotices.h"
#include "drivables/RideShares.h"
#include "drivables/TrafficOwnership.h"
#include "drivables/TowedRigs.h"
#include "drivables/RideCrews.h"
#include "drivables/Trailer.h"
#include "drivables/TrafficEvents.h"
#include "drivables/RiderBrain.h"
#include "drivables/HorseGaitPolicy.h"
#include "drivables/RideBoarding.h"
#include "drivables/RideReadiness.h"
#include "drivables/HorseOwnership.h"
#include "drivables/Rotorcraft.h"
#include "drivables/Encounters.h"
#include "drivables/SpawnTiming.h"

namespace Drivables
{
	namespace Traffic
	{
		constexpr float kPi = 3.14159265f;
		constexpr float kGroundWindow = 900.0f;
		//a hunter whose ride ended takes the fight on foot only with its target this close
		constexpr float kEngageOnFoot = 1500.0f;
		constexpr float kRestClearance = 12.0f;
		constexpr float kGroundNormalMin = 0.75f;
		constexpr float kClearSearch = 600.0f; //how far a footprint may move from the spawn point to sit flat and clear
		constexpr float kClearAvoid = 500.0f; //no footprint this close to the player

		struct TrafficCar
		{
			UInt32 vehID; UInt32 driverID; bool stopRequested; bool attacked; UInt32 questID;
			bool persistent;
			UInt32 leaderVehID;
			bool retiring = false;
			bool atEdge = false;
			bool fought = false;
			bool gaveUp = false;
			bool rode = false;
			UInt32 huntTargetID = 0;
			float leash = 0;
			float bailHull = 0;
			bool bailed = false;
			bool engaged = false;
			bool borrowed = false;
			NiVector3 home = {};
			float homeHeading = 0;
			RideDestinations::Destination destination;
			UnderFire::Response response = UnderFire::kUnrolled;
			bool responseChecked = false;
			PopulationRules::Budget budget = PopulationRules::kBudgetOrdinary;
			bool anchored = false;
			NiVector3 anchor = {}; //where the vehicle last moved past kMoveRadius from
			float still = 0; //seconds since it did
			UInt32 trailerID = 0; //the trailer placed behind it
			bool trailerLost = false; //its horse went back to its own pace
		};

		static bool s_enabled = true;
		static bool s_directed = false;
		static bool s_inert = false;
		static bool s_resolved = false;
		static UInt32 s_density = PopulationRules::kNormal;
		static UInt32 s_horseGait = 2;
		static UInt32 s_horseTowGait = 1;
		constexpr UInt32 kWreckSlots = 3;
		static float s_spawnMin = 20.0f;
		static float s_spawnMax = 60.0f;
		static SpawnRings::Tunables s_spawnRings;
		static float s_despawnDistance = 10000.0f;
		static float s_encounterReach = 5000.0f;
		static float s_groupStill = 120.0f;
		static PopulationRules::ConvoySizes s_convoySizes;
		//a vehicle that strays less than this from its anchor is standing still
		constexpr float kMoveRadius = 256.0f;
		static float s_timer = 0;
		static std::vector<std::string> s_vehicleSpecs;
		static std::vector<std::string> s_driverSpecs;
		static std::vector<std::string> s_worldSpecs;
		static std::vector<UInt32> s_worldForms;
		static bool s_worldsResolved = false;
		static const char* s_lastRefusal = nullptr;
		static EncounterRefusals::Kind s_lastRefusalKind = EncounterRefusals::kNone;
		static bool s_placementRefused = false;
		static bool s_residentsRefused = false;
		static std::vector<UInt32> s_trafficVehicleForms;
		static std::vector<UInt32> s_trafficDriverForms;
		static std::vector<TrafficCar> s_cars;

		static float Frand(float lo, float hi)
		{
			return lo + (hi - lo) * (float)rand() / (float)RAND_MAX;
		}

		static void SplitSpecs(const char* raw, std::vector<std::string>& out)
		{
			const char* p = raw;
			while (*p) {
				while (*p == ',' || *p == ' ' || *p == '\t') p++;
				const char* start = p;
				while (*p && *p != ',') p++;
				const char* end = p;
				while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
				if (end > start) out.emplace_back(start, end);
			}
		}

		static float IniFloat(const char* path, const char* key, float def)
		{
			char buf[64], defBuf[64];
			snprintf(defBuf, sizeof defBuf, "%g", def);
			GetPrivateProfileStringA("Traffic", key, defBuf, buf, sizeof buf, path);
			return (float)atof(buf);
		}

		static void SettingsPath(char (&path)[MAX_PATH])
		{
			if (!UserSettings::ConfigPath(UserSettings::kTrafficFile, path)) path[0] = 0;
		}

		bool SetDensity(UInt32 density)
		{
			s_density = density > PopulationRules::kBusy ? PopulationRules::kBusy : density;
			char value[8];
			snprintf(value, sizeof value, "%u", s_density);
			UserSettings::Set(UserSettings::kTrafficDensity, value);
			bool saved = UserSettings::Flush();
			Log("traffic: density %u%s", s_density, saved ? "" : ", not saved");
			return saved;
		}

		bool SetEnabled(bool enabled)
		{
			s_enabled = enabled;
			UserSettings::Set(UserSettings::kTrafficEnabled, enabled ? "1" : "0");
			bool saved = UserSettings::Flush();
			Log("traffic: %s%s", enabled ? "enabled" : "disabled, riders already out are still retired", saved ? "" : ", not saved");
			return saved;
		}

		UInt32 Rides() { return RideShares::CurrentRides(); }

		bool SetRides(UInt32 rides)
		{
			RideShares::SetRides(rides);
			char value[8];
			snprintf(value, sizeof value, "%u", RideShares::CurrentRides());
			UserSettings::Set(UserSettings::kTrafficRides, value);
			bool saved = UserSettings::Flush();
			Log("traffic: rides %u%s", RideShares::CurrentRides(), saved ? "" : ", not saved");
			return saved;
		}

		static void ReadSettings()
		{
			char path[MAX_PATH];
			SettingsPath(path);
			s_enabled = UserSettings::ReadInt(UserSettings::kTrafficEnabled) != 0;
			RideShares::SetRides((UInt32)UserSettings::ReadInt(UserSettings::kTrafficRides));
			UInt32 density = (UInt32)UserSettings::ReadInt(UserSettings::kTrafficDensity);
			s_density = density > PopulationRules::kBusy ? PopulationRules::kBusy : density;
			s_spawnMin = IniFloat(path, "fSpawnMin", 20.0f);
			s_spawnMax = IniFloat(path, "fSpawnMax", 60.0f);
			if (s_spawnMin < 5.0f) s_spawnMin = 5.0f;
			if (s_spawnMax < s_spawnMin) s_spawnMax = s_spawnMin;
			SpawnRings::Tunables rings;
			rings.slow = IniFloat(path, "fSpawnDistance", rings.slow);
			rings.fast = IniFloat(path, "fSpawnDistanceFast", rings.fast);
			rings.slowSpeed = IniFloat(path, "fSpawnSlowSpeed", rings.slowSpeed);
			rings.fastSpeed = IniFloat(path, "fSpawnFastSpeed", rings.fastSpeed);
			s_spawnRings = SpawnRings::Clamped(rings);
			s_despawnDistance = IniFloat(path, "fDespawnDistance", 10000.0f);
			if (s_despawnDistance < s_spawnRings.fast + 500.0f)
				s_despawnDistance = s_spawnRings.fast + 500.0f;
			s_encounterReach = IniFloat(path, "fEncounterSpawnReach", 5000.0f);
			if (s_encounterReach < s_spawnRings.fast) s_encounterReach = s_spawnRings.fast;
			CapturedFuel::ReadSettings(path);
			s_groupStill = IniFloat(path, "fGroupStillSeconds", 120.0f);
			if (s_groupStill < 30.0f) s_groupStill = 30.0f;
			char sizes[64];
			GetPrivateProfileStringA("Traffic", "sConvoyRiders", "50,30,20", sizes, sizeof(sizes), path);
			s_convoySizes = PopulationRules::ConvoySizes();
			if (!PopulationRules::ParseConvoySizes(sizes, s_convoySizes)) Log("traffic: sConvoyRiders '%s' unreadable, 50,30,20 kept", sizes);
			SpawnSafety::Configure(IniFloat(path, "fCombatClearance", 1500.0f));
			TrafficNotices::Configure(GetPrivateProfileIntA("Traffic", "bDebugSpawners", 0, path) != 0);
			PlacementCensus::Configure(GetPrivateProfileIntA("Traffic", "bDebugCensus", 0, path) != 0);
			int horseGait = (int)GetPrivateProfileIntA("Traffic", "iHorseGait", 2, path);
			s_horseGait = horseGait < 1 ? 1 : horseGait > 3 ? 3 : (UInt32)horseGait;
			int horseTowGait = (int)GetPrivateProfileIntA("Traffic", "iHorseTowGait", 1, path);
			s_horseTowGait = horseTowGait < 1 ? 1 : horseTowGait > 3 ? 3
																	 : (UInt32)horseTowGait;
			TrafficLeftovers::Configure(IniFloat(path, "fLeftoverDays", 3.0f));
			TrafficOwnership::Configure(IniFloat(path, "fRiderClaimGraceSeconds", 10.0f));
			RideShares::ReadSettings(path);
			WorldProfiles::ReadSettings(path);
			CensusKinds::ReadSettings(path);
			HuntSquads::ReadSettings(path);
			PlacementCensus::OnWorldReset();
			CensusRiders::ReadSettings(path);
			RiderOrders::ReadSettings(path);
			s_vehicleSpecs.clear();
			s_driverSpecs.clear();
			s_worldSpecs.clear();
			s_trafficVehicleForms.clear();
			s_trafficDriverForms.clear();
			s_worldForms.clear();
			s_resolved = false;
			s_inert = false;
			s_worldsResolved = false;
			char list[1024];
			GetPrivateProfileStringA("Traffic", "sVehicles", "", list, sizeof list, path);
			SplitSpecs(list, s_vehicleSpecs);
			GetPrivateProfileStringA("Traffic", "sDrivers", "", list, sizeof list, path);
			SplitSpecs(list, s_driverSpecs);
			GetPrivateProfileStringA("Traffic", "sWorldspaces", "WastelandNV,Wasteland", list, sizeof list, path);
			SplitSpecs(list, s_worldSpecs);
			s_timer = Frand(s_spawnMin, s_spawnMax);
			if (!s_enabled) {
				Log("traffic: disabled, riders already out are still retired");
				return;
			}
			Log("traffic: enabled, density %u, spawn %.0f-%.0fs at %.0f to %.0f, despawn %.0f, %u vehicles %u drivers",
				s_density, s_spawnMin, s_spawnMax, s_spawnRings.slow, s_spawnRings.fast, s_despawnDistance,
				(UInt32)s_vehicleSpecs.size(), (UInt32)s_driverSpecs.size());
		}

		void Init()
		{
			srand(GetTickCount());
			ReadSettings();
		}

		void ReloadSettings()
		{
			ReadSettings();
			JourneyContent::ReloadSettings();
		}

		bool Enabled()
		{
			return s_enabled;
		}

		//a ride waiting for its body holds an ai bank as surely as one that started
		static bool HoldsBank(const TrafficCar& car)
		{
			return RideStateForVehicle(car.vehID) != kState_None || RideRequests::Contains(car.vehID);
		}

		//parked pairs widen the clutter ceiling by this many slots
		constexpr UInt32 kParkedSlots = 2;

		struct Census { UInt32 riding = 0, parked = 0, total = 0; };

		static TESObjectREFR* ResolveRef(UInt32 refID);

		//in a cell the engine holds attached around the player, a pending ride counts wherever it waits
		//past the loaded grid the world has no ground to drive on, a ride this near its edge has left the player's range
		constexpr float kCellSize = 4096.0f, kGridEdgeMargin = 800.0f;
		//radius a rider that gave up walks to round its ride's destination, the package caps it at 1000
		constexpr float kWalkArrival = 1000.0f;
		//the loaded grid holds an attached exterior cell under this point
		static bool AttachedAt(GridCellArray* grid, float x, float y)
		{
			SInt32 cx = (SInt32)std::floor(x / kCellSize), cy = (SInt32)std::floor(y / kCellSize);
			for (UInt32 i = 0; i < grid->gridSize * grid->gridSize; ++i) {
				TESObjectCELL* cell = grid->gridCells[i];
				if (cell && !cell->IsInterior() && cell->exteriorCoords && cell->exteriorCoords->x == cx
					&& cell->exteriorCoords->y == cy)
					return cell->IsAttached();
			}
			return false;
		}

		//within the margin of ground the engine has not attached, whatever the player's own cell says the grid should hold
		bool NearGridEdge(const NiVector3& at)
		{
			TES* tes = TES::GetSingleton();
			GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
			if (!grid || !grid->gridCells || !grid->gridSize || grid->gridSize > 15) return false;
			for (int dx = -1; dx <= 1; ++dx)
				for (int dy = -1; dy <= 1; ++dy)
					if (!AttachedAt(grid, at.x + dx * kGridEdgeMargin, at.y + dy * kGridEdgeMargin)) return true;
			return false;
		}

		bool HeldAtEdge(UInt32 vehID)
		{
			for (const TrafficCar& car : s_cars)
				if (car.vehID == vehID) return car.atEdge;
			return false;
		}

		static bool LoadedNear(UInt32 refID)
		{
			TESObjectREFR* ref = ResolveRef(refID);
			return ref && ref->parentCell && ref->parentCell->IsAttached();
		}

		//ordinary rides loaded near the player, the rides away from it and other budgets count elsewhere
		static Census Count()
		{
			Census census;
			census.riding = MountedTravellers::LoadedCount();
			census.total = census.riding;
			RiderJourneys::Census(census.riding, census.parked, census.total);
			for (auto& car : s_cars) {
				if (car.budget != PopulationRules::kBudgetOrdinary) continue;
				bool pending = RideRequests::Contains(car.vehID);
				if (!pending && !LoadedNear(car.vehID)) continue;
				census.total++;
				if (HoldsBank(car)) census.riding++;
				else if (RiderBrain::IsParked(car.driverID, car.vehID)) census.parked++;
			}
			return census;
		}

		UInt32 PlayerTier()
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			auto* base = pc && pc->baseForm ? static_cast<TESActorBase*>(pc->baseForm) : nullptr;
			//0x47DED0 = TESActorBaseData::GetLevel, thiscall, returns UInt16
			UInt32 level = base ? ThisCall<UInt16>(0x47DED0, &base->baseData) : 1;
			return PopulationRules::Tier(level);
		}

		PopulationRules::Budgets LevelBudgets()
		{
			return PopulationRules::ForTier(PlayerTier(), s_density);
		}

		UInt32 Density()
		{
			return s_density;
		}

		//rides holding a bank are live, parked pairs and rides still stopping only block spawning
		//past the wreck slots
		static bool HasRoom(const Census& census, UInt32 maxTraffic)
		{
			UInt32 held = census.parked < kParkedSlots ? census.parked : kParkedSlots;
			return census.riding < maxTraffic && census.total < maxTraffic + kWreckSlots + held;
		}

		static void ResolveSpecs(const std::vector<std::string>& specs,
			std::vector<UInt32>& out, bool wantVehicle)
		{
			for (const std::string& spec : specs) {
				//a full hex form id resolves without depending on runtime editor id
				//retention, else 0x483A00 = console editor-id lookup
				TESForm* form = nullptr;
				char* end = nullptr;
				UInt32 formID = strtoul(spec.c_str(), &end, 16);
				if (end && !*end && formID > 0xFF) form = LookupForm(formID);
				if (!form)
					form = ((TESForm*(__cdecl*)(const char*))0x483A00)(spec.c_str());
				if (!form) {
					Log("traffic: '%s' not found", spec.c_str());
					continue;
				}
				if (wantVehicle && !ProfileForForm(form->refID)) {
					Log("traffic: '%s' is not a registered vehicle", spec.c_str());
					continue;
				}
				if (!wantVehicle && form->typeID != kFormType_TESNPC
					&& form->typeID != kFormType_TESCreature) {
					Log("traffic: '%s' is not an npc base", spec.c_str());
					continue;
				}
				out.push_back(form->refID);
			}
		}

		void ResolveVehicles(const char* list, std::vector<UInt32>& out)
		{
			std::vector<std::string> specs;
			SplitSpecs(list ? list : "", specs);
			ResolveSpecs(specs, out, true);
		}

		void ResolveDrivers(const char* list, std::vector<UInt32>& out)
		{
			std::vector<std::string> specs;
			SplitSpecs(list ? list : "", specs);
			ResolveSpecs(specs, out, false);
		}

		//editor ids resolve lazily, the runtime map is only complete once data has loaded
		static bool ResolveForms()
		{
			if (s_resolved) return !s_inert;
			s_resolved = true;
			ResolveSpecs(s_vehicleSpecs, s_trafficVehicleForms, true);
			//an empty list means any registered vehicle
			if (s_vehicleSpecs.empty())
				for (UInt32 id : VehicleProfiles::BaseForms())
					if (ProfileForForm(id)) s_trafficVehicleForms.push_back(id);
			ResolveSpecs(s_driverSpecs, s_trafficDriverForms, false);
			if (s_trafficVehicleForms.empty()) {
				s_inert = true;
				Log("traffic: no usable vehicle bases, inert");
				return false;
			}
			if (s_trafficDriverForms.empty())
				Log("traffic: no driver bases, ghost rides");
			return true;
		}

		static void ResolveWorlds()
		{
			if (s_worldsResolved) return;
			s_worldsResolved = true;
			for (const std::string& spec : s_worldSpecs) {
				TESForm* form = nullptr;
				char* end = nullptr;
				UInt32 formID = strtoul(spec.c_str(), &end, 16);
				if (end && !*end && formID > 0xFF) form = LookupForm(formID);
				if (!form)
					form = ((TESForm*(__cdecl*)(const char*))0x483A00)(spec.c_str());
				if (!form || form->typeID != kFormType_TESWorldSpace) {
					Log("traffic: worldspace '%s' not found", spec.c_str());
					continue;
				}
				s_worldForms.push_back(form->refID);
			}
		}

		bool WorldAllowed()
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
			if (!world) return false;
			ResolveWorlds();
			//an empty list allows every worldspace
			if (s_worldSpecs.empty()) return true;
			for (UInt32 id : s_worldForms)
				if (id == world->refID) return true;
			return false;
		}

		static TESObjectREFR* ResolveRef(UInt32 refID)
		{
			TESForm* form = refID ? LookupForm(refID) : nullptr;
			if (!form) return nullptr;
			if (form->typeID != kFormType_TESObjectREFR
				&& form->typeID != kFormType_Character
				&& form->typeID != kFormType_Creature) return nullptr;
			return (TESObjectREFR*)form;
		}

		//one long vertical ray on the bare layer-37 filter, the only filter proven to
		//hit the heightfield in open desert (the short layer-8 probes starved the spawner)
		static bool GroundAt(float x, float y, float aroundZ, float* outZ,
			int* outMaterial = nullptr, bool* outRoad = nullptr, float halfWindow = kGroundWindow * 3.0f)
		{
			float frac = -1.0f;
			float top = aroundZ + halfWindow;
			float span = halfWindow * 2.0f;
			NiVector3 normal = {0, 0, 1.0f};
			TESObjectREFR* owner = nullptr;
			int material = -1;
			UInt32 landTexture = 0;
			bool hit = ProbeRay(x, y, top, x, y, top - span, OneBody::WalkerProbeFilter(), &frac,
				nullptr, &owner, &material, nullptr, &normal, true, nullptr, &landTexture);
			if (outMaterial) *outMaterial = material;
			if (!hit || frac < 0 || frac > 1.0f || normal.z < kGroundNormalMin)
				return false;
			*outZ = top - frac * span;
			if (outRoad) *outRoad = RoadLikeHit(material, landTexture, owner ? owner->baseForm : nullptr);
			return true;
		}

		static float RoadHeading(const NiVector3& at, float towardPlayer);

		//safe hits a spawn attempt fits the base's footprint on before it drops on the first one
		constexpr int kFootprintTries = 4;
		constexpr int kArcSamples = 12;
		constexpr int kMaxRings = 12;
		constexpr int kMaxSamples = 2 * kMaxRings * kArcSamples;

		enum SampleState : UInt8 {
			kUnprobed,
			kNoGround,
			kDeferred,
			kRejected
		};
		struct SweepSample {
			float bearing, radius, z;
			bool road, front;
			SampleState state;
		};

		//the half circle away from the camera first, rings from the ride's own spawn distance out to the reach,
		//then the half it faces when the search may open up. a ring is walked from a random spoke so
		//spawns spread across the arc
		static int SweepSamples(float view, float reach, float topSpeed, bool anyDirection, SweepSample* out)
		{
			float radii[kMaxRings];
			int rings = SpawnRings::Radii(s_spawnRings, topSpeed, reach, radii, kMaxRings);
			int start = rand() % kArcSamples;
			float phase = Frand(0, 1.0f);
			int count = 0;
			for (int half = 0; half < (anyDirection ? 2 : 1); half++)
				for (int ring = 0; ring < rings; ring++)
					for (int n = 0; n < kArcSamples; n++) {
						int k = (start + n) % kArcSamples;
						float off = half ? -kPi * 0.5f : kPi * 0.5f;
						SweepSample& sample = out[count++];
						sample.bearing = view + off + (k + phase) * (kPi / kArcSamples);
						sample.radius = radii[ring];
						sample.z = 0;
						sample.road = false;
						sample.front = half != 0;
						sample.state = kUnprobed;
					}
			return count;
		}

		//the world's catalogued road points between the nearest ring and the reach, the ones behind the camera first,
		//the rest when the search may open up. false where the world has no catalogued road
		static bool RoadSamples(PlayerCharacter* pc, float view, float reach, float topSpeed, bool anyDirection,
			SweepSample* out, int* count)
		{
			float radii[kMaxRings];
			int rings = SpawnRings::Radii(s_spawnRings, topSpeed, reach, radii, kMaxRings);
			static NiVector3 points[kMaxSamples / 2];
			bool known = false;
			unsigned found = rings > 0
				? SpawnRoads::Near(pc->position, radii[0], radii[rings - 1], points, kMaxSamples / 2, &known)
				: 0;
			if (!known) return false;
			for (unsigned i = found; i > 1; i--) std::swap(points[i - 1], points[rand() % i]);
			*count = 0;
			for (int half = 0; half < (anyDirection ? 2 : 1); half++)
				for (unsigned i = 0; i < found; i++) {
					float dx = points[i].x - pc->position.x, dy = points[i].y - pc->position.y;
					float bearing = atan2f(dx, dy);
					bool front = cosf(bearing - view) > 0;
					if (front != (half != 0)) continue;
					out[(*count)++] = {bearing, sqrtf(dx * dx + dy * dy), 0, false, front, kUnprobed};
				}
			return true;
		}

		//road-like ground first through the whole sweep, then any ground, each sample probed once.
		//with a base the hit must also hold its footprint, else the first safe hit is the drop point
		static bool RoadSpawnPoint(PlayerCharacter* pc, NiVector3* outAt, float* outBearing,
			bool roadOnly, bool avoidCombat, TESForm* base = nullptr, float reach = 0,
			bool anyDirection = false, bool avoidTowns = true)
		{
			Config* profile = base ? ProfileForForm(base->refID) : nullptr;
			bool haveDrop = false;
			NiVector3 drop = {};
			float dropBearing = 0;
			int tries = 0;
			//a search where some ground passed the town and ground tests was refused for now, none passing is the place
			bool tested = false;
			s_lastRefusal = nullptr;
			s_lastRefusalKind = EncounterRefusals::kNone;
			SpawnSafety::Begin(avoidCombat, avoidTowns);
			static SweepSample samples[kMaxSamples];
			float topSpeed = profile ? profile->topSpeed : 0;
			int count = 0;
			//a search that keeps out of towns keeps to the roads that reach a place, a hunt goes where its target is
			bool roads = avoidTowns && RoadSamples(pc, SpawnSafety::ViewHeading(), reach, topSpeed, anyDirection, samples, &count);
			if (!roads) count = SweepSamples(SpawnSafety::ViewHeading(), reach, topSpeed, anyDirection, samples);
			//a sample inside town limits moves out along its spoke past the edge, dropped when an earlier ring
			//of the spoke already landed there or the edge lies where the ride would retire
			float edgeLimit = s_despawnDistance - kClearSearch;
			for (int i = 0; i < count && !roads; i++) {
				SweepSample& sample = samples[i];
				float pushed = SpawnSafety::OutsideTown(pc->position, sample.bearing, sample.radius, kClearSearch);
				if (pushed == sample.radius) continue;
				const SweepSample* inner = i >= kArcSamples ? &samples[i - kArcSamples] : nullptr;
				bool landed = inner && inner->bearing == sample.bearing && inner->radius >= pushed;
				sample.radius = pushed;
				if (!landed && pushed <= edgeLimit) continue;
				sample.state = kRejected;
				if (!landed) s_lastRefusal = "town limits reach past the retirement distance";
			}
			for (int pass = 0; pass < (roadOnly ? 1 : 2); pass++) {
				for (int i = 0; i < count; i++) {
					SweepSample& sample = samples[i];
					if (sample.state == kNoGround || sample.state == kRejected) continue;
					if (pass == 1 && sample.state != kDeferred) continue;
					NiVector3 at = pc->position;
					at.x += sinf(sample.bearing) * sample.radius;
					at.y += cosf(sample.bearing) * sample.radius;
					if (sample.state == kUnprobed) {
						float halfWindow = fmaxf(kGroundWindow * 3.0f, sample.radius);
						if (!GroundAt(at.x, at.y, pc->position.z, &sample.z, nullptr, &sample.road, halfWindow)) {
							sample.state = kNoGround;
							continue;
						}
						if (!sample.road) {
							sample.state = kDeferred;
							if (pass == 0) continue;
						}
					}
					at.z = sample.z + kRestClearance;
					sample.state = kRejected;
					tested = true;
					if (!SpawnSafety::Clear(at, &s_lastRefusal)) continue;
					if (!sample.front && SpawnSafety::PointInView(at)) {
						s_lastRefusal = "in view";
						continue;
					}
					if (profile) {
						if (!haveDrop) {
							haveDrop = true;
							drop = at;
							dropBearing = sample.bearing;
						}
						if (tries >= kFootprintTries) continue;
						tries++;
						NiVector3 clear = at;
						if (!VehicleDelivery::ClearGround(pc, base, *profile, clear,
								RoadHeading(at, sample.bearing + kPi), kClearSearch, kClearAvoid)) {
							s_lastRefusal = "no clear ground";
							continue;
						}
						if (!sample.front && SpawnSafety::PointInView(clear)) {
							s_lastRefusal = "in view";
							continue;
						}
						at = clear;
					}
					*outAt = at;
					*outBearing = sample.bearing;
					return true;
				}
			}
			if (!haveDrop) {
				if (!s_lastRefusal) s_lastRefusal = roads && !count ? "no catalogued road in reach" : roadOnly ? "no road-like ground"
																											   : "no ground";
				s_lastRefusalKind = tested ? EncounterRefusals::kTransient : EncounterRefusals::kPlace;
				return false;
			}
			Log("traffic: no footprint fits on %d spawn samples out to %.0f, dropping on the first safe one",
				count, reach);
			*outAt = drop;
			*outBearing = dropBearing;
			return true;
		}

		//the road's own direction, read by probing a short way ahead on headings
		//around the one that faces the player, that one first so the ride still
		//tends to cross their view
		static float RoadHeading(const NiVector3& at, float towardPlayer)
		{
			static const float kOffsets[8] = { 0, 0.5f, -0.5f, 1.0f, -1.0f, 1.5f, -1.5f, kPi };
			for (float off : kOffsets) {
				float h = towardPlayer + off;
				float gz = 0;
				bool road = false;
				if (GroundAt(at.x + sinf(h) * 350.0f, at.y + cosf(h) * 350.0f, at.z, &gz, nullptr, &road)
					&& road && fabsf(gz - at.z) < 120.0f)
					return h + Frand(-0.15f, 0.15f);
			}
			return towardPlayer + Frand(-0.6f, 0.6f);
		}

		static float Dist2(const NiVector3& a, const NiVector3& b)
		{
			float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
			return dx * dx + dy * dy + dz * dz;
		}

		//a traffic horse rides the iHorseGait rung, iHorseTowGait while it draws a cart, a car keeps the global default
		static float RideCruise(TESObjectREFR* veh)
		{
			Config* profile = veh && IsLivingMountActor(veh) ? ProfileForVehicle(veh) : nullptr;
			UInt32 rung = veh && Trailer::TrailerOf(veh->refID) ? s_horseTowGait : s_horseGait;
			return profile ? HorseGaitPolicy::CruiseMS(*profile, rung, s_cfgGlobal.horseGaitLadder) : 0;
		}

		//a freed created refid goes straight to the next spawn (0x4696F0 lowers the next-id counter)
		void ForgetRecycledID(UInt32 refID)
		{
			if (refID >> 24 != 0xFF) return;
			if (VehicleAccess::IsRetained(refID))
				Log("traffic: %08X reuses the refid of a ride the player had, its records dropped", refID);
			HorseOwnership::Forget(refID);
			VehicleAccess::Forget(refID);
			TrafficLeftovers::Forget(refID);
			RiderBrain::ForgetParked(refID);
			RideCrews::Forget(refID);
			InsaneMode::ForgetRef(refID);
		}

		bool SpawnRide(const NiVector3& requested, float heading, TESForm* vehBase, TESForm* driverBase,
			UInt32 questID, UInt32 leaderVehID, bool persistent, UInt32* outVehID,
			UInt32* outDriverID, const SpawnOptions* options)
		{
			bool adopted = options && options->driver;
			s_placementRefused = false;
			s_residentsRefused = false;
			SpawnTiming::Clock clock;
			SpawnTiming::Rider unused;
			SpawnTiming::Rider& timing = options && options->timing ? *options->timing : unused;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !vehBase) return false;
			NiVector3 at = requested;
			float pitch = 0, roll = 0, plane = 0;
			Config* profile = ProfileForForm(vehBase->refID);
			bool grounded = !(options && options->airborne);
			if (grounded) {
				bool hidden = !SpawnSafety::PointInView(requested);
				float search = options && options->clearSearch > 0 ? options->clearSearch : kClearSearch;
				bool fitted = profile
					&& VehicleDelivery::ClearGround(pc, vehBase, *profile, at, heading, search, kClearAvoid, &pitch, &roll, &plane,
						options ? options->groundTilt : 0);
				//no flat footprint drops the vehicle level on the floor at the point unless the caller looks elsewhere first
				float floor = 0;
				if (!fitted && profile && !(options && options->exactFootprint)
					&& GroundAt(requested.x, requested.y, requested.z, &floor)) {
					at = requested;
					plane = floor;
					at.z = VehicleDelivery::RestZ(vehBase, *profile, floor);
					Log("traffic: no flat footprint for %08X near %.0f/%.0f, dropped on the floor", vehBase->refID,
						requested.x, requested.y);
				} else if (!fitted) {
					timing.clear += clock.Lap();
					s_lastRefusal = "no clear ground";
					s_placementRefused = true;
					Log("traffic: no flat clear footprint for %08X within %.0f of %.0f/%.0f",
						vehBase->refID, search, requested.x, requested.y);
					return false;
				} else if (hidden && SpawnSafety::PointInView(at)) {
					timing.clear += clock.Lap();
					s_lastRefusal = "in view";
					s_placementRefused = true;
					Log("traffic: clear footprint for %08X moved into view at %.0f/%.0f, refused",
						vehBase->refID, at.x, at.y);
					return false;
				}
				if (SpawnSafety::InTown(at)) {
					timing.clear += clock.Lap();
					s_lastRefusal = "inside town limits";
					s_placementRefused = true;
					Log("traffic: footprint for %08X at %.0f/%.0f is inside a town anchor, refused", vehBase->refID, at.x, at.y);
					return false;
				}
			}
			timing.clear += clock.Lap();
			TESObjectCELL* cell = pc->parentCell;
			UInt8 baseType = vehBase->typeID;
			//placeatme resolves a levelled base and wakes an actor, a plain ride is created where it stands
			bool moved = !cell || baseType == kFormType_TESNPC || baseType == kFormType_TESCreature || baseType == kFormType_TESLevCreature
				|| baseType == kFormType_TESLevCharacter;
			NiVector3 rot{0, 0, 0};
			//a move re-files the model load placeobject queued, 0x4698A0 assigns the cell before 3d loads
			TESObjectREFR* veh = moved
				? ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(pc, vehBase, 1, 0, 0, 0)
				: ThisCall<TESObjectREFR*>(0x4698A0, DataHandler::GetSingleton(), vehBase, &at, &rot, cell, cell->worldSpace,
					  (TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
			timing.vehicle += clock.Lap();
			if (!veh) {
				Log("traffic: vehicle spawn failed for %08X", vehBase->refID);
				return false;
			}
			ForgetRecycledID(veh->refID);
			//the engine destroys a nonpersistent actor once its cell unloads, whatever still points at it
			RetainForRetirement(veh);
			if (moved) MoveToRef(veh, pc, at.x - pc->position.x, at.y - pc->position.y, at.z - pc->position.z);
			timing.vehicle += clock.Lap();
			bool hull = OneBody::EnsureHull(veh);
			AiVehiclePolicy::VehicleKind kind = AiVehiclePolicy::Classify(
				IsRegisteredVehicleActor(veh) || IsLivingMountActor(veh), hull);
			if (kind == AiVehiclePolicy::kInvalid) {
				Log("traffic: spawned reference %08X is not a vehicle", veh->refID);
				SafeDeleteSpawnedRef(veh);
				return false;
			}
			SetAngleZ(veh, 0, 0, AiVehiclePolicy::ReferenceYaw(heading, kind));
			if (hull) {
				if (grounded) at.z = VehicleDelivery::RestZ(vehBase, *profile, plane, veh);
				OneBody::Relocate(veh, at, heading, pitch, roll);
			}
			if (options && options->airborne) {
				//rotors already at flight speed, a cold start mid-air is a fall to the ground
				Config* profile = ProfileForVehicle(veh);
				if (profile && IsVtolAircraft(*profile)) Rotorcraft::PrepareResume(veh->refID);
			}
			NoteSeenVehicle(veh->refID);
			timing.hull += clock.Lap();
			Actor* driver = nullptr;
			UInt32 driverID = 0;
			if (adopted) {
				driver = options->driver;
				driverID = driver->refID;
				RideBoarding::PlaceDriver(driver, veh);
			} else if (driverBase) {
				TESObjectREFR* spawned = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*,
					TESForm*, UInt32, UInt32, UInt32, float))kAddr_PlaceAtMe)(
					veh, driverBase, 1, 0, 0, 0);
				unsigned resident = 0;
				if (spawned && spawned->IsActor() && options && options->welcomeOnly
					&& SpawnSafety::Unwelcome(spawned->refID, at, &resident)) {
					Log("traffic: %08X and a %08X rider would fight at %.0f/%.0f, the ride is not placed", resident,
						spawned->baseForm ? spawned->baseForm->refID : 0, at.x, at.y);
					s_lastRefusal = "the rider and the people there would fight";
					s_residentsRefused = true;
					ForgetRecycledID(spawned->refID);
					SafeDeleteSpawnedRef(spawned);
					OneBody::ForgetHull(veh->refID);
					SafeDeleteSpawnedRef(veh);
					ForgetVehicleRef(veh->refID);
					return false;
				}
				if (spawned && spawned->IsActor()) {
					ForgetRecycledID(spawned->refID);
					RiderOutfit::Dress(spawned);
					driver = (Actor*)spawned;
					driverID = spawned->refID;
					if (options && options->orders) RiderOrders::Take(driver, options->orders);
					RideBoarding::PlaceDriver(driver, veh);
				}
				else {
					//a requested driver that never appears fails the whole ride
					Log("traffic: driver spawn failed for %08X", driverBase->refID);
					if (spawned) SafeDeleteSpawnedRef(spawned);
					OneBody::ForgetHull(veh->refID);
					SafeDeleteSpawnedRef(veh);
					ForgetVehicleRef(veh->refID);
					return false;
				}
			}
			TrafficOwnership::Assign(veh, driver);
			timing.driver += clock.Lap();
			//the trailer pairs before the ride starts, which waits for it to be laid on the hitch
			UInt32 trailerID = options && options->trailer ? TowedRigs::Attach(veh, options->trailer, heading, driver) : 0;
			RideRequest request;
			request.vehicle = veh;
			request.driver = driver;
			request.navMode = kNav_Wander;
			request.source = kRide_Traffic;
			request.groupLeaderVehID = leaderVehID;
			request.cruise = RideCruise(veh);
			if (options) {
				request.huntTargetID = options->huntTargetID;
				request.leash = options->leash;
			}
			const char* error = nullptr;
			bool started = StartRide(request, &error);
			timing.start += clock.Lap();
			if (!started) {
				Log("traffic: ride refused for %08X (%s)", veh->refID,
					error ? error : "no reason");
				if (driver) TrafficOwnership::Release(veh->refID, driver, !adopted);
				if (driver && !adopted) SafeDeleteSpawnedRef(driver);
				TowedRigs::Discard(trailerID);
				OneBody::ForgetHull(veh->refID);
				SafeDeleteSpawnedRef(veh);
				ForgetVehicleRef(veh->refID);
				return false;
			}
			//a rider an encounter handed over is retained only once it rides, a refused one stays the encounter's to clear
			RetainForRetirement(driver);
			TrafficCar car{veh->refID, driverID, false, false, questID, persistent, leaderVehID};
			if (options) {
				car.budget = options->budget;
				car.huntTargetID = options->huntTargetID;
				car.leash = options->leash;
				car.bailHull = options->bailHull;
				car.destination = options->destination;
			}
			car.trailerID = trailerID;
			s_cars.push_back(car);
			if (options && options->passengers && options->passengerCount)
				RideCrews::Order(veh->refID, options->passengers->refID, options->passengerCount,
					options->orders ? options->orders->refID : 0);
			if (options && options->fuelShare >= 0 && profile && profile->fuelOn) {
				VehPersist& tank = Persist(veh->refID, *profile);
				tank.fuel = profile->fuelCap * (options->fuelShare < 1 ? options->fuelShare : 1);
				Log("traffic: %08X starts with %.1f of %.0f in the tank", veh->refID, tank.fuel, profile->fuelCap);
			}
			Log("traffic: spawned %08X driver %08X at %.0f %.0f heading %.2f quest %08X leader %08X%s",
				veh->refID, driverID, at.x, at.y, heading, questID, leaderVehID,
				persistent ? " persistent" : "");
			TrafficNotices::Spawned(at, veh, driver);
			if (outVehID) *outVehID = veh->refID;
			if (outDriverID) *outDriverID = driverID;
			return true;
		}

		static bool TankDry(UInt32 vehID)
		{
			UInt32 hull = OneBody::HullFor(vehID);
			return VehiclePersistence::EmptyFuel(hull ? hull : vehID);
		}

		static void AttemptSpawn(PlayerCharacter* pc)
		{
			UInt32 vehID = RideShares::PickRide(s_trafficVehicleForms, "traffic");
			TESForm* vehBase = vehID ? LookupForm(vehID) : nullptr;
			if (!vehBase) {
				Log("traffic: no vehicle base picked, attempt dropped");
				return;
			}
			Log("traffic: attempt with %08X", vehBase->refID);
			float bearing = 0;
			NiVector3 at;
			if (!RoadSpawnPoint(pc, &at, &bearing, true, true, vehBase)) {
				//no road behind the player yet, look again soon instead of sitting
				//out a whole interval
				s_timer = 5.0f;
				Log("traffic: no usable road in the spawn arc (%s), retry in 5s",
					s_lastRefusal ? s_lastRefusal : "no road-like ground");
				return;
			}
			TESForm* driverBase = s_trafficDriverForms.empty() ? nullptr : LookupForm(
				s_trafficDriverForms[rand() % s_trafficDriverForms.size()]);
			SpawnRide(at, RoadHeading(at, bearing + kPi), vehBase, driverBase, 0, 0, false,
				nullptr, nullptr);
		}

		//a fleeing ride with no destination of its own runs along its heading away from the driver's fight
		static void BindFlee(TrafficCar& car, TESObjectREFR* veh, Actor* driver)
		{
			Actor* from = RiderBrain::Fighting(driver) ? driver->GetCombatTarget() : nullptr;
			if (!from || !from->parentCell) return;
			float bearing = UnderFire::FleeBearing(veh->rotation.z, veh->position.x, veh->position.y, from->position.x,
				from->position.y);
			car.destination = UnderFire::FleePoint(from->refID, veh->position.x, veh->position.y, veh->position.z, bearing);
			Log("traffic: %08X flees %08X toward %.0f/%.0f", car.vehID, from->refID, car.destination.x, car.destination.y);
		}

		//a rider that gave up walks on to where its ride was going rather than standing in the road
		static void WalkOn(const TrafficCar& car, TESObjectREFR* driver)
		{
			if (!driver || !driver->baseForm || !car.destination.refID) return;
			RiderWalks::Start(car.driverID, driver->baseForm->refID, car.destination.refID, car.destination.x, car.destination.y,
				std::fmin(car.destination.radius, kWalkArrival));
			Log("traffic: rider %08X walks on to %08X", car.driverID, car.destination.refID);
		}

		static void UpdateTracked(PlayerCharacter* pc)
		{
			if (TrafficGates::DespawnHeld()) return;
			float despawn2 = s_despawnDistance * s_despawnDistance;
			for (UInt32 i = 0; i < s_cars.size();) {
				TrafficCar& car = s_cars[i];
				TESObjectREFR* veh = ResolveRef(car.vehID);
				if (veh && VehicleAccess::IsRetained(car.vehID)) {
					//the player took the vehicle, its rider stays behind like any leftover
					TESObjectREFR* driver = ResolveRef(car.driverID);
					if (driver && RideVehicleForDriver(car.driverID)) { i++; continue; }
					RiderBrain::ForgetParked(car.driverID);
					if (driver) TrafficLeftovers::Add(car.driverID, TrafficLeftovers::kLeftover, false, car.vehID);
					TowedRigs::Leave(car.trailerID, car.vehID, TrafficLeftovers::kLeftover);
					RideCrews::Leave(car.vehID, TrafficLeftovers::kLeftover);
					PatrolRoads::Unbind(car.vehID);
					s_cars.erase(s_cars.begin() + i);
					continue;
				}
				if (!veh) {
					//the vehicle went away under us, its orphaned driver retires once unseen
					if (ResolveRef(car.driverID))
						TrafficLeftovers::Add(car.driverID, TrafficLeftovers::kRetiree, false);
					OneBody::ForgetHull(car.vehID);
					VehicleAccess::Forget(car.vehID);
					Log("traffic: %08X vanished, forgotten", car.vehID);
					TowedRigs::Leave(car.trailerID, car.vehID, TrafficLeftovers::kRetiree);
					RideCrews::Leave(car.vehID, TrafficLeftovers::kRetiree);
					PatrolRoads::Unbind(car.vehID);
					s_cars.erase(s_cars.begin() + i);
					continue;
				}
				//an encounter's own chase range outlasts the ambient despawn ring
				float playerDistance2 = Dist2(veh->position, pc->position);
				bool rangeFar = playerDistance2 > std::fmax(despawn2, car.leash * car.leash);
				bool edge = !car.huntTargetID && NearGridEdge(veh->position);
				bool vehFar = rangeFar || edge;
				if (RideStateForVehicle(car.vehID) != kState_None) {
					if (edge && !car.atEdge && !car.stopRequested)
						Log("traffic: %08X at the loaded grid's edge %.0f from the player, stands until it is unseen or the ground ahead loads", car.vehID, std::sqrt(playerDistance2));
					car.atEdge = edge && !car.stopRequested;
					car.rode = car.rode || !RideRequests::Contains(car.vehID);
					//a horse that lost its cart rides at the pace it rides without one
					if (car.trailerID && !car.trailerLost && Trailer::TrailerOf(car.vehID) != car.trailerID) {
						car.trailerLost = true;
						if (IsLivingMountActor(veh)) SetRideCruise(car.vehID, RideCruise(veh));
					}
					//a rider under fire or in combat gets off and fights as a plain npc,
					//the ride stop releases every riding state through the ai bank only
					TESObjectREFR* driverRef = ResolveRef(car.driverID);
					Actor* driver = driverRef && driverRef->IsActor() ? (Actor*)driverRef : nullptr;
					if (!InsaneMode::OwnsVehicle(car.vehID)) {
						bool exposed = RideIsExposed(car.vehID);
						bool hostile = car.huntTargetID || car.bailHull > 0;
						if (!car.responseChecked && car.response == UnderFire::kUnrolled && car.attacked) {
							car.responseChecked = true;
							//actorvalueowner::getactorvalue is the float slot at +0x0c, actor owns it at +0xa4
							float confidence = driver ? driver->avOwner.GetActorValue(kAVCode_Confidence) : 2.0f;
							if (UnderFire::Answers(car.response, car.attacked, hostile, exposed, confidence)) {
								car.response = UnderFire::Answer(confidence, Frand(0, 1), Trailer::TrailerOf(car.vehID) != 0);
								SetRideAggression(car.vehID, UnderFire::Aggression(car.response));
								Log("traffic: %08X under fire, driver %s confidence %.0f", car.vehID, UnderFire::Name(car.response), confidence);
							}
						}
						bool combat = RiderBrain::Fighting(driver) && exposed && car.response != UnderFire::kFlee;
						if (car.response == UnderFire::kFlee && !car.destination.refID) BindFlee(car, veh, driver);
						bool leaves = UnderFire::LeavesSeat(car.response, car.attacked, hostile, exposed);
						if ((combat || leaves) && !car.stopRequested) {
							car.stopRequested = true;
							car.fought = true;
							RequestRideDismount(car.vehID, RideStop::Reason::Urgent);
							RiderBrain::NoteUnseated(car.driverID, car.vehID);
							Log("traffic: rider %08X %s, dismounting %08X", car.driverID,
								combat ? "in combat" : "under fire", car.vehID);
							i++;
							continue;
						}
					}
					//a hostile driver bails out below its hull share and fights on foot
					if (car.bailHull > 0 && !car.stopRequested && OneBody::IsHull(car.vehID)) {
						float max = OneBody::MaxHealth(car.vehID), health = OneBody::Health(car.vehID);
						if (max > 0 && std::isfinite(health) && health < max * car.bailHull) {
							car.stopRequested = true;
							car.fought = true;
							car.bailed = true;
							RequestRideDismount(car.vehID, RideStop::Reason::Urgent);
							RiderBrain::NoteUnseated(car.driverID, car.vehID);
							Log("traffic: %08X at %.0f%% hull, rider %08X bails out", car.vehID,
								100.0f * health / max, car.driverID);
							i++;
							continue;
						}
					}
					//a ride that went nowhere or ran dry gives up, its rider walks and the vehicle is left behind
					bool dry = !car.stopRequested && TankDry(car.vehID);
					if (!car.stopRequested && (dry || PatrolRoads::GaveUp(car.vehID))) {
						car.stopRequested = car.gaveUp = true;
						car.fought = car.attacked = false;
						RequestRideDismount(car.vehID, RideStop::Reason::Calm);
						Log("traffic: rider %08X %s, gets out of %08X", car.driverID, dry ? "ran dry" : "gave up", car.vehID);
						i++;
						continue;
					}
					if (vehFar && !car.huntTargetID && !car.stopRequested && !SpawnSafety::InView(veh)) {
						//a pair still riding when it leaves range ended its ride driving, whatever it fought on the way
						car.stopRequested = true;
						car.retiring = true;
						car.fought = car.attacked = false;
						StopRideByVehicle(car.vehID, false);
						Log("traffic: %08X wandered out of range (%s) %.0f from the player, ride stopped", car.vehID,
							rangeFar ? "past its range" : "at the loaded grid's edge", std::sqrt(playerDistance2));
					}
					i++;
					continue;
				}
				//a ride that ended in a wreck or a persistent encounter leaves its vehicle behind, an intact
				//vehicle whose rider died is abandoned while the corpse keeps its days
				TESObjectREFR* driver = ResolveRef(car.driverID);
				bool driverDead = !driver || (driver->IsActor() && ((Actor*)driver)->GetDead());
				bool vehAlive = AiVehicleAlive(veh);
				bool dead = driverDead || !vehAlive;
				//a rider that stepped off for its package stays a traffic pair until it remounts, a
				//hunting rider stays one however its ride ended, until it dies or is far. one that gave up is done riding
				bool holds = !car.gaveUp && (RiderBrain::IsParked(car.driverID, car.vehID) || car.bailed || car.huntTargetID);
				if (!driverDead && !car.retiring && holds) {
					car.fought = car.fought || car.attacked;
					car.stopRequested = car.attacked = false;
					//the hunt lived in the ride, on foot it is the actor's own fight
					TESObjectREFR* target = car.huntTargetID ? ResolveRef(car.huntTargetID) : nullptr;
					if (!car.engaged && target && target->IsActor() && driver->IsActor()
						&& Dist2(driver->position, target->position) < kEngageOnFoot * kEngageOnFoot) {
						car.engaged = true;
						NativeOwnership::StartCombatWith((Actor*)driver, (Actor*)target);
						Log("traffic: %08X ride over, rider %08X fights %08X on foot", car.vehID,
							car.driverID, car.huntTargetID);
					}
					if (!vehFar || SpawnSafety::InView(veh)) { i++; continue; }
					car.retiring = true;
				}
				RiderBrain::ForgetParked(car.driverID);
				if (car.questID && !car.leaderVehID && driverDead)
					Encounters::NoteLeaderDead(car.questID, car.vehID, vehAlive);
				if (car.borrowed) {
					//a borrowed world vehicle is never a leftover, it waits unseen and goes home
					if (!car.retiring) {
						car.retiring = true;
						if (driver) TrafficLeftovers::Add(car.driverID, TrafficLeftovers::kLeftover, false, 0);
						RideCrews::Leave(car.vehID, TrafficLeftovers::kLeftover);
						Log("traffic: borrowed %08X ride over, rider %08X left behind", car.vehID, car.driverID);
					}
					if (!vehFar || SpawnSafety::InView(veh)) {
						i++;
						continue;
					}
					if (RideStateForVehicle(car.vehID) == kState_None) OneBody::Relocate(veh, car.home, car.homeHeading);
					Log("traffic: borrowed %08X returned home", car.vehID);
					PatrolRoads::Unbind(car.vehID);
					s_cars.erase(s_cars.begin() + i);
					continue;
				}
				bool insane = car.questID == InsaneMode::kQuestTag;
				bool left = !insane && (car.persistent || dead);
				//a ride that ended stuck on its road failed like one that gave up, its rider walks on
				bool gaveUp = !insane && (car.gaveUp || PatrolRoads::EndedStuck(car.vehID));
				bool vehLeft = !insane && (car.persistent || !vehAlive);
				bool vehAbandoned = !insane && !vehLeft && (gaveUp || driverDead);
				auto kind = vehLeft ? TrafficLeftovers::kLeftover : vehAbandoned ? TrafficLeftovers::kAbandoned
																				 : TrafficLeftovers::kRetiree;
				auto driverKind = left ? TrafficLeftovers::kLeftover : gaveUp ? TrafficLeftovers::kAbandoned
																			  : TrafficLeftovers::kRetiree;
				TrafficLeftovers::Add(car.vehID, kind, true, driver ? car.driverID : 0);
				if (driver) TrafficLeftovers::Add(car.driverID, driverKind, false, car.vehID);
				TowedRigs::Leave(car.trailerID, car.vehID, kind);
				RideCrews::Leave(car.vehID, driverKind);
				//a pair whose ride never began stands where it was made, it goes the moment it is unseen
				if ((!car.rode && !left) || insane) {
					TrafficLeftovers::NoteBlocking(car.vehID);
					TrafficLeftovers::NoteBlocking(car.driverID);
				}
				Log("traffic: %08X ride over, %s", car.vehID,
					!vehLeft ? (vehAbandoned ? "abandoned" : "retiring") : car.persistent ? "left behind (persistent)"
																						  : "left behind (death)");
				TrafficNotices::Ended(veh, driver, !left ? "despawned" : car.persistent ? "left behind"
																						: "left behind, dead");
				if (gaveUp && !driverDead) WalkOn(car, driver);
				PatrolRoads::Unbind(car.vehID);
				s_cars.erase(s_cars.begin() + i);
			}
		}

		//a ride that turned back on its road is bound for the marker at the other end now
		static void TakeTurns()
		{
			for (auto& car : s_cars) {
				UInt32 marker = 0;
				if (!PatrolRoads::TakeTurn(car.vehID, marker)) continue;
				car.destination = SpawnSafety::DestinationAt(marker);
				Log("traffic: %08X turned back, bound for %08X", car.vehID, marker);
			}
		}

		//how long each group vehicle has stood still, measured from its own position
		static void TrackStillness(float dt)
		{
			for (auto& car : s_cars) {
				if (car.budget != PopulationRules::kBudgetGroup) continue;
				TESObjectREFR* veh = ResolveRef(car.vehID);
				if (!veh) continue;
				//a patrol halted between its legs stands on purpose
				if (!car.anchored || PatrolHalts::Halted(car.vehID) || Dist2(veh->position, car.anchor) > kMoveRadius * kMoveRadius) {
					car.anchored = true;
					car.anchor = veh->position;
					car.still = 0;
				} else {
					bool held = car.still < s_groupStill;
					car.still += dt;
					if (held && car.still >= s_groupStill)
						Log("traffic: group vehicle %08X stood still %.0fs, it no longer holds a group slot", car.vehID, car.still);
				}
			}
		}

		void Update(float dt)
		{
			TrafficGates::Update(dt);
			WorldProfiles::Update();
			TrafficEvents::Drain();
			TrafficOwnership::Audit(dt);
			PlacementCensus::Update(dt);
			HuntSquads::Update(dt);
			TowedRigs::Update(dt);
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell) return;
			TrafficLeftovers::Update(pc, dt, s_despawnDistance);
			OrphanHorses::Update(dt);
			RiderWalks::Update(dt);
			if (!s_directed && (!s_enabled || s_inert) && s_cars.empty()) return;
			UpdateTracked(pc);
			TrackStillness(dt);
			TakeTurns();
			PatrolHalts::Update(dt);
			Census census = Count();
			static float heartbeat = 0;
			heartbeat -= dt;
			if (heartbeat <= 0) {
				heartbeat = 30.0f;
				PopulationRules::Budgets budgets = LevelBudgets();
				Log("traffic: alive, interior %d tracked %u, near you %u riding %u/%u parked %u, groups %u/%u, resolved %d timer %.0f",
					pc->parentCell->IsInterior() ? 1 : 0, (UInt32)s_cars.size(), census.total, census.riding,
					budgets.riders, census.parked, GroupsNear(), budgets.groups, s_resolved ? (s_inert ? -1 : 1) : 0, s_timer);
			}
			if (pc->parentCell->IsInterior()) return;
			if (InsaneMode::Active()) return;
			//the encounter director owns spawning once a quest list resolved, this
			//pass then only tracks, the ini list is the fallback with no records
			if (s_directed || !s_enabled) return;
			if (!HasRoom(census, LevelBudgets().riders) || !SessionBudget()) return;
			if (!WorldAllowed()) return;
			if (!ResolveForms()) return;
			if (TrafficGates::SpawnHeld(nullptr)) return;
			s_timer -= dt;
			if (s_timer > 0) return;
			s_timer = Frand(s_spawnMin, s_spawnMax);
			AttemptSpawn(pc);
		}

		void OnWorldReset()
		{
			s_cars.clear();
			PatrolHalts::Reset();
			TowedRigs::Reset();
			PlacementCensus::OnWorldReset();
			TrafficLeftovers::Clear();
			OrphanHorses::Clear();
			RiderWalks::Clear();
			TrafficEvents::Clear();
			TrafficOwnership::Clear();
			s_timer = Frand(s_spawnMin, s_spawnMax);
		}

		void Save(NVSESerializationInterface* ser)
		{
			std::vector<TrafficLeftovers::Entry> live;
			double now = TrafficLeftovers::Now();
			for (const TrafficCar& car : s_cars) {
				if (!car.borrowed) live.push_back({car.vehID, TrafficLeftovers::kRetiree, 1, now, car.driverID});
				if (car.driverID) live.push_back({ car.driverID, TrafficLeftovers::kRetiree, 0, now, car.vehID });
				if (car.trailerID) live.push_back({car.trailerID, TrafficLeftovers::kRetiree, 1, now, car.vehID});
				//a traffic ride never resumes after a load, its crew is written as retirees beside it
				UInt32 crew[RideCrews::kSeats];
				RideCrews::Members(car.vehID, crew);
				for (UInt32 member : crew)
					if (member) live.push_back({member, TrafficLeftovers::kRetiree, 0, now, car.vehID});
			}
			//a marker a rider on foot was sent to is gone with the session that made it
			UInt32 markers[8];
			for (UInt32 i = 0, count = RiderStepsAside::Markers(markers, 8); i < count; ++i)
				live.push_back({markers[i], TrafficLeftovers::kRetiree, 1, now, 0});
			TrafficLeftovers::Save(ser, live.data(), (UInt32)live.size());
		}

		void SetDirected(bool directed)
		{
			if (directed != s_directed)
				Log("traffic: %s", directed ? "encounter director takes over spawning"
					: "ini spawner active");
			s_directed = directed;
		}

		bool FindEncounterSpawn(NiVector3* at, float* bearing, bool avoidCombat, TESForm* base, float reach,
			bool avoidTowns)
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (reach <= 0 || reach > s_encounterReach) reach = s_encounterReach;
			s_lastRefusalKind = EncounterRefusals::kTransient;
			return pc && at && bearing
				&& RoadSpawnPoint(pc, at, bearing, false, avoidCombat, base, reach, true, avoidTowns);
		}

		bool FindCloseSpawn(NiVector3* at, float* bearing, TESForm* base, float reach)
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (reach <= 0 || reach > s_encounterReach) reach = s_encounterReach;
			s_lastRefusalKind = EncounterRefusals::kTransient;
			return pc && at && bearing
				&& RoadSpawnPoint(pc, at, bearing, false, false, base, reach, false, false);
		}

		const char* LastRefusal()
		{
			return s_lastRefusal;
		}

		EncounterRefusals::Kind LastRefusalKind()
		{
			return s_lastRefusalKind;
		}

		bool ResidentsRefused()
		{
			return s_residentsRefused;
		}

		bool PlacementRefused()
		{
			return s_placementRefused;
		}

		float RoadHeadingAt(const NiVector3& at, float towardPlayer)
		{
			return RoadHeading(at, towardPlayer);
		}

		bool GroundSnap(NiVector3& at, float referenceZ)
		{
			float groundZ = 0;
			int material = -1;
			if (!GroundAt(at.x, at.y, referenceZ, &groundZ, &material)) return false;
			at.z = groundZ + kRestClearance;
			return true;
		}

		float HorseCruise(TESObjectREFR* horse) { return RideCruise(horse); }

		bool SpawnBudget()
		{
			return HasRoom(Count(), LevelBudgets().riders) && SessionBudget();
		}

		bool SessionBudget(UInt32 riders)
		{
			UInt32 reserve = s_cfgGlobal.population.sessionReserve;
			return AiSessionsInUse() + PatrolHalts::Seats() + reserve + (riders ? riders : 1) <= s_aiSessionCap;
		}

		//a hostile persistent pair counts while it is tracked at all, bailed out or unhorsed
		static bool Live(const TrafficCar& car)
		{
			return !VehicleAccess::IsRetained(car.vehID)
				&& (RideStateForVehicle(car.vehID) != kState_None || (car.persistent && car.huntTargetID) || PatrolHalts::Halted(car.vehID));
		}

		UInt32 AliveFor(UInt32 questID)
		{
			UInt32 alive = RiderJourneys::AliveFor(questID);
			for (auto& car : s_cars)
				if (car.questID == questID && Live(car)) alive++;
			return alive;
		}

		UInt32 GroupsFor(UInt32 questID)
		{
			std::vector<UInt32> groups;
			for (auto& car : s_cars) {
				UInt32 group = car.leaderVehID ? car.leaderVehID : car.vehID;
				if (car.questID == questID && Live(car) && std::find(groups.begin(), groups.end(), group) == groups.end())
					groups.push_back(group);
			}
			return (UInt32)groups.size();
		}

		UInt32 GroupsNear()
		{
			std::vector<UInt32> groups;
			for (auto& car : s_cars) {
				if (car.budget != PopulationRules::kBudgetGroup || !Live(car)) continue;
				if (!RideRequests::Contains(car.vehID) && !LoadedNear(car.vehID)) continue;
				//a group whose every vehicle has stood still this long is no longer road traffic
				if (car.still >= s_groupStill) continue;
				UInt32 group = car.leaderVehID ? car.leaderVehID : car.vehID;
				if (std::find(groups.begin(), groups.end(), group) == groups.end()) groups.push_back(group);
			}
			return (UInt32)groups.size();
		}

		float SpawnInterval()
		{
			return Frand(s_spawnMin, s_spawnMax);
		}

		float EncounterReach()
		{
			return s_encounterReach;
		}

		const PopulationRules::ConvoySizes& ConvoySizes()
		{
			return s_convoySizes;
		}

		float RetireDistance()
		{
			return s_despawnDistance;
		}

		float SpawnDistance()
		{
			return s_spawnRings.slow;
		}

		UInt32 RandomDriverBase()
		{
			ResolveForms();
			if (s_trafficDriverForms.empty()) return 0;
			return s_trafficDriverForms[rand() % s_trafficDriverForms.size()];
		}

		UInt32 RideOfRider(UInt32 riderRefID)
		{
			for (const TrafficCar& car : s_cars)
				if (riderRefID && car.driverID == riderRefID) return car.vehID;
			return RiderJourneys::RideOf(riderRefID);
		}

		bool Tracks(UInt32 vehRefID)
		{
			for (const TrafficCar& car : s_cars)
				if (vehRefID && car.vehID == vehRefID) return true;
			return false;
		}

		UInt32 RiderOfRide(UInt32 vehRefID)
		{
			for (const TrafficCar& car : s_cars)
				if (vehRefID && car.vehID == vehRefID) return car.driverID;
			return RiderJourneys::RiderOf(vehRefID);
		}

		bool AdoptRemount(RideRequest& request)
		{
			if (!request.vehicle || !request.driver) return false;
			for (const TrafficCar& car : s_cars)
				if (car.vehID == request.vehicle->refID && car.driverID == request.driver->refID) {
					request.source = kRide_Traffic;
					request.groupLeaderVehID = car.leaderVehID;
					request.cruise = RideCruise(request.vehicle);
					request.aggression = UnderFire::Aggression(car.response);
					return true;
				}
			return false;
		}

		void NoteAttacked(UInt32 vehRefID)
		{
			for (TrafficCar& car : s_cars)
				if (vehRefID && (car.vehID == vehRefID || car.driverID == vehRefID)) car.attacked = true;
		}

		float RemountFloor(UInt32 vehRefID)
		{
			for (const TrafficCar& car : s_cars)
				if (vehRefID && car.vehID == vehRefID && car.bailed) return car.bailHull;
			return 0;
		}

		bool DestinationOf(UInt32 vehRefID, RideDestinations::Destination* out)
		{
			for (const TrafficCar& car : s_cars)
				if (vehRefID && car.vehID == vehRefID && car.destination.refID) {
					*out = PatrolHalts::Destination(vehRefID, car.destination);
					return true;
				}
			return false;
		}

		UnderFire::Response UnderFireResponse(UInt32 vehRefID)
		{
			for (const TrafficCar& car : s_cars)
				if (vehRefID && car.vehID == vehRefID) return car.response;
			return UnderFire::kUnrolled;
		}

		bool HuntsFights(UInt32 vehRefID)
		{
			for (const TrafficCar& car : s_cars)
				if (vehRefID && car.vehID == vehRefID)
					return UnderFire::HuntsFight(car.response, car.huntTargetID || car.bailHull > 0);
			return true;
		}

		bool BorrowRide(TESObjectREFR* veh, TESForm* driverBase, UInt32 questID, bool persistent,
			const SpawnOptions* options, UInt32* outDriverID)
		{
			if (!veh || !veh->parentCell || !driverBase || !AiVehicleAlive(veh)) return false;
			if (RideStateForVehicle(veh->refID) != kState_None || VehicleAccess::IsRetained(veh->refID)) return false;
			for (const TrafficCar& car : s_cars)
				if (car.vehID == veh->refID) return false;
			TESObjectREFR* spawned = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(veh, driverBase, 1, 0, 0, 0);
			if (!spawned || !spawned->IsActor()) {
				if (spawned) SafeDeleteSpawnedRef(spawned);
				Log("traffic: borrow driver spawn failed for %08X", driverBase->refID);
				return false;
			}
			ForgetRecycledID(spawned->refID);
			RetainForRetirement(spawned);
			RiderOutfit::Dress(spawned);
			Actor* driver = (Actor*)spawned;
			RideBoarding::PlaceDriver(driver, veh);
			RideRequest request;
			request.vehicle = veh;
			request.driver = driver;
			request.navMode = kNav_Wander;
			request.source = kRide_Traffic;
			request.cruise = RideCruise(veh);
			if (options) {
				request.huntTargetID = options->huntTargetID;
				request.leash = options->leash;
			}
			const char* error = nullptr;
			if (!StartRide(request, &error)) {
				Log("traffic: borrowed ride refused for %08X (%s)", veh->refID, error ? error : "no reason");
				SafeDeleteSpawnedRef(driver);
				return false;
			}
			TrafficCar car{veh->refID, driver->refID, false, false, questID, persistent, 0};
			car.borrowed = true;
			car.home = veh->position;
			car.homeHeading = veh->rotation.z;
			if (options) {
				car.budget = options->budget;
				car.huntTargetID = options->huntTargetID;
				car.leash = options->leash;
				car.bailHull = options->bailHull;
				car.destination = options->destination;
			}
			s_cars.push_back(car);
			if (options && options->passengers && options->passengerCount)
				RideCrews::Order(veh->refID, options->passengers->refID, options->passengerCount,
					options->orders ? options->orders->refID : 0);
			NoteSeenVehicle(veh->refID);
			Log("traffic: borrowed %08X driver %08X quest %08X from %.0f %.0f", veh->refID, driver->refID, questID,
				car.home.x, car.home.y);
			if (outDriverID) *outDriverID = driver->refID;
			return true;
		}
	}
}

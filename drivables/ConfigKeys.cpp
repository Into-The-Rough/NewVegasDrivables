#include "ConfigKeys.h"
#include "RideShares.h"
#include "RideControlsPolicy.h"
#include "SteadyRides.h"
#include "../src/RouteAccess.h"
#include "Log.h"
#include "../dynamics/PedestrianAvoidance.h"

#include <cerrno>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Drivables
{
	const char* kClusterStyles[] = { "bakelite", "chrome", "utility", "holo" };

	bool ClusterStyleKnown(const char* style)
	{
		for (const char* s : kClusterStyles)
			if (!_stricmp(s, style)) return true;
		return false;
	}

	static bool ApplyPassengerKey(Config& config, const std::string& key,
		const std::string& val, bool* recognized = nullptr)
	{
		if (recognized) *recognized = false;
		if (key.size() < 11 || key.compare(1, 9, "Passenger")) return false;
		const char* suffix = key.c_str() + 10;
		UInt32 index = 0;
		if (*suffix >= '0' && *suffix <= '9') {
			index = *suffix++ - '1';
			if (index >= kPassengerCapacity) return false;
		}
		bool creature = !strncmp(suffix, "Creature", 8);
		if (creature) suffix += 8;
		PassengerSeatConfig& seat = creature ? config.passengerCreatureSeats[index]
			: config.passengerSeats[index];
		if (key[0] == 's' && !strcmp(suffix, "IdleID")) {
			if (recognized) *recognized = true;
			UInt32 value;
			if (!ParseConfigUInt(val, 16, value) || value > 0xFFFFFF) return false;
			seat.idleLow = value;
			return true;
		}
		if (key[0] == 's' && !strcmp(suffix, "Skeleton")) {
			if (recognized) *recognized = true;
			if (val.size() >= sizeof(seat.skeleton)) return false;
			strncpy_s(seat.skeleton, val.c_str(), _TRUNCATE);
			for (char* ch = seat.skeleton; *ch; ch++)
				if (*ch == '/') *ch = '\\';
			return true;
		}
		if (key[0] == 'b' && !strcmp(suffix, "Enclosed")) {
			if (recognized) *recognized = true;
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			seat.enclosed = value != 0;
			return true;
		}
		if (key[0] == 'b' && !strcmp(suffix, "Door")) {
			if (recognized) *recognized = true;
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			seat.door = value != 0;
			return true;
		}
		if (key[0] == 'b' && !strcmp(suffix, "Pedals")) {
			if (recognized) *recognized = true;
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			seat.pedals = value != 0;
			return true;
		}
		if (key[0] == 's' && !strcmp(suffix, "DoorNode")) {
			if (recognized) *recognized = true;
			if (val.size() >= sizeof(seat.doorNode)) return false;
			strncpy_s(seat.doorNode, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key[0] == 'b' && !strcmp(suffix, "FirstPerson")) {
			if (recognized) *recognized = true;
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			seat.firstPerson = value != 0;
			return true;
		}
		if (key[0] == 's' && (!strcmp(suffix, "WeaponID") || !strcmp(suffix, "SecondWeaponID"))) {
			if (recognized) *recognized = true;
			UInt32 value;
			if (!ParseConfigUInt(val, 16, value) || value > 0xFFFFFF) return false;
			(suffix[0] == 'S' ? seat.secondWeaponLow : seat.weaponLow) = value;
			return true;
		}
		if (key[0] == 'f' && !strcmp(suffix, "LookArc")) {
			if (recognized) *recognized = true;
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 180.0f) return false;
			seat.lookArc = value;
			return true;
		}
		if (key[0] == 'f' && !strcmp(suffix, "HullCover")) {
			if (recognized) *recognized = true;
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 1.0f) return false;
			seat.hullCover = value;
			return true;
		}
		if (key[0] != 'f' || (strcmp(suffix, "CapsuleSideOffset")
			&& strcmp(suffix, "YawOffset") && strcmp(suffix, "SideOffset")
			&& strcmp(suffix, "FwdOffset") && strcmp(suffix, "ZOffset"))) return false;
		if (recognized) *recognized = true;
		float value;
		if (!ParseConfigFloat(val, value) || fabsf(value) > 10000.0f) return false;
		if (!strcmp(suffix, "CapsuleSideOffset")) {
			seat.capsuleSideOffset = value;
			seat.capsuleSideSet = true;
		}
		else if (!strcmp(suffix, "YawOffset")) seat.yawOffset = value;
		else {
			if (!strcmp(suffix, "SideOffset")) seat.sideOffset = value;
			else if (!strcmp(suffix, "FwdOffset")) seat.fwdOffset = value;
			else if (!strcmp(suffix, "ZOffset")) seat.zOffset = value;
			else return false;
			seat.positionSet = true;
		}
		return true;
	}

	static bool ParseEngineInertia(const std::string& token, float& inertia)
	{
		float value;
		if (!ParseConfigFloat(token, value) || (value != 0 && (value < 0.01f || value > 10.0f))) return false;
		inertia = value;
		return true;
	}

	bool ApplyKey(Config& c, const std::string& key, const std::string& val,
		bool vehicleSection, bool* recognized)
	{
		if (recognized) *recognized = true;
		if (key == "bIndustrialMachine") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.industrialMachine = value != 0;
			return true;
		}
		if (!vehicleSection && key == "bSpawnDebug") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.spawnDebug = value != 0;
			return true;
		}
		if (!vehicleSection && key == "bWorldVehicleSpawning") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.worldVehicleSpawning = value != 0;
			return true;
		}
		if (!vehicleSection) {
			static const struct {
				const char* key;
				bool Config::* member;
			} kEncounterToggles[] = {
				{"bEncounterHitSquadNCR", &Config::encounterHitSquadNCR},
				{"bEncounterHitSquadLegion", &Config::encounterHitSquadLegion},
				{"bEncounterHitSquadTalon", &Config::encounterHitSquadTalon},
				{"bEncounterHitSquadRegulator", &Config::encounterHitSquadRegulator},
				{"bEncounterHitSquadNCRAir", &Config::encounterHitSquadNCRAir},
				{"bEncounterDogfightAlien", &Config::encounterDogfightAlien},
				{"bEncounterBossNCRArmour", &Config::encounterBossNCRArmour},
				{"bEncounterBossFiendWarlord", &Config::encounterBossFiendWarlord},
				{"bEncounterBossLegionChariot", &Config::encounterBossLegionChariot},
				{"bEncounterBossRaiderRam", &Config::encounterBossRaiderRam},
			};
			for (const auto& toggle : kEncounterToggles) {
				if (key != toggle.key) continue;
				UInt32 value;
				if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
				c.*toggle.member = value != 0;
				return true;
			}
		}
		if (!vehicleSection && (key == "bWorldPlacements" || key == "bWorldStreetCleaner" || key == "bWorldBucketLoader" || key == "bWorldBicycle" || key == "bWorldMotorbike" || key == "bWorldPlane" || key == "bWorldSkateboardNorth" || key == "bWorldSkateboardEast" || key == "bWorldSkateboardNellis" || key == "bWorldPogo" || key == "bWorldUnicycle" || key == "bWorldOldRustyCar" || key == "bWorldPatrolCar" || key == "bWorldWheelchairClinic" || key == "bWorldWheelchairMcCarran" || key == "bWorldBicycleMcCarran" || key == "bWorldBoat" || key == "bWorldGolfCart" || key == "bWorldPatrolCarHighway" || key == "bWorldVertibird" || key == "bWorldCorvega" || key == "bWorldB29" || key == "bWorldApocalypticBuggy" || key == "bWorldType736" || key == "bWorldHighwayman" || key == "bWorldHopperVault21" || key == "bWorldHopperNovac" || key == "bWorldHoverBike" || key == "bWorldHotrod" || key == "bWorldTruckJunction" || key == "bWorldTruckPowder" || key == "bWorldArmyTrucks" || key == "bWorldFireTrucks" || key == "bWorldDeathCar" || key == "bWorldInterceptor" || key == "bWorldDeSoto" || key == "bWorldPershing" || key == "bWorldAlienCraft" || key == "bWorldCommonwealthTank" || key == "bWorldMarineAPC" || key == "bWorldMotorChariot" || key == "bWorldKhanScramblers" || key == "bWorldFighterJet" || key == "bWorldWoodenCart188" || key == "bWorldWoodenCartGrub" || key == "bWorldTrailerForlornHope" || key == "bWorldTrailerCampGolf" || key == "bWorldHovercraft" || key == "bWorldTandem188" || key == "bWorldFusionFlea" || key == "bWorldMountsOnly")) {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			if (key == "bWorldPlacements") c.worldPlacements = value != 0;
			else if (key == "bWorldStreetCleaner") c.worldStreetCleaner = value != 0;
			else if (key == "bWorldBucketLoader") c.worldBucketLoader = value != 0;
			else if (key == "bWorldBicycle") c.worldBicycle = value != 0;
			else if (key == "bWorldMotorbike") c.worldMotorbike = value != 0;
			else if (key == "bWorldPlane") c.worldPlane = value != 0;
			else if (key == "bWorldSkateboardNorth") c.worldSkateboardNorth = value != 0;
			else if (key == "bWorldSkateboardEast") c.worldSkateboardEast = value != 0;
			else if (key == "bWorldSkateboardNellis") c.worldSkateboardNellis = value != 0;
			else if (key == "bWorldPogo") c.worldPogo = value != 0;
			else if (key == "bWorldUnicycle") c.worldUnicycle = value != 0;
			else if (key == "bWorldOldRustyCar") c.worldOldRustyCar = value != 0;
			else if (key == "bWorldPatrolCar") c.worldPatrolCar = value != 0;
			else if (key == "bWorldWheelchairClinic") c.worldWheelchairClinic = value != 0;
			else if (key == "bWorldWheelchairMcCarran") c.worldWheelchairMcCarran = value != 0;
			else if (key == "bWorldBicycleMcCarran") c.worldBicycleMcCarran = value != 0;
			else if (key == "bWorldBoat") c.worldBoat = value != 0;
			else if (key == "bWorldGolfCart") c.worldGolfCart = value != 0;
			else if (key == "bWorldPatrolCarHighway") c.worldPatrolCarHighway = value != 0;
			else if (key == "bWorldVertibird") c.worldVertibird = value != 0;
			else if (key == "bWorldCorvega") c.worldCorvega = value != 0;
			else if (key == "bWorldB29") c.worldB29 = value != 0;
			else if (key == "bWorldApocalypticBuggy") c.worldApocalypticBuggy = value != 0;
			else if (key == "bWorldType736") c.worldType736 = value != 0;
			else if (key == "bWorldHighwayman") c.worldHighwayman = value != 0;
			else if (key == "bWorldHopperVault21") c.worldHopperVault21 = value != 0;
			else if (key == "bWorldHopperNovac") c.worldHopperNovac = value != 0;
			else if (key == "bWorldHoverBike") c.worldHoverBike = value != 0;
			else if (key == "bWorldHotrod") c.worldHotrod = value != 0;
			else if (key == "bWorldTruckJunction") c.worldTruckJunction = value != 0;
			else if (key == "bWorldTruckPowder") c.worldTruckPowder = value != 0;
			else if (key == "bWorldArmyTrucks") c.worldArmyTrucks = value != 0;
			else if (key == "bWorldFireTrucks") c.worldFireTrucks = value != 0;
			else if (key == "bWorldDeathCar") c.worldDeathCar = value != 0;
			else if (key == "bWorldInterceptor") c.worldInterceptor = value != 0;
			else if (key == "bWorldDeSoto") c.worldDeSoto = value != 0;
			else if (key == "bWorldMarineAPC") c.worldMarineAPC = value != 0;
			else if (key == "bWorldMotorChariot") c.worldMotorChariot = value != 0;
			else if (key == "bWorldKhanScramblers") c.worldKhanScramblers = value != 0;
			else if (key == "bWorldFighterJet") c.worldFighterJet = value != 0;
			else if (key == "bWorldCommonwealthTank") c.worldCommonwealthTank = value != 0;
			else if (key == "bWorldPershing") c.worldPershing = value != 0;
			else if (key == "bWorldWoodenCart188") c.worldWoodenCart188 = value != 0;
			else if (key == "bWorldWoodenCartGrub") c.worldWoodenCartGrub = value != 0;
			else if (key == "bWorldTrailerForlornHope") c.worldTrailerForlornHope = value != 0;
			else if (key == "bWorldTrailerCampGolf") c.worldTrailerCampGolf = value != 0;
			else if (key == "bWorldHovercraft") c.worldHovercraft = value != 0;
			else if (key == "bWorldTandem188") c.worldTandem188 = value != 0;
			else if (key == "bWorldFusionFlea") c.worldFusionFlea = value != 0;
			else if (key == "bWorldMountsOnly") c.worldMountsOnly = value != 0;
			else c.worldAlienCraft = value != 0;
			return true;
		}
		if (!vehicleSection && (key == "bWildHorses" || key == "bHorseMapMarker" || key == "bHorseGreetings" || key == "bRiderLanterns" || key == "bHorseLantern" || key == "bHorseSaddleGuns" || key == "bHorseSocialInteractions" || key == "bHorseAffinity" || key == "bHorseAffinityMilestones" || key == "bHorseAffinityReducedMotion" || key == "bHorseHoofDust" || key == "bHorseCoats" || key == "bHorseRecoverySounds" || key == "bHorseGaitLadder" || key == "bCrashMarker" || key == "bFlightPathMarker" || key == "bCourseMarker" || key == "bVehicleDeformation" || key == "bHorseFeedDrops" || key == "bWorldSites" || key == "bVendorJerryCans" || key == "bVendorCoolant" || key == "bCoolantLoot" || key == "bJerrycanLoot")) {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			if (key == "bHorseMapMarker") c.horseMapMarker = value != 0;
			else if (key == "bHorseFeedDrops") c.horseFeedDrops = value != 0;
			else if (key == "bWildHorses") c.wildHorses = value != 0;
			else if (key == "bWorldSites") c.worldSites = value != 0;
			else if (key == "bVendorJerryCans") c.vendorJerryCans = value != 0;
			else if (key == "bVendorCoolant") c.vendorCoolant = value != 0;
			else if (key == "bCoolantLoot") c.coolantLoot = value != 0;
			else if (key == "bJerrycanLoot") c.jerrycanLoot = value != 0;
			else if (key == "bCrashMarker") c.crashMarker = value != 0;
			else if (key == "bFlightPathMarker") c.flightPathMarker = value != 0;
			else if (key == "bCourseMarker") c.courseMarker = value != 0;
			else if (key == "bVehicleDeformation") c.vehicleDeformation = value != 0;
			else if (key == "bHorseGreetings") c.horseGreetings = value != 0;
			else if (key == "bRiderLanterns") c.riderLanterns = value != 0;
			else if (key == "bHorseLantern") c.horseLantern = value != 0;
			else if (key == "bHorseSaddleGuns") c.horseSaddleGuns = value != 0;
			else if (key == "bHorseSocialInteractions") c.horseSocialInteractions = value != 0;
			else if (key == "bHorseAffinity") c.horseAffinity = value != 0;
			else if (key == "bHorseAffinityMilestones") c.horseAffinityMilestones = value != 0;
			else if (key == "bHorseAffinityReducedMotion") c.horseAffinityReducedMotion = value != 0;
			else if (key == "bHorseHoofDust") c.horseHoofDust = value != 0;
			else if (key == "bHorseCoats") c.horseCoats = value != 0;
			else if (key == "bHorseGaitLadder") c.horseGaitLadder = value != 0;
			else c.horseRecoverySounds = value != 0;
			return true;
		}
		if (!vehicleSection && key == "fHorseAffinityGainMult") {
			float value;
			if (!ParseConfigFloat(val, value) || value < .25f || value > 2.f) return false;
			c.horseAffinityGain = value;
			return true;
		}
		if (!vehicleSection && key == "iHorseAffinityFeedback") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 2) return false;
			c.horseAffinityFeedback = value;
			return true;
		}
		if (!vehicleSection && (key == "fCoolantLootChance" || key == "fJerrycanLootChance")) {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 100) return false;
			if (key == "fCoolantLootChance") c.coolantLootChance = value;
			else c.jerrycanLootChance = value;
			return true;
		}
		if (!vehicleSection && key == "fFuelUse") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 200) return false;
			c.fuelUse = value;
			return true;
		}
		if (!vehicleSection && key == "fJerrycanValue") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 1000) return false;
			c.jerrycanValue = value;
			return true;
		}
		if (!vehicleSection && (key == "bAutoStoreParked" || key == "bFreeDelivery" || key == "bFreeCustomisation")) {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			if (key == "bAutoStoreParked") c.autoStoreParked = value != 0;
			else if (key == "bFreeDelivery") c.freeDelivery = value != 0;
			else c.freeCustomisation = value != 0;
			return true;
		}
		if (!vehicleSection && (key == "fDeliveryFeeMultiplier" || key == "fPriceMultiplier")) {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0.1f || value > 10.0f) return false;
			if (key == "fDeliveryFeeMultiplier") c.deliveryFeeMultiplier = value;
			else c.kitPriceMultiplier = value;
			return true;
		}
		if (!vehicleSection && key == "fHorseAffinityVolume") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 1) return false;
			c.horseAffinityVolume = value;
			return true;
		}
		if (!vehicleSection && (key == "fHorseWaterStepGain" || key == "fHorseSwimLoopGain" || key == "fHorseWetHoofSeconds")) {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > (key == "fHorseWetHoofSeconds" ? 120.0f : 2.0f)) return false;
			if (key == "fHorseWaterStepGain") c.horseWaterStepGain = value;
			else if (key == "fHorseSwimLoopGain") c.horseSwimLoopGain = value;
			else c.horseWetHoofSeconds = value;
			return true;
		}
		if (!vehicleSection && key == "fDeliveryMarkerSeconds") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 3600) return false;
			c.deliveryMarkerSeconds = value;
			return true;
		}
		if (!vehicleSection && key == "fLassoQuestBreakFreeSeconds") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0 || value > 3600) return false;
			c.lassoQuestBreakFreeSeconds = value;
			return true;
		}
		if (!vehicleSection && key == "fLassoBreakFreeSeconds") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 3600) return false;
			c.lassoBreakFreeSeconds = value;
			return true;
		}
		if (!vehicleSection && key == "fCrashMarkerRange") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 100000) return false;
			c.crashMarkerRange = value;
			return true;
		}
		if (!vehicleSection && key == "fCrashMarkerEdge") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 400) return false;
			c.crashMarkerEdge = value;
			return true;
		}
		if (!vehicleSection && (key == "fHorseDroppingsMinSeconds" || key == "fHorseDroppingsMaxSeconds")) {
			float value;
			if (!ParseConfigFloat(val, value) || value < 30 || value > 7200) return false;
			if (key == "fHorseDroppingsMinSeconds") c.horseDroppingsMinSeconds = value;
			else c.horseDroppingsMaxSeconds = value;
			return true;
		}
		if (!vehicleSection && key == "iSpeedUnits") {
			c.speedUnits = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "iRoadDashboardMode") {
			c.roadDashboardMode = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "iKeyConfigMenu") {
			c.keyConfigMenu = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "iPadConfigMenu") {
			UInt32 value;
			if (!ParseConfigUInt(val, 10, value) || value >= RideControls::kMenuChordCount) return false;
			c.padConfigMenu = value;
			return true;
		}
		if (!vehicleSection && key == "fMenuStickDeadzone") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0.05f || value > 0.95f) return false;
			c.menuStickDeadzone = value;
			return true;
		}
		if (!vehicleSection && key == "iKeyHorseWhistle") {
			c.keyHorseWhistle = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "iKeyCruise") {
			c.keyCruise = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "iKeyLandingGear") {
			c.keyLandingGear = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection) {
			UInt32 code = strtoul(val.c_str(), nullptr, 0);
			if (key == "iKeyWork") { c.keyWork = code; return true; }
			if (key == "iKeyThermal") { c.keyThermal = code; return true; }
			if (key == "iKeyPayload") { c.keyPayload = code; return true; }
			if (key == "iKeyTrimToggle") { c.keyTrimToggle = code; return true; }
			if (key == "iKeyTrimUp") { c.keyTrimUp = code; return true; }
			if (key == "iKeyTrimDown") { c.keyTrimDown = code; return true; }
			if (key == "iKeyTrimIn") { c.keyTrimIn = code; return true; }
			if (key == "iKeyTrimOut") { c.keyTrimOut = code; return true; }
			if (key == "iKeyTrimReset") { c.keyTrimReset = code; return true; }
		}
		if (key == "fNukeMinHeight") {
			float height;
			if (!ParseConfigFloat(val, height) || height < 0) return false;
			c.nukeMinHeight = height;
			return true;
		}
		if (!vehicleSection && key == "fMissileCameraChance") {
			float chance;
			if (!ParseConfigFloat(val, chance) || chance < 0 || chance > 1) return false;
			c.missileCameraChance = chance;
			return true;
		}
		if (key == "iVertibirdGun" || key == "iVertibirdPayload") {
			UInt32 value;
			bool gun = key == "iVertibirdGun";
			if (!ParseConfigUInt(val, 0, value) || value > (gun ? 1u : 2u)) return false;
			if (gun) c.vertibirdGun = value;
			else c.vertibirdPayload = value;
			return true;
		}
		if (!vehicleSection && key == "iCameraMotion") {
			c.cameraMotion = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "fPadLookDeadzone") {
			c.padLookDeadzone = (float)atof(val.c_str());
			return true;
		}
		if (!vehicleSection && key == "fPadLookRelease") {
			c.padLookRelease = (float)atof(val.c_str());
			return true;
		}
		if (!vehicleSection && key == "bRememberVehiclePOV") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.rememberVehiclePOV = value;
			return true;
		}
		if (!vehicleSection && key == "bCameraDirector") {
			c.cameraDirectorEnabled = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bCameraRoadShake") {
			c.cameraRoadShakeEnabled = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bCameraImpactEffects") {
			c.cameraImpactEffectsEnabled = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bCameraDynamicFov") {
			c.cameraDynamicFovEnabled = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bCameraRoll") {
			c.cameraRollEnabled = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bCameraJumpSlowmo") {
			c.cameraJumpSlowmoEnabled = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bStingers") { c.stingers = strtoul(val.c_str(), nullptr, 0); return true; }
		if (!vehicleSection && key == "bRidePopups") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.ridePopups = value;
			return true;
		}
		if (!vehicleSection && key == "bStuntXP") { c.stuntXP = strtoul(val.c_str(), nullptr, 0); return true; }
		if (!vehicleSection && key == "bDeckTrickBanners") {
			c.deckTrickBanners = strtoul(val.c_str(), nullptr, 0) != 0;
			return true;
		}
		if (!vehicleSection && key == "bVehicleDust") { c.vehicleDust = strtoul(val.c_str(), nullptr, 0); return true; }
		if (!vehicleSection && key == "bGlassRain") {
			c.glassRain = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "bSeatedPipBoyInstant") { c.seatedPipBoyInstant = strtoul(val.c_str(), nullptr, 0); return true; }
		if (!vehicleSection && key == "bFitShortDriver") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.fitShortDriver = value != 0;
			return true;
		}
		if (!vehicleSection && key == "bDrivingHeadingStrip") { c.drivingHeadingStrip = strtoul(val.c_str(), nullptr, 0); return true; }
		if (!vehicleSection && key == "bDrivingNativeCompass") {
			c.drivingNativeCompass = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!vehicleSection && key == "fStingerVolume") { c.stingerVolume = (float)atof(val.c_str()); return true; }
		if (!vehicleSection && key == "bRaceFlyby") { c.raceFlyby = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bBalanceSteering") {
			c.balanceSteering = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fBalanceSpeed") { c.balanceSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fBalanceFloor") { c.balanceFloor = (float)atof(val.c_str()); return true; }
		if (key == "bActionJump") { c.actionJump = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bActionWheelie") { c.actionWheelie = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fWheelieDeg") { c.wheelieMax = (float)atof(val.c_str()) * 0.0174533f; return true; }
		if (key == "fWheelieRiderPull") { c.wheelieRiderPull = (float)atof(val.c_str()); return true; }
		if (key == "fStoppieRiderPush") { c.stoppieRiderPush = (float)atof(val.c_str()); return true; }
		if (key == "fWheelieYank") { c.wheelieYank = (float)atof(val.c_str()); return true; }
		if (key == "sSndBump") { strncpy_s(c.sndBump, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndRailTick") { strncpy_s(c.sndRailTick, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndHardBump") { strncpy_s(c.sndHardBump, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndTyrePop") { strncpy_s(c.sndTyrePop, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndGlass") { strncpy_s(c.sndGlass, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndHeadlamp") { strncpy_s(c.sndHeadlamp, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBodyKnockFolder") { strncpy_s(c.sndBodyKnock, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndChassisCrashFolder") { strncpy_s(c.sndChassisCrash, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndHoodTear") { strncpy_s(c.sndHoodTear, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndDoorTear") { strncpy_s(c.sndDoorTear, val.c_str(), _TRUNCATE); return true; }
		if (key == "sAiTestRoute") { strncpy_s(c.aiTestRoute, val.c_str(), _TRUNCATE); return true; }
		if (key == "sAiDriverRef") { strncpy_s(c.aiDriverRef, val.c_str(), _TRUNCATE); return true; }
		if (key == "sChaseDriverRef") { strncpy_s(c.chaseDriverRef, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndLanding") { strncpy_s(c.sndLanding, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndJump") { strncpy_s(c.sndJump, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndCrash") { strncpy_s(c.sndCrash, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndRollHard") { strncpy_s(c.sndRollHard, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndRollSoft") { strncpy_s(c.sndRollSoft, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndSkidHard") { strncpy_s(c.sndSkidHard, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndSkidSoft") { strncpy_s(c.sndSkidSoft, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndPedal") { strncpy_s(c.sndPedal, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndFreewheel") { strncpy_s(c.sndFreewheel, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBrake") { strncpy_s(c.sndBrake, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndGrind") {
			strncpy_s(c.sndGrind, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "sSndGrindLand") {
			strncpy_s(c.sndGrindLand, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "sSndGrindExit") {
			strncpy_s(c.sndGrindExit, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "sSndHoverStrain") { strncpy_s(c.sndHoverStrain, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndGearTravel") { strncpy_s(c.sndGearTravel, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndGearLock") { strncpy_s(c.sndGearLock, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndGunLoop") { strncpy_s(c.sndGunLoop, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndGunShot") { strncpy_s(c.sndGunShot, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndTractorBeam") { strncpy_s(c.sndTractorBeam, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndAbduct") { strncpy_s(c.sndAbduct, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBoostStart") { strncpy_s(c.sndBoostStart, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBoostEnd") { strncpy_s(c.sndBoostEnd, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBoostLoop") { strncpy_s(c.sndBoostLoop, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBoostSpent") { strncpy_s(c.sndBoostSpent, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndBoostReady") { strncpy_s(c.sndBoostReady, val.c_str(), _TRUNCATE); return true; }
		if (!vehicleSection && key == "bEasyRoads") {
			c.easyRoads = atoi(val.c_str()) != 0;
			return true;
		}
		if (!vehicleSection && key == "iJumpAssist") { c.jumpAssist = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iHandlingPreset") { c.handlingPreset = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fTopSpeed") { c.topSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fReverseMax") { c.reverseMax = (float)atof(val.c_str()); return true; }
		if (key == "fBoatSideGrip") {
			c.boatSideGrip = (float)atof(val.c_str());
			return true;
		}
		if (key == "fBoatSlipRoll") {
			c.boatSlipRoll = (float)atof(val.c_str());
			return true;
		}
		if (key == "fBoatCushion") {
			c.boatCushion = (float)atof(val.c_str());
			return true;
		}
		if (key == "fBoatCushionHeight") {
			c.boatCushionHeight = (float)atof(val.c_str());
			return true;
		}
		if (key == "bBoatAirFan") {
			c.boatAirFan = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fBoatSpray") {
			c.boatSpray = (float)atof(val.c_str());
			return true;
		}
		if (key == "fAnimSpeedBase") { c.animSpeedBase = (float)atof(val.c_str()); return true; }
		if (key == "fWheelSteerScale") { c.wheelSteerScale = (float)atof(val.c_str()); return true; }
		if (key == "iKeyHandbrake") { c.keyHandbrake = strtoul(val.c_str(), nullptr, 0); return true; }
		if (!vehicleSection && (key == "iKeyAirLeanForward" || key == "iKeyAirLeanBack")) {
			UInt32 code;
			if (!ParseConfigUInt(val, 0, code) || code > 255) return false;
			if (key == "iKeyAirLeanForward") c.keyAirLeanForward = code;
			else c.keyAirLeanBack = code;
			return true;
		}
		if (key == "iKeyBoost") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 255) return false;
			c.keyBoost = value;
			return true;
		}
		if (key == "fGripSoft") { c.gripSoft = (float)atof(val.c_str()); return true; }
		if (key == "fGripHard") { c.gripHard = (float)atof(val.c_str()); return true; }
		if (key == "fGripMetal") { c.gripMetal = (float)atof(val.c_str()); return true; }
		if (key == "fGripWood") { c.gripWood = (float)atof(val.c_str()); return true; }
		if (key == "fLateralGripScale") { c.lateralGripScale = (float)atof(val.c_str()); return true; }
		if (key == "bSndRoll") {
			UInt32 value = strtoul(val.c_str(), nullptr, 0);
			if (vehicleSection) c.sndRollCap = value; else c.sndRoll = value;
			return true;
		}
		if (key == "bSndPitch") {
			UInt32 value = strtoul(val.c_str(), nullptr, 0);
			if (vehicleSection) c.sndPitchCap = value; else c.sndPitch = value;
			return true;
		}
		if (key == "bSndIdle") {
			UInt32 value = strtoul(val.c_str(), nullptr, 0);
			if (vehicleSection) c.sndIdleCap = value; else c.sndIdle = value;
			return true;
		}
		if (key == "bHasSndRoll") { c.sndRollCap = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bHasSndPitch") { c.sndPitchCap = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bHasSndIdle") { c.sndIdleCap = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fSpeedFov") { c.speedFov = (float)atof(val.c_str()); return true; }
		if (key == "fCamAccelStretch") { c.camAccelStretch = (float)atof(val.c_str()); return true; }
		if (key == "fCamBrakeDive") { c.camBrakeDive = (float)atof(val.c_str()); return true; }
		if (key == "fCamSpeedShake") { c.camSpeedShake = (float)atof(val.c_str()); return true; }
		if (key == "fCamRoadShake") {
			c.camRoadShake = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamSurgeFov") { c.camSurgeFov = (float)atof(val.c_str()); return true; }
		if (key == "fCamSwingSpeed") { c.camSwingSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fCamLookCorner") { c.camLookCorner = (float)atof(val.c_str()); return true; }
		if (key == "fCamRollSteer") { c.camRollSteer = (float)atof(val.c_str()); return true; }
		if (key == "fCamRollBank") { c.camRollBank = (float)atof(val.c_str()); return true; }
		if (key == "fCamRollMax") { c.camRollMax = (float)atof(val.c_str()); return true; }
		if (key == "bCamDirector") { c.camDirector = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "fCamDirectorMaxDist") { c.camDirectorMaxDist = (float)atof(val.c_str()); return true; }
		if (key == "fCamDirectorOrbit") { c.camDirectorOrbit = (float)atof(val.c_str()); return true; }
		if (key == "fSlowmoJump") { c.slowmoJump = (float)atof(val.c_str()); return true; }
		if (key == "fSlowmoMinAir") { c.slowmoMinAir = (float)atof(val.c_str()); return true; }
		if (key == "fSlowmoMaxTime") { c.slowmoMaxTime = (float)atof(val.c_str()); return true; }
		if (key == "fSlowmoMinVz") { c.slowmoMinVz = (float)atof(val.c_str()); return true; }
		if (key == "fSlowmoMinFlight") { c.slowmoMinFlight = (float)atof(val.c_str()); return true; }
		if (key == "iSlowmoTiming") { c.slowmoTiming = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fImpactBlur") { c.impactBlur = (float)atof(val.c_str()); return true; }
		if (key == "fTakeControlMassMax") { c.takeControlMassMax = (float)atof(val.c_str()); return true; }
		if (key == "fTakeControlSpeedMax") {
			c.takeControlSpeedMax = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCoastMaxSeconds") {
			c.coastMaxSeconds = (float)atof(val.c_str());
			return true;
		}
		if (key == "fWalkerPushRate") {
			c.walkerPushRate = (float)atof(val.c_str());
			return true;
		}
		if (key == "fWalkerPushFullMass") {
			c.walkerPushFullMass = (float)atof(val.c_str());
			return true;
		}
		if (key == "fWalkerPushStopMass") {
			c.walkerPushStopMass = (float)atof(val.c_str());
			return true;
		}
		if (key == "bDamageFx") { c.damageFx = atoi(val.c_str()) != 0; return true; }
		if (key == "fSeatZOffset") { c.seatZOffset = (float)atof(val.c_str()); return true; }
		if (key == "fSeatFwdOffset") { c.seatFwdOffset = (float)atof(val.c_str()); return true; }
		if (key == "fExitSideOffset") { c.exitSideOffset = (float)atof(val.c_str()); return true; }
		if (key == "fCargoLimit") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0) return false;
			c.cargoLimit = value;
			return true;
		}
		if (key == "iNumCompanions") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > kPassengerCapacity) return false;
			c.numCompanions = value;
			return true;
		}
		if (key.size() > 10 && !key.compare(1, 9, "Passenger"))
			return ApplyPassengerKey(c, key, val, recognized);
		if (!vehicleSection && key == "sFloatingPassengerSkeletons") {
			if (val.size() >= sizeof(c.floatingPassengerSkeletons)) return false;
			strncpy_s(c.floatingPassengerSkeletons, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "fFloatingPassengerZOffset") {
			float value;
			if (!ParseConfigFloat(val, value) || fabsf(value) > 1000.0f) return false;
			c.floatingPassengerZOffset = value;
			return true;
		}
		if (key == "fRunOverMinSpeed") { c.runOverMinSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fRunOverDamageMinSpeed") { c.runOverDamageMinSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fRunOverDamageMult") { c.runOverDamageMult = (float)atof(val.c_str()); return true; }
		if (key == "fRunOverForcePerMS") {
			c.runOverForcePerMS = (float)atof(val.c_str());
			return true;
		}
		if (key == "fRunOverCooldown") { c.runOverCooldown = (float)atof(val.c_str()); return true; }
		if (key == "bRunOverInteraction") { c.runOverInteraction = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "bPedestrianAvoidance") { c.pedestrianAvoidance = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "iPedestrianAvoidanceMaxActive") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || !value || value > PedestrianAvoidancePolicy::kCapacity) return false;
			c.pedestrianAvoidanceMaxActive = value;
			return true;
		}
		if (key == "fPedestrianScareDistance") {
			float distance;
			if (!ParseConfigFloat(val, distance) || distance <= 0 || distance > PedestrianAvoidancePolicy::kMaxScareDistance) return false;
			c.pedestrianScareDistance = distance;
			return true;
		}
		if (key == "fCrashMinSpeed") { c.crashMinSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fCrashDamageMult") { c.crashDamageMult = (float)atof(val.c_str()); return true; }
		if (key == "iKeySpawn") { c.keySpawn = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iKeyHorn") { c.keyHorn = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bHornNPCReactions") { c.hornNpcReactions = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "fHornNPCReactionRadius") { c.hornNpcReactionRadius = (float)atof(val.c_str()); return true; }
		if (key == "fHornNPCReactionCooldown") { c.hornNpcReactionCooldown = (float)atof(val.c_str()); return true; }
		if (key == "iKeyLights") { c.keyLights = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bAutoHeadlights") { c.autoHeadlights = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "iKeyRadioToggle") { c.keyRadioToggle = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iKeyRadioNext") { c.keyRadioNext = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iKeyLookBack") { c.keyLookBack = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iKeyIgnition") { c.keyIgnition = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fJumpVelocity") { c.jumpVelocity = (float)atof(val.c_str()); return true; }
		if (key == "fAirGravity") {
			c.airGravity = (float)atof(val.c_str());
			return true;
		}
		if (key == "fBodyRestitution") { c.bodyRestitution = (float)atof(val.c_str()); return true; }
		if (key == "fIdleRock") { c.idleRock = (float)atof(val.c_str()); return true; }
		if (key == "fSpeedWobble") { c.speedWobble = (float)atof(val.c_str()); return true; }
		if (key == "iKeyReset" || key == "iKeyFlip") { c.keyReset = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bDynamicsTrace") { c.dynamicsTrace = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fDynamicsTraceHz") { c.dynamicsTraceHz = (float)atof(val.c_str()); return true; }
		if (key == "bBrakeGlow") { c.brakeGlow = atoi(val.c_str()) != 0; return true; }
		if (key == "fBrakeGlowPreview") { c.brakeGlowPreview = (float)atof(val.c_str()); return true; }
		if (key == "fSeat1stFwd") { c.seat1stFwd = (float)atof(val.c_str()); return true; }
		if (key == "fSeat1stZ") { c.seat1stZ = (float)atof(val.c_str()); return true; }
		if (key == "fSeat1stCameraZOffset") { c.seat1stCameraZOffset = (float)atof(val.c_str()); return true; }
		if (key == "fPeriscopeX") { c.periscopeX = (float)atof(val.c_str()); return true; }
		if (key == "fPeriscopeY") { c.periscopeY = (float)atof(val.c_str()); return true; }
		if (key == "fPeriscopeZ") { c.periscopeZ = (float)atof(val.c_str()); return true; }
		if (key == "fPeriscopeArc") { c.periscopeArc = (float)atof(val.c_str()); return true; }
		if (key == "fPeriscopeUp") { c.periscopeUp = (float)atof(val.c_str()); return true; }
		if (key == "fPeriscopeDown") { c.periscopeDown = (float)atof(val.c_str()); return true; }
		if (key == "fGunSightX") { c.gunSightX = (float)atof(val.c_str()); return true; }
		if (key == "fGunSightY") { c.gunSightY = (float)atof(val.c_str()); return true; }
		if (key == "fGunSightZ") { c.gunSightZ = (float)atof(val.c_str()); return true; }
		if (key == "sPrompt") { strncpy_s(c.promptText, val.c_str(), _TRUNCATE); return true; }
		if (key == "sClass") { strncpy_s(c.rideClass, val.c_str(), _TRUNCATE); return true; }
		if (key == "sTagline") { strncpy_s(c.tagline, val.c_str(), _TRUNCATE); return true; }
		if (vehicleSection && key == "sTrafficGroup") { strncpy_s(c.trafficGroup, val.c_str(), _TRUNCATE); return true; }
		if (vehicleSection && key == "sRouteClass") {
			c.routeClass = RouteAccess::ClassOf(val);
			return true;
		}
		if (key == "sAudioProfile") { strncpy_s(c.audioProfile, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndDoorEnter") { strncpy_s(c.sndDoorEnter, val.c_str(), _TRUNCATE); return true; }
		if (key == "fSndDoorEnterGain") { c.sndDoorEnterGain = (float)atof(val.c_str()); return true; }
		if (key == "sSndDoorExit") { strncpy_s(c.sndDoorExit, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndDoorLayer") { strncpy_s(c.sndDoorLayer, val.c_str(), _TRUNCATE); return true; }
		if (key == "sHudStyle") { strncpy_s(c.hudStyle, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndIgnition") { strncpy_s(c.sndIgnition, val.c_str(), _TRUNCATE); return true; }
		if (key == "bIgnitionOverridesProfile") { c.ignitionOverridesProfile = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "sSndDisengage") { strncpy_s(c.sndDisengage, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndClutch") { strncpy_s(c.sndClutch, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndHorn") { strncpy_s(c.sndHorn, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndHornLoop") { strncpy_s(c.sndHornLoop, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndRepulsor") { strncpy_s(c.sndRepulsor, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndSirenLoop") { strncpy_s(c.sndSirenLoop, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndTurretGun") { strncpy_s(c.sndTurretGun, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndTurretReload") { strncpy_s(c.sndTurretReload, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndTurretTraverse") { strncpy_s(c.sndTurretTraverse, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndLightsOn") { strncpy_s(c.sndLightsOn, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndLightsOff") { strncpy_s(c.sndLightsOff, val.c_str(), _TRUNCATE); return true; }
		if (key == "sSndSuspensionFolder") { strncpy_s(c.sndSuspension, val.c_str(), _TRUNCATE); return true; }
		if (key == "bProfileAudio") { c.profileAudio = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bProfileExhaust") { c.profileExhaust = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iGears") { c.gears = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bDirectDrive") { c.directDrive = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fFinalDrive") { c.finalDrive = (float)atof(val.c_str()); return true; }
		if (key == "fGearRatio1") { c.gearRatio[0] = (float)atof(val.c_str()); return true; }
		if (key == "fGearRatio2") { c.gearRatio[1] = (float)atof(val.c_str()); return true; }
		if (key == "fGearRatio3") { c.gearRatio[2] = (float)atof(val.c_str()); return true; }
		if (key == "fGearRatio4") { c.gearRatio[3] = (float)atof(val.c_str()); return true; }
		if (key == "fGearRatio5") { c.gearRatio[4] = (float)atof(val.c_str()); return true; }
		if (key == "fGearRatio6") { c.gearRatio[5] = (float)atof(val.c_str()); return true; }
		if (key == "fReverseRatio") { c.reverseRatio = (float)atof(val.c_str()); return true; }
		if (key == "fEngineIdleRPM") { c.engineIdleRPM = (float)atof(val.c_str()); return true; }
		if (key == "fEngineRedlineRPM") { c.engineRedlineRPM = (float)atof(val.c_str()); return true; }
		if (key == "fShiftUpLightRPM") { c.shiftUpLightRPM = (float)atof(val.c_str()); return true; }
		if (key == "fShiftUpFullRPM") { c.shiftUpFullRPM = (float)atof(val.c_str()); return true; }
		if (key == "fShiftDownRPM") { c.shiftDownRPM = (float)atof(val.c_str()); return true; }
		if (key == "fShiftUpTime") { c.shiftUpTime = (float)atof(val.c_str()); return true; }
		if (key == "fShiftDownTime") { c.shiftDownTime = (float)atof(val.c_str()); return true; }
		if (key == "fShiftCooldown") { c.shiftCooldown = (float)atof(val.c_str()); return true; }
		if (key == "fLimiterShiftDwell") { c.limiterShiftDwell = (float)atof(val.c_str()); return true; }
		if (key == "fReverseGovernorGain") { c.reverseGovernorGain = (float)atof(val.c_str()); return true; }
		if (key == "fPower") { c.power = (float)atof(val.c_str()); return true; }
		if (key == "fBoostPower") { c.boostPower = (float)atof(val.c_str()); return true; }
		if (key == "bBoost") { c.boostOn = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fBoostRatioCap") { c.boostRatioCap = (float)atof(val.c_str()); return true; }
		if (key == "fBoostDrain") { c.boostDrain = (float)atof(val.c_str()); return true; }
		if (key == "fBoostRecharge") { c.boostRecharge = (float)atof(val.c_str()); return true; }
		if (key == "fBoostResume") { c.boostResume = (float)atof(val.c_str()); return true; }
		if (key == "fBoostFov") { c.boostFov = (float)atof(val.c_str()); return true; }
		if (key == "fBoostShake") { c.boostShake = (float)atof(val.c_str()); return true; }
		if (key == "fBoostBlur") { c.boostBlur = (float)atof(val.c_str()); return true; }
		if (key == "bFlightHud") { c.flightHud = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bNodeWheels") { c.nodeWheels = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bAnimatedDoors") { c.animatedDoors = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "sDoorLeftID") { c.doorLeftLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sDoorRightID") { c.doorRightLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "fDoorHealth") { c.doorHealth = (float)atof(val.c_str()); return true; }
		if (key == "bCreatureAnims") { c.creatureAnims = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bLivingMount") { c.livingMount = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bHorseAppearance") { c.horseAppearance = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bHorseTacklessDefault") { c.horseTacklessDefault = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bMountRiderAnim") { c.mountRiderAnim = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bMountContinuousCanter") { c.mountContinuousCanter = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountLife") { c.mountLife = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountGhoul") {
			c.mountGhoul = atoi(val.c_str()) != 0;
			return true;
		}
		if (key == "sMountVoice") {
			strncpy_s(c.mountVoice, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "bMountOwnVoice") {
			c.mountOwnVoice = atoi(val.c_str()) != 0;
			return true;
		}
		if (key == "sMountNoun") {
			strncpy_s(c.mountNoun, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "sMountHornClip") {
			strncpy_s(c.mountHornClip, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "fMountHornSeconds") {
			c.mountHornSeconds = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMountHornStrikeAt") {
			c.mountHornStrikeAt = (float)atof(val.c_str());
			return true;
		}
		if (key == "sMountHornRunClip") {
			strncpy_s(c.mountHornRunClip, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "fMountHornRunSeconds") {
			c.mountHornRunSeconds = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMountHornRunStrikeAt") {
			c.mountHornRunStrikeAt = (float)atof(val.c_str());
			return true;
		}
		if (key == "bMountHornStrikeFront") {
			c.mountHornStrikeFront = atoi(val.c_str()) != 0;
			return true;
		}
		if (key == "sMountHornLabel") {
			strncpy_s(c.mountHornLabel, val.c_str(), _TRUNCATE);
			return true;
		}
		if (key == "bMountRiderInertia") { c.mountRiderInertia = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountSlopeAlignment") { c.mountSlopeAlignment = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "sMountNode") { strncpy_s(c.mountNode, val.c_str(), _TRUNCATE); return true; }
		if (key == "fMountVisualYaw") { c.mountVisualYaw = (float)atof(val.c_str()); return true; }
		if (key == "fMountRiderYaw") { c.mountRiderYaw = (float)atof(val.c_str()); return true; }
		if (key == "fMountStandSide") {
			c.mountStandSide = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMountStandDown") {
			c.mountStandDown = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMountStowBack") {
			c.mountStowBack = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMountStowUp") {
			c.mountStowUp = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMountRamMass") {
			c.mountRamMass = (float)atof(val.c_str());
			return true;
		}
		if (key == "bMountLowSeat") { c.mountLowSeat = atoi(val.c_str()) != 0; return true; }
		if (key == "fMountRiderTilt") { c.mountRiderTilt = (float)atof(val.c_str()); return true; }
		if (key == "fMountAccel") { c.mountAccel = (float)atof(val.c_str()); return true; }
		if (key == "fMountTurnRate") { c.mountTurnRate = (float)atof(val.c_str()); return true; }
		if (key == "fMountRunAnimSpeed") { c.mountRunAnimSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fMountRunThreshold") { c.mountRunThreshold = (float)atof(val.c_str()); return true; }
		if (key == "fMountSprintAnimSpeed") { c.mountSprintAnimSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fMountSprintThreshold") { c.mountSprintThreshold = (float)atof(val.c_str()); return true; }
		if (key == "fMountCanterAnimSpeed") { c.mountCanterAnimSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fMountCanterThreshold") { c.mountCanterThreshold = (float)atof(val.c_str()); return true; }
		if (key == "fMountGallopAnimSpeed") { c.mountGallopAnimSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fMountGallopThreshold") { c.mountGallopThreshold = (float)atof(val.c_str()); return true; }
		if (key == "fMountPivotRate") { c.mountPivotRate = (float)atof(val.c_str()); return true; }
		if (key == "fMountTurnAttack") { c.mountTurnAttack = (float)atof(val.c_str()); return true; }
		if (key == "fMountTurnRelease") { c.mountTurnRelease = (float)atof(val.c_str()); return true; }
		if (key == "fMountGallopTurnScale") { c.mountGallopTurnScale = (float)atof(val.c_str()); return true; }
		if (key == "fMountTurnClipEnter") { c.mountTurnClipEnter = (float)atof(val.c_str()); return true; }
		if (key == "fMountTurnClipExit") { c.mountTurnClipExit = (float)atof(val.c_str()); return true; }
		if (key == "bMountStamina") { c.mountStamina = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fMountStaminaDrainLow") { c.mountStaminaDrainLow = (float)atof(val.c_str()); return true; }
		if (key == "fMountStaminaDrainHigh") { c.mountStaminaDrainHigh = (float)atof(val.c_str()); return true; }
		if (key == "fMountStaminaRegenIdle") { c.mountStaminaRegenIdle = (float)atof(val.c_str()); return true; }
		if (key == "fMountStaminaRegenMoving") { c.mountStaminaRegenMoving = (float)atof(val.c_str()); return true; }
		if (key == "fMountStaminaRegenDelay") { c.mountStaminaRegenDelay = (float)atof(val.c_str()); return true; }
		if (key == "fMountStaminaResume") { c.mountStaminaResume = (float)atof(val.c_str()); return true; }
		if (key == "bMountRiderPhaseCarry") { c.mountRiderPhaseCarry = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountViewSteer") { c.mountViewSteer = atoi(val.c_str()) != 0; return true; }
		if (key == "fMountViewSteerCone") { c.mountViewSteerCone = (float)atof(val.c_str()); return true; }
		if (key == "bMountTransitions") { c.mountTransitions = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountFallClips") { c.mountFallClips = atoi(val.c_str()) != 0; return true; }
		if (key == "fMountMeleeReachMult") { c.mountMeleeReachMult = (float)atof(val.c_str()); return true; }
		if (key == "fMountKickDamage") { c.mountKickDamage = (float)atof(val.c_str()); return true; }
		if (key == "fMountSwimSpeed") { c.mountSwimSpeed = (float)atof(val.c_str()); return true; }
		if (key == "bMountBlockedResponse") { c.mountBlockedResponse = atoi(val.c_str()) != 0; return true; }
		if (key == "fMountBlockedSeconds") { c.mountBlockedSeconds = (float)atof(val.c_str()); return true; }
		if (key == "fMountBlockedCooldown") { c.mountBlockedCooldown = (float)atof(val.c_str()); return true; }
		if (key == "bMountSurfaceJumpSounds") { c.mountSurfaceJumpSounds = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountSwimSprint") { c.mountSwimSprint = atoi(val.c_str()) != 0; return true; }
		if (key == "fMountSwimSprintMult") { c.mountSwimSprintMult = (float)atof(val.c_str()); return true; }
		if (key == "fMountSwimStaminaDrain") { c.mountSwimStaminaDrain = (float)atof(val.c_str()); return true; }
		if (key == "bMountMeleeBuffer") { c.mountMeleeBuffer = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountRearJump") { c.mountRearJump = atoi(val.c_str()) != 0; return true; }
		if (key == "fMountRearJumpHeightMult") { c.mountRearJumpHeightMult = (float)atof(val.c_str()); return true; }
		if (key == "fMountMeleeConeDegrees") { c.mountMeleeCone = (float)atof(val.c_str()); return true; }
		if (key == "bBicycle") { c.bicycle = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bMotorcycle") { c.motorcycle = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iHeadlamps") {
			c.headlamps = strtol(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fDabEnterSpeed" || key == "fDabExitSpeed" || key == "fDabPivot" || key == "fDabFootOut"
			|| key == "fDabLegOutSpeed" || key == "fDabGrip") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0) return false;
			if (key == "fDabPivot" && value > 1) return false;
			if (key == "fDabFootOut" && value > 40) return false;
			if (key == "fDabGrip" && value > 0.5f) return false;
			if (key == "fDabEnterSpeed") c.dabEnterSpeed = value;
			else if (key == "fDabExitSpeed") c.dabExitSpeed = value;
			else if (key == "fDabPivot") c.dabPivot = value;
			else if (key == "fDabFootOut") c.dabFootOut = value;
			else if (key == "fDabLegOutSpeed") c.dabLegOutSpeed = value;
			else c.dabGrip = value;
			return true;
		}
		if (key == "bHotPipe") {
			c.hotPipe = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fHotPipeHeatTime") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 1 || value > 600) return false;
			c.hotPipeHeatTime = value;
			return true;
		}
		if (key == "bKickstart") {
			c.kickstart = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fKickstartStall") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 5) return false;
			c.kickstartStall = value;
			return true;
		}
		if (key == "bPaddleReverse") {
			c.paddleReverse = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fPaddleSpeed" || key == "fPaddleAccel") {
			float value;
			if (!ParseConfigFloat(val, value) || value < (key == "fPaddleSpeed" ? 0.3f : 0.2f) || value > 5) return false;
			if (key == "fPaddleSpeed") c.paddleSpeed = value;
			else c.paddleAccel = value;
			return true;
		}
		if (key == "fRoost") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 3) return false;
			c.roost = value;
			return true;
		}
		if (key == "bWhip") {
			c.whip = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "bHumanPowered") { c.humanPowered = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bNukeBay") { c.nukeBay = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "iNukeCapacity") {
			UInt32 capacity;
			if (!ParseConfigUInt(val, 0, capacity) || capacity > 12) return false;
			c.nukeCapacity = capacity;
			return true;
		}
		if (key == "bNoPowerArmor") { c.noPowerArmor = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "fLoadFree") { c.loadFree = (float)atof(val.c_str()); return true; }
		if (key == "fCartFree") { c.cartFree = (float)atof(val.c_str()); return true; }
		if (key == "fCartStall") { c.cartStall = (float)atof(val.c_str()); return true; }
		if (key == "fMaxRiderLoad") { c.maxRiderLoad = (float)atof(val.c_str()); return true; }
		if (key == "fLoadSpeedLoss") { c.loadSpeedLoss = (float)atof(val.c_str()); return true; }
		if (key == "fLoadHandlingLoss") { c.loadHandlingLoss = (float)atof(val.c_str()); return true; }
		if (key == "fDriveLegs") { c.driveLegs = (float)atof(val.c_str()); return true; }
		if (key == "fDriveArms") { c.driveArms = (float)atof(val.c_str()); return true; }
		if (key == "fSteerArms") { c.steerArms = (float)atof(val.c_str()); return true; }
		if (key == "fMountLegs") { c.mountLegs = (float)atof(val.c_str()); return true; }
		if (key == "fLoadReference") { c.loadReference = (float)atof(val.c_str()); return true; }
		if (key == "fMinRideDrive") { c.minRideDrive = (float)atof(val.c_str()); return true; }
		if (key == "fLoadNoticeLoss") { c.loadNoticeLoss = (float)atof(val.c_str()); return true; }
		if (key == "fCarLoadSpeedLoss") { c.carLoadSpeedLoss = (float)atof(val.c_str()); return true; }
		if (key == "fCarLoadSpeedLossMax") { c.carLoadSpeedLossMax = (float)atof(val.c_str()); return true; }
		if (key == "bRiderLoad") { c.riderLoad = atoi(val.c_str()) != 0; return true; }
		if (key == "bRiderLimbs") { c.riderLimbs = atoi(val.c_str()) != 0; return true; }
		if (key == "bHasRadio") { c.hasRadio = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bRepulsor") { c.repulsor = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fRepulsorRadius") { c.repulsorRadius = (float)atof(val.c_str()); return true; }
		if (key == "fRepulsorForce") { c.repulsorForce = (float)atof(val.c_str()); return true; }
		if (key == "fRepulsorCooldown") { c.repulsorCooldown = (float)atof(val.c_str()); return true; }
		if (key == "bSiren") { c.siren = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bRiderProxy") { c.riderProxy = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bRiderViewModel") { c.riderViewModel = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bSteadyRider") {
			c.steadyRider = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "bSteadyCamera") {
			c.steadyCamera = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "sSteadyRiderRides") return SteadyRides::Parse(val, c.steadyRiderRides);
		if (key == "sSteadyCameraRides") return SteadyRides::Parse(val, c.steadyCameraRides);
		if (key == "bCamMountBehind") {
			c.camMountBehind = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "bCamExitKeepsLook") {
			c.camExitKeepsLook = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "bRigidDeck") { c.rigidDeck = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bTandemRear") { c.tandemRear = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "iRolloverSupportHull") { c.rolloverSupportHull = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "sRiderIdleID") { c.riderIdleLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sBodyIdleID") { c.bodyIdleLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sBodyIdleLeftID") { c.bodyIdleLeftLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sBodyIdleRightID") { c.bodyIdleRightLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sDriverIdleID") { c.driverIdleLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sDriverIdleLeftID") {
			c.driverIdleLeftLow = strtoul(val.c_str(), nullptr, 16);
			return true;
		}
		if (key == "sDriverIdleRightID") {
			c.driverIdleRightLow = strtoul(val.c_str(), nullptr, 16);
			return true;
		}
		if (key == "fHelmTurn") {
			c.helmTurn = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCrankRatio") { c.crankRatio = (float)atof(val.c_str()); return true; }
		if (key == "fRiderFwdOffset") { c.riderFwdOffset = (float)atof(val.c_str()); return true; }
		if (key == "fRiderSideOffset") { c.riderSideOffset = (float)atof(val.c_str()); return true; }
		if (key == "fRiderZOffset") { c.riderZOffset = (float)atof(val.c_str()); return true; }
		if (key == "fFuelCap") { c.fuelCap = (float)atof(val.c_str()); return true; }
		if (key == "fFuelBase") { c.fuelBase = (float)atof(val.c_str()); return true; }
		if (key == "bFuel") { c.fuelOn = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bFuelCells") { c.fuelCells = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bReactorCoolant") { c.reactorCoolant = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bFlamerFuel") {
			c.flamerFuel = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fRamDPS") { c.ramDPS = (float)atof(val.c_str()); return true; }
		if (key == "fRecoveryCooldown") { c.recoveryCooldown = (float)atof(val.c_str()); return true; }
		if (key == "fMass") { c.mass = (float)atof(val.c_str()); return true; }
		if (key == "fWallFriction") { c.wallFriction = (float)atof(val.c_str()); return true; }
		if (key == "fWallSpeedRetain") { c.wallSpeedRetain = (float)atof(val.c_str()); return true; }
		if (key == "fHoverHopHangTime" || key == "fHoverObstacleSpeed") {
			float value;
			bool hang = key == "fHoverHopHangTime";
			if (!ParseConfigFloat(val, value) || value < (hang ? 0.0f : .5f)
				|| value > (hang ? 1.5f : 1.0f)) return false;
			(hang ? c.hoverHopHangTime : c.hoverObstacleSpeed) = value;
			return true;
		}
		if (key == "fHoverDodgeDistance" || key == "fHoverDodgeCooldown") {
			float value;
			bool distance = key == "fHoverDodgeDistance";
			if (!ParseConfigFloat(val, value)
				|| value < (distance ? HoverBikeDodge::kMinDistance : HoverBikeDodge::kMinCooldown)
				|| value > (distance ? HoverBikeDodge::kMaxDistance : HoverBikeDodge::kMaxCooldown)) return false;
			(distance ? c.hoverDodgeDistance : c.hoverDodgeCooldown) = value;
			return true;
		}
		if (key == "fAscendMax") { c.ascendMax = (float)atof(val.c_str()); return true; }
		if (key == "bAscendHold") { c.ascendHold = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "bParachuteSupply") { c.parachuteSupply = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "bFlightAvoidance") { c.flightAvoidance = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "iFlightSupportChild") {
			long child = strtol(val.c_str(), nullptr, 0);
			if (child < -1 || child > 15) return false;
			c.flightSupportChild = (SInt32)child;
			return true;
		}
		if (key == "fCrashDetonateSpeed") { c.crashDetonateSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fDynamicsFrontDistance") { c.dynamicsFrontDistance = (float)atof(val.c_str()); return true; }
		if (key == "fDynamicsRearDistance") { c.dynamicsRearDistance = (float)atof(val.c_str()); return true; }
		if (key == "fDynamicsHalfTrack") { c.dynamicsHalfTrack = (float)atof(val.c_str()); return true; }
		if (key == "fSuspensionHalfTrackF") { c.suspensionHalfTrackF = (float)atof(val.c_str()); return true; }
		if (key == "fSuspensionHalfTrackR") { c.suspensionHalfTrackR = (float)atof(val.c_str()); return true; }
		if (key == "fDynamicsCGHeight") { c.dynamicsCGHeight = (float)atof(val.c_str()); return true; }
		if (key == "fDynamicsInertiaScale") { c.dynamicsInertiaScale = (float)atof(val.c_str()); return true; }
		if (key == "fSuspensionLoadBlend") { c.suspensionLoadBlend = (float)atof(val.c_str()); return true; }
		if (key == "bConservePartialTireLoad") { c.conservePartialTireLoad = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bPartialSupportRecovery") { c.partialSupportRecovery = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fEngineTorque") { c.engineTorque = (float)atof(val.c_str()); return true; }
		if (key == "fEngineInertia") return vehicleSection && ParseEngineInertia(val, c.engineInertia);
		if (key == "fBrakeTorque") { c.brakeTorque = (float)atof(val.c_str()); return true; }
		if (key == "fHandbrakeLock") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0 || value > 3) return false;
			c.handbrakeLock = value; return true;
		}
		if (key == "fCoastBrakeSpeed") { c.coastBrakeSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fCoastBrakeGain") { c.coastBrakeGain = (float)atof(val.c_str()); return true; }
		if (key == "MaxForceXPrime") { c.maxForceX = (float)atof(val.c_str()); return true; }
		if (key == "MaxForceYPrime") { c.maxForceY = (float)atof(val.c_str()); return true; }
		if (key == "fRackInputRate") { c.rackInputRate = (float)atof(val.c_str()); return true; }
		if (key == "fRackCenterRate") { c.rackCenterRate = (float)atof(val.c_str()); return true; }
		if (key == "fSteerLateralG") { c.steerLateralG = (float)atof(val.c_str()); return true; }
		if (key == "fSteerHighSpeedG") { c.steerHighSpeedG = (float)atof(val.c_str()); return true; }
		if (key == "fSteerBlendStart") { c.steerBlendStart = (float)atof(val.c_str()); return true; }
		if (key == "fSteerBlendEnd") { c.steerBlendEnd = (float)atof(val.c_str()); return true; }
		if (key == "fSteerHighSpeedRate") { c.steerHighSpeedRate = (float)atof(val.c_str()); return true; }
		if (key == "SteerMax") { c.steerMax = (float)atof(val.c_str()); return true; }
		if (key == "SteerMin") { c.steerMin = (float)atof(val.c_str()); return true; }
		if (key == "fRiderBalanceLimitG") { c.riderBalanceLimitG = (float)atof(val.c_str()); return true; }
		if (key == "fRiderBalanceHoldTime") { c.riderBalanceHoldTime = (float)atof(val.c_str()); return true; }
		if (key == "fRiderBalanceMinSpeed") { c.riderBalanceMinSpeed = (float)atof(val.c_str()); return true; }
		if (key == "bDifferentialSteering") { c.differentialSteering = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fTireLongitudinalStiffness") { c.tireLongitudinalStiffness = (float)atof(val.c_str()); return true; }
		if (key == "fWheelInertia") { c.wheelInertia = (float)atof(val.c_str()); return true; }
		if (key == "fTireLowSpeedStiffness") { c.tireLowSpeedStiffness = (float)atof(val.c_str()); return true; }
		if (key == "fDifferentialRearCasterSpeed") { c.differentialRearCasterSpeed = (float)atof(val.c_str()); return true; }
		if (key == "bTracked") { c.tracked = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fTrackBeltThickness") {
			c.trackBeltThickness = (float)atof(val.c_str());
			return true;
		}
		if (key == "bRequireCompanionGunner") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.requireCompanionGunner = value != 0;
			return true;
		}
		if (key == "bTurret") { c.turret = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fTurretYawMax") { c.turretYawMax = (float)atof(val.c_str()); return true; }
		if (key == "fTurretYawRate") { c.turretYawRate = (float)atof(val.c_str()); return true; }
		if (key == "fGunPitchRate") { c.gunPitchRate = (float)atof(val.c_str()); return true; }
		if (key == "fGunElevationMax") { c.gunElevationMax = (float)atof(val.c_str()); return true; }
		if (key == "fGunDepressionMax") { c.gunDepressionMax = (float)atof(val.c_str()); return true; }
		if (key == "fTurretReloadTime") { c.turretReloadTime = (float)atof(val.c_str()); return true; }
		if (key == "bCamHeadingFollow") { c.camHeadingFollow = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fCamRecentreDelay") { c.camRecentreDelay = (float)atof(val.c_str()); return true; }
		if (key == "fCamRecentreRate") { c.camRecentreRate = (float)atof(val.c_str()); return true; }
		if (key == "fCamRecentreMaxRate") { c.camRecentreMaxRate = (float)atof(val.c_str()); return true; }
		if (key == "fCamRecentreSpeedMin") { c.camRecentreSpeedMin = (float)atof(val.c_str()); return true; }
		if (key == "fCamRecentreSpeedFull") { c.camRecentreSpeedFull = (float)atof(val.c_str()); return true; }
		if (key == "fCamFrameGapNear") {
			c.camFrameGapNear = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameGapFar") {
			c.camFrameGapFar = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamPitchNear") {
			c.camPitchNear = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamPitchMid") {
			c.camPitchMid = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamPitchFar") {
			c.camPitchFar = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameGap") {
			c.camFrameGap = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameSpeedGap") {
			c.camFrameSpeedGap = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameSize") {
			c.camFrameSize = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameSizeFloor") {
			c.camFrameSizeFloor = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameAimHeight") {
			c.camFrameAimHeight = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFramePivotAbove") {
			c.camFramePivotAbove = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamFrameTallFrom") {
			c.camFrameTallFrom = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitLowBoom") {
			c.camOrbitLowBoom = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitHighBoom") {
			c.camOrbitHighBoom = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitLowDrop") {
			c.camOrbitLowDrop = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitFloor") {
			c.camOrbitFloor = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitLowAngle") {
			c.camOrbitLowAngle = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitHighAngle") {
			c.camOrbitHighAngle = (float)atof(val.c_str());
			return true;
		}
		if (key == "fCamOrbitTopAngle") {
			c.camOrbitTopAngle = (float)atof(val.c_str());
			return true;
		}
		if (key == "fDifferentialYawRateLow") { c.differentialYawRateLow = (float)atof(val.c_str()); return true; }
		if (key == "fDifferentialYawRateHigh") { c.differentialYawRateHigh = (float)atof(val.c_str()); return true; }
		if (key == "fDifferentialYawFadeSpeed") { c.differentialYawFadeSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fDifferentialYawResponse") { c.differentialYawResponse = (float)atof(val.c_str()); return true; }
		if (key == "fDifferentialYawAcceleration") { c.differentialYawAcceleration = (float)atof(val.c_str()); return true; }
		if (key == "fCamYawFollowRate") { c.camYawFollowRate = (float)atof(val.c_str()); return true; }
		if (key == "fChassisPitchFrequency") { c.chassisPitchFrequency = (float)atof(val.c_str()); return true; }
		if (key == "fChassisPitchDamping") { c.chassisPitchDamping = (float)atof(val.c_str()); return true; }
		if (key == "fChassisPitchBumpScale") { c.chassisPitchBumpScale = (float)atof(val.c_str()); return true; }
		if (key == "fRideFrequencyHz") { c.rideFrequencyHz = (float)atof(val.c_str()); return true; }
		if (key == "fRideDampingRatio") { c.rideDampingRatio = (float)atof(val.c_str()); return true; }
		if (key == "fSprungLoadAuthority") { c.sprungLoadAuthority = (float)atof(val.c_str()); return true; }
		if (key == "fRollCentreDrop") { c.rollCentreDrop = (float)atof(val.c_str()); return true; }
		if (key == "bTractionControl") { c.tractionControl = atoi(val.c_str()) != 0; return true; }
		if (key == "bAllWheelDrive") { c.allWheelDrive = atoi(val.c_str()) != 0; return true; }
		if (key == "kYung") { c.kYung = (float)atof(val.c_str()); return true; }
		if (key == "carWidth") { c.carWidth = (float)atof(val.c_str()); return true; }
		if (key == "carHeight") { c.carHeight = (float)atof(val.c_str()); return true; }
		if (key == "amplitudeRoll") { c.ampRoll = (float)atof(val.c_str()); return true; }
		if (key == "amplitudePitch") { c.ampPitch = (float)atof(val.c_str()); return true; }
		if (key == "wheelRadiusUnitF") { c.wheelRadF = (float)atof(val.c_str()); return true; }
		if (key == "wheelRadiusUnitR") { c.wheelRadR = (float)atof(val.c_str()); return true; }
		if (key == "wheelHalfWidthUnitF") { c.wheelHalfWidthF = (float)atof(val.c_str()); return true; }
		if (key == "wheelHalfWidthUnitR") { c.wheelHalfWidthR = (float)atof(val.c_str()); return true; }
		if (key == "fWheelPresentationCap") { c.wheelPresentationCap = (float)atof(val.c_str()); return true; }
		if (key == "bSuspensionRenderShadow") { c.suspensionRenderShadow = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bSuspensionContactAuthority") { c.suspensionContactAuthority = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bSuspensionBumpStop") { c.suspensionBumpStop = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bSuspensionCoupledBody") { c.suspensionCoupledBody = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bSuspensionWrenchLimit") { c.suspensionWrenchLimit = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "restLengthF") { c.restLenF = (float)atof(val.c_str()); return true; }
		if (key == "restLengthR") { c.restLenR = (float)atof(val.c_str()); return true; }
		if (key == "springTravelF") { c.travelF = (float)atof(val.c_str()); return true; }
		if (key == "springTravelR") { c.travelR = (float)atof(val.c_str()); return true; }
		if (key == "springCompressionF") { c.springCompressionF = (float)atof(val.c_str()); return true; }
		if (key == "springCompressionR") { c.springCompressionR = (float)atof(val.c_str()); return true; }
		if (key == "springDroopF") { c.springDroopF = (float)atof(val.c_str()); return true; }
		if (key == "springDroopR") { c.springDroopR = (float)atof(val.c_str()); return true; }
		if (key == "springStiffnessF") { c.stiffF = (float)atof(val.c_str()); return true; }
		if (key == "springStiffnessR") { c.stiffR = (float)atof(val.c_str()); return true; }
		if (key == "damperStiffnessF") { c.dampF = (float)atof(val.c_str()); return true; }
		if (key == "damperStiffnessR") { c.dampR = (float)atof(val.c_str()); return true; }
		if (key == "WheelUpF") { c.wheelUpF = (float)atof(val.c_str()); return true; }
		if (key == "WheelUpR") { c.wheelUpR = (float)atof(val.c_str()); return true; }
		if (key == "WheelTravelUpF") { c.wheelTravelUpF = (float)atof(val.c_str()); return true; }
		if (key == "WheelTravelUpR") { c.wheelTravelUpR = (float)atof(val.c_str()); return true; }
		if (key == "WheelTravelDownF") { c.wheelTravelDownF = (float)atof(val.c_str()); return true; }
		if (key == "WheelTravelDownR") { c.wheelTravelDownR = (float)atof(val.c_str()); return true; }
		if (key == "WheelBumpStartF") { c.wheelBumpStartF = (float)atof(val.c_str()); return true; }
		if (key == "WheelBumpStartR") { c.wheelBumpStartR = (float)atof(val.c_str()); return true; }
		if (key == "fOvershoot") { c.overshoot = (float)atof(val.c_str()); return true; }
		if (key == "LagHorizontal") { c.lagHorizontal = (float)atof(val.c_str()); return true; }
		if (key == "LagVertical") { c.lagVertical = (float)atof(val.c_str()); return true; }
		if (key == "camVelMin") { c.camVelMin = (float)atof(val.c_str()); return true; }
		if (key == "camVelMax") { c.camVelMax = (float)atof(val.c_str()); return true; }
		if (key == "camDistMin") { c.camDistMin = (float)atof(val.c_str()); return true; }
		if (key == "camDistFar") {
			c.camDistFar = (float)atof(val.c_str());
			return true;
		}
		if (key == "camOffsetZ") { c.camOffsetZ = (float)atof(val.c_str()); return true; }
		if (key == "fProbeFrontPosX") { c.probeFwdX = (float)atof(val.c_str()); return true; }
		if (key == "fProbeFrontPosZ") { c.probeFwdZ = (float)atof(val.c_str()); return true; }
		if (key == "fProbeRearPosX") { c.probeRearX = (float)atof(val.c_str()); return true; }
		if (key == "fProbeRearPosZ") { c.probeRearZ = (float)atof(val.c_str()); return true; }
		if (key == "fProbeRear2PosX") { c.probeRear2X = (float)atof(val.c_str()); return true; }
		if (key == "fProbeHalfWidth") { c.probeHalfWidth = (float)atof(val.c_str()); return true; }
		if (key == "fProbeHeight") { c.probeHeight = (float)atof(val.c_str()); return true; }
		if (key == "fProbeDepthTolerance") { c.probeDepthTolerance = (float)atof(val.c_str()); return true; }
		if (key == "fRigDrop") { c.rigDrop = (float)atof(val.c_str()); return true; }
		if (key == "fBaseRest") { c.baseRest = (float)atof(val.c_str()); return true; }
		if (key == "fExtraGravity") { c.extraGravity = (float)atof(val.c_str()); return true; }
		if (key == "fCamPullback") { c.camPullback = (float)atof(val.c_str()); return true; }
		if (key == "fRoadFollow") { c.roadFollow = (float)atof(val.c_str()); return true; }
		if (key == "fRoadGapTime") { c.roadGapTime = (float)atof(val.c_str()); return true; }
		if (key == "fRoadGapMax") { c.roadGapMax = (float)atof(val.c_str()); return true; }
		if (key == "fRailWheelJiggle") { c.railWheelJiggle = (float)atof(val.c_str()); return true; }
		if (key == "fRailSleeperSpacing") { c.railSleeperSpacing = (float)atof(val.c_str()); return true; }
		if (key == "fRailBodyJiggle") { c.railBodyJiggle = (float)atof(val.c_str()); return true; }
		if (key == "fRailTickVolume") { c.railTickVolume = (float)atof(val.c_str()); return true; }
		if (key == "fTireLoadSensitivity") { c.tireLoadSensitivity = (float)atof(val.c_str()); return true; }
		if (key == "fTyreCollapse") { c.tyreCollapse = (float)atof(val.c_str()); return true; }
		if (key == "fTyreSag") { c.tyreSag = (float)atof(val.c_str()); return true; }
		if (key == "fTyreBulge") { c.tyreBulge = (float)atof(val.c_str()); return true; }
		if (key == "fTyrePinch") { c.tyrePinch = (float)atof(val.c_str()); return true; }
		if (key == "fTyreFlop") { c.tyreFlop = (float)atof(val.c_str()); return true; }
		if (key == "fFlatPullG") { c.flatPullG = (float)atof(val.c_str()); return true; }
		if (key == "fFlatGrip") {
			c.flatGrip = (float)atof(val.c_str());
			return true;
		}
		if (key == "fFlatClearanceShare") { c.flatClearanceShare = (float)atof(val.c_str()); return true; }
		if (key == "fFlatDrag") { c.flatDrag = (float)atof(val.c_str()); return true; }
		if (key == "fFlatLoopDb") { c.flatLoopDb = (float)atof(val.c_str()); return true; }
		if (key == "fSirenLoopDb") {
			c.sirenLoopDb = (float)atof(val.c_str());
			return true;
		}
		if (key == "fHornDb") {
			c.hornDb = (float)atof(val.c_str());
			return true;
		}
		if (key == "fMissileWarnDb") {
			c.missileWarnDb = (float)atof(val.c_str());
			return true;
		}
		if (key == "fBlowoutChance") { c.blowoutChance = (float)atof(val.c_str()); return true; }
		if (key == "fTyreLeakDamage") { c.tyreLeakDamage = (float)atof(val.c_str()); return true; }
		if (key == "sSndFlatLoop") { strncpy_s(c.sndFlatLoop, val.c_str(), _TRUNCATE); return true; }
		if (key == "fTireCornerStiffnessF") { c.tireCornerStiffnessF = (float)atof(val.c_str()); return true; }
		if (key == "fTireCornerStiffnessR") { c.tireCornerStiffnessR = (float)atof(val.c_str()); return true; }
		if (key == "fDiffLock") { c.diffLock = (float)atof(val.c_str()); return true; }
		if (key == "fClutchEngage") { c.clutchEngage = (float)atof(val.c_str()); return true; }
		if (key == "fShiftClutchTorque") {
			c.shiftClutchTorque = (float)atof(val.c_str());
			return true;
		}
		if (key == "fShiftClutchRelease") {
			c.shiftClutchRelease = (float)atof(val.c_str());
			return true;
		}
		if (key == "fTripMinSpeed") { c.tripMinSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fTripThreshold") { c.tripThreshold = (float)atof(val.c_str()); return true; }
		if (key == "fRolloverRecoveryChance") { c.rolloverRecoveryChance = (float)atof(val.c_str()); return true; }
		if (key == "fRolloverRecoveryDelay") { c.rolloverRecoveryDelay = (float)atof(val.c_str()); return true; }
		if (key == "fIdleBase") { c.idleBase = (float)atof(val.c_str()); return true; }
		if (key == "fLowBase") { c.lowBase = (float)atof(val.c_str()); return true; }
		if (key == "fHighBase") { c.highBase = (float)atof(val.c_str()); return true; }
		if (key == "fRoadBase") { c.roadBase = (float)atof(val.c_str()); return true; }
		if (key == "fWindBase") { c.windBase = (float)atof(val.c_str()); return true; }
		if (key == "fSkidBase") { c.skidBase = (float)atof(val.c_str()); return true; }
		if (key == "sHulkID") { c.hulkLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sGearCollisionID") { c.gearCollisionLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sLiveryIDs") {
			c.liveryCount = 0;
			for (size_t at = 0; at < val.size() && c.liveryCount < 4;) {
				size_t end = val.find(',', at);
				if (end == std::string::npos) end = val.size();
				UInt32 low = strtoul(val.substr(at, end - at).c_str(), nullptr, 16);
				if (low) c.liveryLows[c.liveryCount++] = low;
				at = end + 1;
			}
			return true;
		}
		if (key == "sProxyID") { c.proxyLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sParkedProxyID") { c.parkedProxyLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "fProxyMaxLinearVelocity") { c.proxyMaxLinearVelocity = (float)atof(val.c_str()); return true; }
		if (key == "bHavokDrive") { c.havokDrive = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bParkedHull") { c.parkedHull = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bParkedPoseRestore") { c.parkedPoseRestore = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bCanonicalParked") { c.canonicalParked = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bAutoProxyRespawn") { c.autoProxyRespawn = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fHkLeverScale") { c.hkLeverScale = (float)atof(val.c_str()); return true; }
		if (key == "fHkPitchTrim") { c.hkPitchTrim = (float)atof(val.c_str()); return true; }
		if (key == "fHkTravelGain") { c.hkTravelGain = (float)atof(val.c_str()); return true; }
		if (key == "bHkTravelFromWheelUp") { c.hkTravelFromWheelUp = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fHkHeaveGain") { c.hkHeaveGain = (float)atof(val.c_str()); return true; }
		if (key == "fHkRoughness") { c.hkRoughness = (float)atof(val.c_str()); return true; }
		if (key == "fHkSuspCapG") { c.hkSuspCapG = (float)atof(val.c_str()); return true; }
		if (key == "bCompliantSuspension") {
			c.compliantSuspension = strtoul(val.c_str(), nullptr, 0) != 0;
			return true;
		}
		if (key == "bRollingTyreSupport") { c.rollingTyreSupport = strtoul(val.c_str(), nullptr, 0) != 0; return true; }
		if (key == "bSupportRide") { c.supportRide = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fSupportSteepTravel") { c.supportSteepTravel = (float)atof(val.c_str()); return true; }
		if (key == "fHkSuspAngularAccel") { c.hkSuspAngularAccel = (float)atof(val.c_str()); return true; }
		if (key == "fHkSuspAngularSpeed") { c.hkSuspAngularSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fHkGroundKickMaxDelta") { c.hkGroundKickMaxDelta = (float)atof(val.c_str()); return true; }
		if (key == "fHkGroundKickMaxUpSpeed") { c.hkGroundKickMaxUpSpeed = (float)atof(val.c_str()); return true; }
		if (key == "iHkPatchSamples") { c.hkPatchSamples = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fHkPatchFraction") { c.hkPatchFraction = (float)atof(val.c_str()); return true; }
		if (key == "iHkBipedContacts") { c.hkBipedContacts = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "sWeaponID") { c.weaponLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sMissileID") { c.missileLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sFlamerID") { c.flamerLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "sKeyID") { c.keyLow = strtoul(val.c_str(), nullptr, 16); return true; }
		if (key == "iWeaponTier") { c.weaponTier = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bRequireKey") { c.requireKey = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bDriveByWeapons") { c.driveByWeapons = atoi(val.c_str()) != 0; return true; }
		if (key == "bDriveByAllWeapons") { c.driveByAllWeapons = atoi(val.c_str()) != 0; return true; }
		if (key == "fSteadySpreadMult") { c.steadySpreadMult = (float)atof(val.c_str()); return true; }
		if (key == "iKeyWeaponToggle") { c.keyWeaponToggle = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bTyrePop") { c.tyrePop = atoi(val.c_str()) != 0; return true; }
		if (key == "bMonsterTruck") {
			UInt32 enabled;
			if (!ParseConfigUInt(val, 0, enabled) || enabled > 1) return false;
			c.monsterTruck = enabled != 0; return true;
		}
		if (key == "bNativeTyreCollision") {
			UInt32 enabled;
			if (!ParseConfigUInt(val, 0, enabled) || enabled > 1) return false;
			c.nativeTyreCollision = enabled != 0; return true;
		}
		if (key == "fHullHealth") {
			float health;
			if (!ParseConfigFloat(val, health) || health <= 0) return false;
			c.hullHealth = health; return true;
		}
		if (key == "fHullBurnRate") {
			float rate;
			if (!ParseConfigFloat(val, rate) || rate <= 0 || rate > 1) return false;
			c.hullBurnRate = rate;
			return true;
		}
		if (key == "fClimbLift" || key == "fClimbEntrySpeed" || key == "fClimbForwardSpeed") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0) return false;
			(key == "fClimbLift" ? c.climbLift : key == "fClimbEntrySpeed" ? c.climbEntrySpeed : c.climbForwardSpeed) = value;
			return true;
		}
		if (key == "fClimbPitch" || key == "fClimbRoll") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0 || value >= 90) return false;
			(key == "fClimbPitch" ? c.climbPitch : c.climbRoll) = value;
			return true;
		}
		if (key == "fClimbRate") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0 || value > 360) return false;
			c.climbRate = value; return true;
		}
		if (key == "fClimbGrip") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0 || value > 10) return false;
			c.climbGrip = value; return true;
		}
		if (key == "fCrushPress") {
			float value;
			if (!ParseConfigFloat(val, value) || value <= 0 || value > 10) return false;
			c.crushPress = value; return true;
		}
		if (key == "bDetonatesOnShot") { c.detonatesOnShot = atoi(val.c_str()) != 0; return true; }
		if (key == "bCombatDamage") { c.combatDamage = atoi(val.c_str()) != 0; return true; }
		if (key == "fCombatDamageMult") { c.combatDamageMult = (float)atof(val.c_str()); return true; }
		if (key == "bParkedBump") { c.parkedBump = atoi(val.c_str()) != 0; return true; }
		if (key == "fLooseBodyMassRatio") {
			float value;
			if (!ParseConfigFloat(val, value) || value < 0 || value > 1) return false;
			c.looseBodyMassRatio = value; return true;
		}
		if (key == "bCombatTarget") { c.combatTarget = atoi(val.c_str()) != 0; return true; }
		if (key == "bThermalFireFlash") { c.thermalFireFlash = atoi(val.c_str()) != 0; return true; }
		if (key == "bAiCombatTarget") { c.aiCombatTarget = atoi(val.c_str()) != 0; return true; }
		if (key == "bCarCrush") { c.carCrush = atoi(val.c_str()) != 0; return true; }
		if (key == "iCarCrushDebugNudge") { c.carCrushDebugNudge = atoi(val.c_str()); return true; }
		if (key == "fCarCrushMinMass") { c.carCrushMinMass = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushRate") { c.carCrushRate = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushTrackHalfWidth") { c.carCrushTrackHalfWidth = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushContactSlack") { c.carCrushContactSlack = (float)atof(val.c_str()); return true; }
		if (key == "bCarCrushCollision") { c.carCrushCollision = atoi(val.c_str()) != 0; return true; }
		if (key == "fCarCrushGripMult") { c.carCrushGripMult = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushClimbReach") { c.carCrushClimbReach = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushClimbSpeed") { c.carCrushClimbSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushClimbLift") { c.carCrushClimbLift = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushEntrySpeed") { c.carCrushEntrySpeed = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushEntryResponse") { c.carCrushEntryResponse = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushEntryPitch") { c.carCrushEntryPitch = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushEntryRoll") { c.carCrushEntryRoll = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushEntryAngularRate") { c.carCrushEntryAngularRate = (float)atof(val.c_str()); return true; }
		if (key == "fCarCrushCollisionStep") { c.carCrushCollisionStep = (float)atof(val.c_str()); return true; }
		if (key == "bBeachedAssist") { c.beachedAssist = atoi(val.c_str()) != 0; return true; }
		if (key == "iBeachedMinWheels") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value < 1 || value > 4) return false;
			c.beachedMinWheels = value; return true;
		}
		{
			struct BeachedKey { const char* name; float Config::* field; float minimum, maximum; };
			static const BeachedKey kBeachedKeys[] = {
				{ "fBeachedAbsentSupport", &Config::beachedAbsentSupport, 0.001f, 1 },
				{ "fBeachedReachExcess", &Config::beachedReachExcess, 0, 100 },
				{ "fBeachedTouchAge", &Config::beachedTouchAge, 0.01f, 5 },
				{ "fBeachedThrottle", &Config::beachedThrottle, 0.05f, 1 },
				{ "fBeachedSpeed", &Config::beachedSpeed, 0.05f, 10 },
				{ "fBeachedStallTime", &Config::beachedStallTime, 0, 30 },
				{ "fBeachedMinUp", &Config::beachedMinUp, 0, 1 },
				{ "fBeachedLiftSpeed", &Config::beachedLiftSpeed, 0, 3 },
				{ "fBeachedSlideSpeed", &Config::beachedSlideSpeed, 0, 3 },
				{ "fBeachedAcceleration", &Config::beachedAcceleration, 0.1f, 20 },
				{ "fBeachedAssistTime", &Config::beachedAssistTime, 0.05f, 5 },
				{ "fBeachedRetryDelay", &Config::beachedRetryDelay, 0, 30 },
				{ "fBeachedProbeDistance", &Config::beachedProbeDistance, 5, 300 },
				{ "fBeachedLateralBias", &Config::beachedLateralBias, 0, 2 },
			};
			for (const auto& entry : kBeachedKeys) {
				if (key != entry.name) continue;
				float value;
				if (!ParseConfigFloat(val, value) || value < entry.minimum || value > entry.maximum)
					return false;
				c.*entry.field = value;
				return true;
			}
		}
		if (key == "iCombatTargetForm") { c.combatTargetForm = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fCombatTargetZ") { c.combatTargetZ = (float)atof(val.c_str()); return true; }
		if (key == "fCombatRadiusMult") { c.combatRadiusMult = (float)atof(val.c_str()); return true; }
		if (key == "fCombatLeadScale") {
			c.combatLeadScale = (float)atof(val.c_str());
			return true;
		}
		if (key == "bGlassShatter") { c.glassShatter = atoi(val.c_str()) != 0; return true; }
		if (key == "bOpenCab") { c.openCab = atoi(val.c_str()) != 0; return true; }
		if (key == "bHoodDamage") { c.hoodDamage = atoi(val.c_str()) != 0; return true; }
		if (key == "bDoorDamage") { c.doorDamage = atoi(val.c_str()) != 0; return true; }
		if (key == "bBumperDamage") { c.bumperDamage = atoi(val.c_str()) != 0; return true; }
		if (key == "bTrailers") { c.trailers = atoi(val.c_str()) != 0; return true; }
		if (key == "iTrailerLog") { c.trailerLog = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bTrailer") { c.trailer = atoi(val.c_str()) != 0; return true; }
		if (key == "bTrailerShafts") { c.trailerShafts = atoi(val.c_str()) != 0; return true; }
		if (key == "fTrailerTipX") { c.trailerTipX = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerTipY") { c.trailerTipY = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerTipZ") { c.trailerTipZ = (float)atof(val.c_str()); return true; }
		if (key == "bTowHitch") { c.towHitch = atoi(val.c_str()) != 0; return true; }
		if (key == "fHitchX") { c.hitchX = (float)atof(val.c_str()); return true; }
		if (key == "fHitchZ") { c.hitchZ = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCouplerX") { c.trailerCouplerX = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCouplerZ") { c.trailerCouplerZ = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCoMX") { c.trailerCoMX = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCoMZ") { c.trailerCoMZ = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerHalfTrack") { c.trailerHalfTrack = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerWheelRadius") { c.trailerWheelRadius = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerGrip") { c.trailerGrip = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerRollingResistance") { c.trailerRollingResistance = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerBrake") { c.trailerBrake = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCatch") { c.trailerCatch = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCatchAngle") { c.trailerCatchAngle = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCatchHeight") { c.trailerCatchHeight = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerCatchSpeed") { c.trailerCatchSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fHitchStiffness") { c.hitchStiffness = (float)atof(val.c_str()); return true; }
		if (key == "fHitchBreak") { c.hitchBreak = (float)atof(val.c_str()); return true; }
		if (key == "fHitchMassRatio") { c.hitchMassRatio = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerYawLimit") { c.trailerYawLimit = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerYawBreak") { c.trailerYawBreak = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerPitchLimit") { c.trailerPitchLimit = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerRollLimit") { c.trailerRollLimit = (float)atof(val.c_str()); return true; }
		if (key == "fTrailerUpright") { c.trailerUpright = (float)atof(val.c_str()); return true; }
		if (key == "bHopper") { c.hopper = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fHopVelocity") { c.hopVelocity = (float)atof(val.c_str()); return true; }
		if (key == "fHopCooldown") { c.hopCooldown = (float)atof(val.c_str()); return true; }
		if (key == "fHopYawRate") {
			c.hopYawRate = (float)atof(val.c_str());
			return true;
		}
		if (key == "fHopYawAccel") {
			c.hopYawAccel = (float)atof(val.c_str());
			return true;
		}
		if (key == "fHopGravityScale") {
			c.hopGravityScale = (float)atof(val.c_str());
			return true;
		}
		if (key == "fHopLaunchGain") {
			c.hopLaunchGain = (float)atof(val.c_str());
			return true;
		}
		if (key == "fHopGroundFriction") {
			c.hopGroundFriction = (float)atof(val.c_str());
			return true;
		}
		if (key == "fHopTouchdownGrip") {
			c.hopTouchdownGrip = (float)atof(val.c_str());
			return true;
		}
		if (key == "bHoverBike") { c.hoverBike = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bFixedWing") { UInt32 value; if (!ParseConfigUInt(val, 0, value) || value > 1) return false; c.fixedWing = value; return true; }
		if (key == "bBoat") { c.boat = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bStandingRider") { c.standingRider = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fDriverSeatFwd") { c.driverSeatFwd = (float)atof(val.c_str()); c.driverSeatSet = 1; return true; }
		if (key == "fDriverSeatSide") { c.driverSeatSide = (float)atof(val.c_str()); c.driverSeatSet = 1; return true; }
		if (key == "fDriverSeatZ") { c.driverSeatZ = (float)atof(val.c_str()); c.driverSeatSet = 1; return true; }
		if (key == "bRotorcraftPresentation") { c.rotorcraftPresentation = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bVtol") { c.vtol = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bBalloon") {
			c.balloon = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!key.compare(0, 8, "fBalloon")) return BalloonDynamics::ApplyKey(c.balloonParams, key, val);
		if (key == "bHangGlider") {
			c.hangGlider = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (!key.compare(0, 7, "fGlider")) return GliderDynamics::ApplyKey(c.gliderParams, key, val);
		if (key == "fHoverBankScale") { c.hoverBankScale = (float)atof(val.c_str()); return true; }
		if (key == "fHoverBankCap") { c.hoverBankCap = (float)atof(val.c_str()); return true; }
		if (key == "fHoverPitchScale") { c.hoverPitchScale = (float)atof(val.c_str()); return true; }
		if (key == "fHoverWobble") { c.hoverWobble = (float)atof(val.c_str()); return true; }
		if (key == "bThermalSight") { c.thermalSight = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bTractorBeam") { c.tractorBeam = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fTractorBeamRadius") { c.tractorBeamRadius = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamReach") { c.tractorBeamReach = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamHang") { c.tractorBeamHang = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamMaxSpeed") { c.tractorBeamMaxSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamHoldAuthority") { c.tractorBeamHoldAuthority = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamViewBack") { c.tractorBeamViewBack = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamViewHeight") { c.tractorBeamViewHeight = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamViewDrop") { c.tractorBeamViewDrop = (float)atof(val.c_str()); return true; }
		if (key == "fTractorBeamViewPitchGain") { c.tractorBeamViewPitchGain = (float)atof(val.c_str()); return true; }
		if (key == "fGunInterval") { c.gunInterval = (float)atof(val.c_str()); return true; }
		if (key == "bHoverFlightShadow") { c.hoverFlightShadow = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bHoverRigidFlight") { c.hoverRigidFlight = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bOneBody") { c.oneBody = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fHoverHeight") { c.hoverHeight = (float)atof(val.c_str()); return true; }
		if (key == "fHoverSpring") { c.hoverSpring = (float)atof(val.c_str()); return true; }
		if (key == "fHoverDamping") { c.hoverDamping = (float)atof(val.c_str()); return true; }
		if (key == "fHoverBobAmplitude") { c.hoverBobAmplitude = (float)atof(val.c_str()); return true; }
		if (key == "fHoverBobFrequency") { c.hoverBobFrequency = (float)atof(val.c_str()); return true; }
		if (key == "fHoverLateralDamping") { c.hoverLateralDamping = (float)atof(val.c_str()); return true; }
		if (key == "fHoverYawRateLow") { c.hoverYawRateLow = (float)atof(val.c_str()); return true; }
		if (key == "fHoverYawRateHigh") { c.hoverYawRateHigh = (float)atof(val.c_str()); return true; }
		if (key == "fHoverYawFadeSpeed") { c.hoverYawFadeSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fHoverYawResponse") { c.hoverYawResponse = (float)atof(val.c_str()); return true; }
		if (key == "iMaxAiDrivers") { c.maxAiDrivers = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fAiCruise") { c.aiCruise = (float)atof(val.c_str()); return true; }
		if (key == "fChaseLeash") { c.chaseLeash = (float)atof(val.c_str()); return true; }
		if (key == "iKeyFlare") { c.keyFlare = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fFlareCooldown") { c.flareCooldown = (float)atof(val.c_str()); return true; }
		if (key == "fFlareDecoyChance") { c.flareDecoyChance = (float)atof(val.c_str()); return true; }
		if (key == "bInboundSlow") { c.inboundSlow = atoi(val.c_str()) != 0; return true; }
		if (key == "fInboundSlowScale") { c.inboundSlowScale = (float)atof(val.c_str()); return true; }
		if (key == "fInboundSlowSeconds") { c.inboundSlowSeconds = (float)atof(val.c_str()); return true; }
		if (key == "fAiAirSpeedScale") { c.aiAirSpeedScale = (float)atof(val.c_str()); return true; }
		if (key == "fAiAirLeash") { c.aiAirLeash = (float)atof(val.c_str()); return true; }
		if (key == "bAiAirCombat") { c.aiAirCombat = atoi(val.c_str()) != 0; return true; }
		if (key == "fAiFlightHeight") { c.aiFlightHeight = (float)atof(val.c_str()); return true; }
		if (key == "fAiFlightMinGap") { c.aiFlightMinGap = (float)atof(val.c_str()); return true; }
		if (key == "fAiFlightClimbRate") { c.aiFlightClimbRate = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunRange") { c.aiGunRange = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunCone") { c.aiGunCone = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunBurst") { c.aiGunBurst = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunPause") { c.aiGunPause = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunSpread") { c.aiGunSpread = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunProjectileSpeed") { c.aiGunProjectileSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fAiMissileRange") { c.aiMissileRange = (float)atof(val.c_str()); return true; }
		if (key == "fAiMissileMinRange") { c.aiMissileMinRange = (float)atof(val.c_str()); return true; }
		if (key == "fShipMissileSpeed") { c.shipMissileSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fAirMissileHit") { c.airMissileHit = (float)atof(val.c_str()); return true; }
		if (key == "fAiBreakRange") { c.aiBreakRange = (float)atof(val.c_str()); return true; }
		if (key == "fAiRetreatDamage") { c.aiRetreatDamage = (float)atof(val.c_str()); return true; }
		if (key == "fAiGunneryDamage") {
			c.aiGunneryDamage = (float)atof(val.c_str());
			return true;
		}
		if (key == "iAiAircraftMax") {
			c.aiAircraftMax = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "iGroupSpawnsPerFrame") {
			c.groupSpawnsPerFrame = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fNightFactor") {
			c.population.nightFactor = (float)atof(val.c_str());
			return true;
		}
		if (key == "fNightStart") {
			c.population.nightStart = (float)atof(val.c_str());
			return true;
		}
		if (key == "fNightEnd") {
			c.population.nightEnd = (float)atof(val.c_str());
			return true;
		}
		if (key == "fRepeatWindow") {
			c.population.repeatWindow = (float)atof(val.c_str());
			return true;
		}
		if (key == "fRepeatFactor") {
			c.population.repeatFactor = (float)atof(val.c_str());
			return true;
		}
		if (key == "iHostileGroups") {
			c.population.hostileGroups = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "iWaterGroups") {
			c.population.waterGroups = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "iAiSessionReserve") {
			c.population.sessionReserve = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "fAiFireInterval") {
			c.aiFireInterval = (float)atof(val.c_str());
			return true;
		}
		if (key == "iAiDriverIdle") { c.aiDriverIdle = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bAiDriverSitState") { c.aiDriverSitState = atoi(val.c_str()) != 0; return true; }
		if (key == "bAiDriverClearHeadTrack") { c.aiDriverClearHeadTrack = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountClearHeadTrack") { c.mountClearHeadTrack = atoi(val.c_str()) != 0; return true; }
		if (key == "bMountFromRight") { c.mountFromRight = atoi(val.c_str()) != 0; return true; }
		if (key == "bDriverDeathEndsRide") { c.driverDeathEndsRide = atoi(val.c_str()) != 0; return true; }
		if (key == "bNpcPassengers") {
			c.npcPassengers = atoi(val.c_str()) != 0;
			return true;
		}
		if (key == "fSeatBodyClearSeconds") {
			c.seatBodyClearSeconds = (float)atof(val.c_str());
			return true;
		}
		if (key == "bDeckPropulsion") { c.deckPropulsion = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bDeckAnimPack") { c.deckAnimPack = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "bBicycleAnimPack") { c.bicycleAnimPack = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fBicycleAnimYaw") { c.bicycleAnimYaw = (float)atof(val.c_str()); return true; }
		if (key == "fBicycleAnimZ") { c.bicycleAnimZ = (float)atof(val.c_str()); return true; }
		if (key == "fBicycleAnimLean") { c.bicycleAnimLean = (float)atof(val.c_str()); return true; }
		if (key == "bBicycleClavicleReach") { c.bicycleClavicleReach = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fBicycleAnimHeadUp") { c.bicycleAnimHeadUp = (float)atof(val.c_str()); return true; }
		if (key == "bBicycleWristGrips") {
			c.bicycleWristGrips = strtoul(val.c_str(), nullptr, 0);
			return true;
		}
		if (key == "bBicycleBarPosture") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.bicycleBarPosture = value;
			return true;
		}
		if (key == "bBicycleGroundFit") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.bicycleGroundFit = value != 0;
			return true;
		}
		if (key == "fStokerAnimLean") {
			float value;
			if (!ParseConfigFloat(val, value) || fabsf(value) > 60.0f) return false;
			c.stokerAnimLean = value;
			return true;
		}
		if (key == "bStokerCrank") {
			UInt32 value;
			if (!ParseConfigUInt(val, 0, value) || value > 1) return false;
			c.stokerCrank = value != 0;
			return true;
		}
		if (key == "fBicycleStandRise") { c.bicycleStandRise = (float)atof(val.c_str()); return true; }
		if (key == "fBicycleStandForward") { c.bicycleStandForward = (float)atof(val.c_str()); return true; }
		if (key == "bDeckAnimCarveLean") { c.deckAnimCarveLean = strtoul(val.c_str(), nullptr, 0); return true; }
		if (key == "fDeckAnimZOffset") { c.deckAnimZOff = (float)atof(val.c_str()); return true; }
		if (key == "fDeckAnimCalm") {
			c.deckAnimCalm = (float)atof(val.c_str());
			return true;
		}
		if (key == "fDeckPushRate") {
			c.deckPushRate = (float)atof(val.c_str());
			return true;
		}
		if (key == "fDeckSwitchTurn") {
			c.deckSwitchTurn = (float)atof(val.c_str());
			return true;
		}
		if (key == "fDeckAnimFwdOffset") { c.deckAnimFwdOff = (float)atof(val.c_str()); return true; }
		if (key == "fRiddenMass") { c.riddenMass = (float)atof(val.c_str()); return true; }
		if (key == "fKickForce") { c.kickForce = (float)atof(val.c_str()); return true; }
		if (key == "fKickTopSpeed") { c.kickTopSpeed = (float)atof(val.c_str()); return true; }
		if (key == "fKickReverseSpeed") {
			c.kickReverseSpeed = (float)atof(val.c_str());
			return true;
		}
		if (key == "fKickDriveTime") { c.kickDriveTime = (float)atof(val.c_str()); return true; }
		if (key == "fKickCadence") { c.kickCadence = (float)atof(val.c_str()); return true; }
		if (key == "fKickSprintScale") { c.kickSprintScale = (float)atof(val.c_str()); return true; }
		if (key == "fDeckDrag") { c.deckDrag = (float)atof(val.c_str()); return true; }
		if (key == "fDeckRollingHard") { c.deckRollingHard = (float)atof(val.c_str()); return true; }
		if (key == "fDeckRollingSoft") { c.deckRollingSoft = (float)atof(val.c_str()); return true; }
		if (key == "fDeckBrake") { c.deckBrake = (float)atof(val.c_str()); return true; }
		if (recognized) *recognized = false;
		return false;
	}

	bool ParseConfigUInt(const std::string& value, int base, UInt32& result)
	{
		if (value.empty() || value[0] == '-') return false;
		errno = 0;
		char* end = nullptr;
		unsigned long parsed = strtoul(value.c_str(), &end, base);
		if (end != value.c_str() && *end == '\0' && errno != ERANGE && parsed <= UINT_MAX) {
			result = (UInt32)parsed;
			return true;
		}
		if (base != 0) return false;
		errno = 0;
		double decimal = strtod(value.c_str(), &end);
		if (end == value.c_str() || *end != '\0' || errno == ERANGE
			|| !std::isfinite(decimal) || decimal < 0 || decimal > UINT_MAX
			|| floor(decimal) != decimal) return false;
		result = (UInt32)decimal;
		return true;
	}

	std::string TrimConfigToken(const std::string& value)
	{
		size_t first = value.find_first_not_of(" \t\r\n");
		if (first == std::string::npos) return std::string();
		size_t last = value.find_last_not_of(" \t\r\n");
		return value.substr(first, last - first + 1);
	}

	bool ParseConfigFloat(const std::string& value, float& result)
	{
		std::string token = TrimConfigToken(value);
		if (token.empty()) return false;
		errno = 0;
		char* end = nullptr;
		double parsed = strtod(token.c_str(), &end);
		if (end == token.c_str() || *end != '\0' || errno == ERANGE
			|| !std::isfinite(parsed) || parsed < -FLT_MAX || parsed > FLT_MAX)
			return false;
		result = (float)parsed;
		return true;
	}

	bool ConfigValueValid(const std::string& key, const std::string& value)
	{
		if (key == "fEngineInertia") {
			float inertia;
			return ParseEngineInertia(value, inertia);
		}
		if (key == "bMonsterTruck" || key == "bNativeTyreCollision" || key == "bAllWheelDrive") {
			UInt32 enabled;
			return ParseConfigUInt(value, 0, enabled) && enabled <= 1;
		}
		if (key == "fHullHealth") {
			float health;
			return ParseConfigFloat(value, health) && health > 0;
		}
		if (key == "fHullBurnRate") {
			float rate;
			return ParseConfigFloat(value, rate) && rate > 0 && rate <= 1;
		}
		if (key == "fWalkerPushRate" || key == "fWalkerPushFullMass" || key == "fWalkerPushStopMass") {
			float amount;
			return ParseConfigFloat(value, amount) && amount >= 0;
		}
		if (key == "fTyreCollapse") {
			float share;
			return ParseConfigFloat(value, share) && share >= 0.2f && share <= 0.95f;
		}
		if (key == "fTyreSag" || key == "fTyreFlop") {
			float share;
			return ParseConfigFloat(value, share) && share >= 0 && share <= 0.5f;
		}
		if (key == "fTyreBulge" || key == "fTyrePinch") {
			float share;
			return ParseConfigFloat(value, share) && share >= 0 && share <= 1.0f;
		}
		if (key == "fFlatPullG") {
			float amount;
			return ParseConfigFloat(value, amount) && amount >= 0 && amount <= 1.0f;
		}
		if (key == "fFlatGrip") {
			float share;
			return ParseConfigFloat(value, share) && share > 0 && share <= 1.0f;
		}
		if (key == "fShiftClutchTorque") {
			float share;
			return ParseConfigFloat(value, share) && share > 0 && share <= 2.0f;
		}
		if (key == "fShiftClutchRelease") {
			float share;
			return ParseConfigFloat(value, share) && share > 0 && share <= 0.5f;
		}
		if (key == "fFlatClearanceShare") {
			float share;
			return ParseConfigFloat(value, share) && share >= 0 && share <= 1.0f;
		}
		if (key == "fFlatDrag") {
			float amount;
			return ParseConfigFloat(value, amount) && amount >= 0 && amount <= 20.0f;
		}
		if (key == "fFlatLoopDb") {
			float level;
			return ParseConfigFloat(value, level) && level >= -40.0f && level <= 0;
		}
		if (key == "fBlowoutChance") {
			float chance;
			return ParseConfigFloat(value, chance) && chance >= 0 && chance <= 1.0f;
		}
		if (key == "fTyreLeakDamage") {
			float damage;
			return ParseConfigFloat(value, damage) && damage >= 0 && damage <= 1000.0f;
		}
		if (key == "fClimbLift" || key == "fClimbEntrySpeed" || key == "fClimbForwardSpeed") {
			float climb;
			return ParseConfigFloat(value, climb) && climb > 0;
		}
		if (key == "fClimbPitch" || key == "fClimbRoll") {
			float angle;
			return ParseConfigFloat(value, angle) && angle > 0 && angle < 90;
		}
		if (key == "fClimbRate") {
			float rate;
			return ParseConfigFloat(value, rate) && rate > 0 && rate <= 360;
		}
		if (key == "fHandbrakeLock") {
			float share;
			return ParseConfigFloat(value, share) && share > 0 && share <= 3;
		}
		if (key == "fClimbGrip") {
			float grip;
			return ParseConfigFloat(value, grip) && grip > 0 && grip <= 10;
		}
		if (key == "iNumCompanions") {
			UInt32 count;
			return ParseConfigUInt(value, 0, count) && count <= kPassengerCapacity;
		}
		if (key.size() > 10 && !key.compare(1, 9, "Passenger")) {
			Config probe;
			return ApplyPassengerKey(probe, key, value);
		}
		if (key == "sFloatingPassengerSkeletons" || key == "fFloatingPassengerZOffset") {
			Config probe;
			return ApplyKey(probe, key, value, false, nullptr);
		}
		if (key == "sPrompt" || key == "sClass" || key == "sTagline" || key == "sAudioProfile" || key == "sMountNode" || key == "sSndDoorEnter"
			|| key == "sSndDoorExit" || key == "sSndDoorLayer" || key == "sSndIgnition"
			|| key == "sSndDisengage" || key == "sSndClutch" || key == "sSndHorn" || key == "sSndHornLoop" || key == "sSndSirenLoop" || key == "sSndRepulsor"
			|| key == "sSndTurretGun" || key == "sSndTurretReload" || key == "sSndTurretTraverse"
			|| key == "sSndLightsOn" || key == "sSndLightsOff" || key == "sSndSuspensionFolder"
			|| key == "sSndBump" || key == "sSndHardBump" || key == "sSndRailTick" || key == "sSndTyrePop" || key == "sSndFlatLoop"
			|| key == "sSndGlass" || key == "sSndHeadlamp" || key == "sSndBodyKnockFolder" || key == "sSndChassisCrashFolder"
			|| key == "sSndHoodTear" || key == "sSndDoorTear"
			|| key == "sAiTestRoute"
			|| key == "sAiDriverRef" || key == "sChaseDriverRef"
			|| key == "sSndLanding" || key == "sSndJump"
			|| key == "sSndCrash" || key == "sSndRollHard" || key == "sSndRollSoft"
			|| key == "sSndSkidHard" || key == "sSndSkidSoft" || key == "sSndPedal"
			|| key == "sSndFreewheel" || key == "sSndBrake" || key == "sSndGrind" || key == "sSndGrindLand" || key == "sSndGrindExit" || key == "sSndHoverStrain"
			|| key == "sMountVoice" || key == "sMountNoun" || key == "sMountHornClip" || key == "sMountHornRunClip" || key == "sMountHornLabel" || key == "sSndGearTravel" || key == "sSndGearLock" || key == "sSndGunLoop" || key == "sSndGunShot"
			|| key == "sSndTractorBeam" || key == "sSndAbduct" || key == "sSndBoostStart" || key == "sSndBoostEnd"
			|| key == "sSndBoostLoop" || key == "sSndBoostSpent" || key == "sSndBoostReady")
			return !value.empty();
		if (key == "sHudStyle")
			return ClusterStyleKnown(value.c_str());
		if (key == "sTrafficGroup") {
			static_assert(sizeof(Config::trafficGroup) == RideShares::kGroupNameCapacity, "one group name capacity");
			return RideShares::GroupNameValid(value);
		}
		if (key == "sRouteClass") return RouteAccess::ClassOf(value) != 0;
		if (key == "sSteadyRiderRides" || key == "sSteadyCameraRides") {
			UInt32 rides = 0;
			return SteadyRides::Parse(value, rides);
		}
		UInt32 parsedUInt = 0;
		if (key == "sLiveryIDs") {
			size_t count = 0;
			for (size_t at = 0; at < value.size(); count++) {
				size_t end = value.find(',', at);
				if (end == std::string::npos) end = value.size();
				if (!ParseConfigUInt(value.substr(at, end - at), 16, parsedUInt) || !parsedUInt) return false;
				at = end + 1;
			}
			return count > 0 && count <= 4;
		}
		if (key == "sRiderIdleID" || key == "sBodyIdleID" || key == "sDriverIdleID"
			|| key == "sBodyIdleLeftID" || key == "sBodyIdleRightID" || key == "sDriverIdleLeftID" || key == "sDriverIdleRightID"
			|| key == "sPassengerIdleID"
			|| key == "sHulkID" || key == "sDoorLeftID" || key == "sDoorRightID"
			|| key == "sWeaponID" || key == "sMissileID" || key == "sFlamerID" || key == "sKeyID" || key == "sProxyID"
			|| key == "sParkedProxyID" || key == "sGearCollisionID")
			return ParseConfigUInt(value, 16, parsedUInt);
		if (!key.empty() && (key[0] == 'i' || key[0] == 'b'))
			return ParseConfigUInt(value, 0, parsedUInt);
		errno = 0;
		char* end = nullptr;
		double parsed = strtod(value.c_str(), &end);
		return end != value.c_str() && *end == '\0' && errno != ERANGE
			&& std::isfinite(parsed) && parsed >= -FLT_MAX && parsed <= FLT_MAX;
	}

	bool ApplyLoadedKey(Config& config, const RawConfigKey& raw, bool vehicleSection,
		UInt32& unknown, UInt32& invalid)
	{
		//these modules read their own options directly from the advanced section
		bool moduleKey = !vehicleSection && raw.section == "Advanced"
			&& (raw.key == "bHeapWatch" || raw.key == "iHeapWatchBlocks"
				|| raw.key == "bViewAudit" || raw.key == "bViewAuditQuit" || raw.key == "sViewAuditOnly"
				|| raw.key == "bRefQuarantine" || raw.key == "bPackageLoadWatch" || raw.key == "bSupportDiagnostics"
				|| raw.key == "bFixSavedSearchPackages"
				|| raw.key == "sRoadLandTextures" || raw.key == "sRoadMeshes");
		Config probe;
		bool recognized = moduleKey;
		if (!moduleKey) ApplyKey(probe, raw.key, raw.value, vehicleSection, &recognized);
		if (!recognized) {
			Log("config: [%s] unknown key %s", raw.section.c_str(), raw.key.c_str());
			unknown++;
			return false;
		}
		if ((!(moduleKey && raw.key[0] == 's') && !ConfigValueValid(raw.key, raw.value))
			|| (!moduleKey && !ApplyKey(config, raw.key, raw.value, vehicleSection))) {
			Log("config: [%s] invalid %s=%s; inherited/default value retained",
				raw.section.c_str(), raw.key.c_str(), raw.value.c_str());
			invalid++;
			return false;
		}
		if (vehicleSection && (raw.key == "bSndRoll" || raw.key == "bSndPitch"
			|| raw.key == "bSndIdle"))
			Log("config: [%s] legacy %s interpreted as vehicle capability",
				raw.section.c_str(), raw.key.c_str());
		return true;
	}

	void ApplyLivePresentationConfig(Config& active, const Config& loaded)
	{
		active.speedUnits = loaded.speedUnits;
		active.roadDashboardMode = loaded.roadDashboardMode;
		active.cameraMotion = loaded.cameraMotion;
		active.rememberVehiclePOV = loaded.rememberVehiclePOV;
		active.cameraDirectorEnabled = loaded.cameraDirectorEnabled;
		active.cameraRoadShakeEnabled = loaded.cameraRoadShakeEnabled;
		active.cameraImpactEffectsEnabled = loaded.cameraImpactEffectsEnabled;
		active.cameraDynamicFovEnabled = loaded.cameraDynamicFovEnabled;
		active.cameraRollEnabled = loaded.cameraRollEnabled;
		active.cameraJumpSlowmoEnabled = loaded.cameraJumpSlowmoEnabled;
		active.stingers = loaded.stingers;
		active.ridePopups = loaded.ridePopups;
		active.stuntXP = loaded.stuntXP;
		active.deckTrickBanners = loaded.deckTrickBanners;
		active.vehicleDust = loaded.vehicleDust;
		active.glassRain = loaded.glassRain;
		active.drivingHeadingStrip = loaded.drivingHeadingStrip;
		active.drivingNativeCompass = loaded.drivingNativeCompass;
		active.fitShortDriver = loaded.fitShortDriver;
		active.stingerVolume = loaded.stingerVolume;
		active.raceFlyby = loaded.raceFlyby;
		active.speedFov = loaded.speedFov;
		active.camPullback = loaded.camPullback;
		active.camAccelStretch = loaded.camAccelStretch;
		active.camBrakeDive = loaded.camBrakeDive;
		active.camSpeedShake = loaded.camSpeedShake;
		active.camRoadShake = loaded.camRoadShake;
		active.steadyRider = loaded.steadyRider;
		active.steadyCamera = loaded.steadyCamera;
		active.steadyRiderRides = loaded.steadyRiderRides;
		active.steadyCameraRides = loaded.steadyCameraRides;
		active.camMountBehind = loaded.camMountBehind;
		active.camExitKeepsLook = loaded.camExitKeepsLook;
		active.camSurgeFov = loaded.camSurgeFov;
		active.camSwingSpeed = loaded.camSwingSpeed;
		active.camLookCorner = loaded.camLookCorner;
		active.padLookDeadzone = loaded.padLookDeadzone;
		active.padLookRelease = loaded.padLookRelease;
		active.camRollSteer = loaded.camRollSteer;
		active.camRollBank = loaded.camRollBank;
		active.camRollMax = loaded.camRollMax;
		active.camDirector = loaded.camDirector;
		active.camDirectorMaxDist = loaded.camDirectorMaxDist;
		active.camDirectorOrbit = loaded.camDirectorOrbit;
		active.slowmoJump = loaded.slowmoJump;
		active.slowmoMinAir = loaded.slowmoMinAir;
		active.slowmoMaxTime = loaded.slowmoMaxTime;
		active.slowmoMinVz = loaded.slowmoMinVz;
		active.slowmoTiming = loaded.slowmoTiming;
		active.impactBlur = loaded.impactBlur;
		active.takeControlMassMax = loaded.takeControlMassMax;
		active.takeControlSpeedMax = loaded.takeControlSpeedMax;
		active.mountViewSteer = loaded.mountViewSteer;
	}

	void ApplyDeformationGate(Config& config)
	{
		if (config.vehicleDeformation) return;
		config.tyrePop = false;
		config.glassShatter = false;
		config.hoodDamage = false;
		config.doorDamage = false;
		config.bumperDamage = false;
	}

	void ApplyLiveDamageConfig(Config& active, const Config& profile)
	{
		active.vehicleDeformation = profile.vehicleDeformation;
		active.tyrePop = profile.tyrePop;
		active.glassShatter = profile.glassShatter;
		active.hoodDamage = profile.hoodDamage;
		active.doorDamage = profile.doorDamage;
		active.bumperDamage = profile.bumperDamage;
	}

	bool RawHasKey(const std::vector<RawConfigKey>& keys, const char* key)
	{
		for (auto& raw : keys)
			if (raw.key == key) return true;
		return false;
	}

	void ValidateLoadedProfile(const char* name, const Config& config)
	{
		if (!std::isfinite(config.hullHealth) || config.hullHealth <= 0)
			Log("config: [%s] hull health must be positive", name);
		if (config.horseAppearance && !config.livingMount)
			Log("config: [%s] horse appearance requires a living mount", name);
		if (config.horseTacklessDefault && !config.horseAppearance)
			Log("config: [%s] tackless default requires horse appearance", name);
		if (config.livingMount) {
			if (config.livingMount > 1 || config.horseAppearance > 1
				|| config.horseTacklessDefault > 1 || config.mountRiderAnim > 1)
				Log("config: [%s] living mount flags must be 0 or 1", name);
			if (config.havokDrive || config.oneBody || config.bicycle
				|| config.motorcycle || config.rigidDeck)
				Log("config: [%s] living mounts cannot use vehicle body or single-track modes", name);
			if (config.mountAccel <= 0 || config.mountTurnRate <= 0 || !config.mountNode[0])
				Log("config: [%s] living mount motion or socket is invalid", name);
			if (config.topSpeed <= 0 || config.reverseMax < 0
				|| config.animSpeedBase <= 0)
				Log("config: [%s] living mount speed values are invalid", name);
			if ((config.mountRunAnimSpeed > 0 || config.mountRunThreshold > 0)
				&& (config.mountRunAnimSpeed <= 0 || config.mountRunThreshold <= 0
					|| config.mountRunThreshold >= config.topSpeed))
				Log("config: [%s] living mount run gait is invalid", name);
			if ((config.mountSprintAnimSpeed > 0 || config.mountSprintThreshold > 0)
				&& (config.mountSprintAnimSpeed <= 0 || config.mountSprintThreshold <= 0
					|| config.mountSprintThreshold <= config.mountRunThreshold
					|| config.mountSprintThreshold >= config.topSpeed))
				Log("config: [%s] living mount sprint gait is invalid", name);
			if (config.mountRamMass < 0 || (config.mountRamMass > 0 && config.mountSprintThreshold <= 0))
				Log("config: [%s] a ramming mount needs a sprint gait", name);
			if ((config.mountCanterAnimSpeed > 0 || config.mountCanterThreshold > 0)
				&& (config.mountCanterAnimSpeed <= 0 || config.mountCanterThreshold <= 0
					|| config.mountCanterThreshold <= config.mountRunThreshold
					|| (config.mountSprintThreshold > 0
						&& config.mountCanterThreshold >= config.mountSprintThreshold)
					|| config.mountCanterThreshold >= config.topSpeed))
				Log("config: [%s] living mount canter gait is invalid", name);
			if (config.mountPivotRate < 0 || config.mountPivotRate > 360)
				Log("config: [%s] living mount pivot rate is invalid", name);
			if (config.mountStamina > 1)
				Log("config: [%s] living mount stamina flag must be 0 or 1", name);
			if (config.mountStaminaDrainLow < 0 || config.mountStaminaDrainLow > 1
				|| config.mountStaminaDrainHigh < config.mountStaminaDrainLow
				|| config.mountStaminaDrainHigh > 1)
				Log("config: [%s] living mount stamina drain rates are invalid", name);
			if (config.mountStaminaRegenIdle < 0 || config.mountStaminaRegenIdle > 1
				|| config.mountStaminaRegenMoving < 0 || config.mountStaminaRegenMoving > 1
				|| config.mountStaminaRegenDelay < 0 || config.mountStaminaRegenDelay > 60
				|| config.mountStaminaResume < 0 || config.mountStaminaResume > 1)
				Log("config: [%s] living mount stamina recovery values are invalid", name);
			if (config.mountMeleeReachMult <= 0 || config.mountMeleeReachMult > 4
				|| config.mountMeleeCone <= 0 || config.mountMeleeCone > 180)
				Log("config: [%s] living mount melee tuning is invalid", name);
			return;
		}
		if (config.mass <= 0) Log("config: [%s] mass must be positive", name);
		if (config.dynamicsFrontDistance <= 0 || config.dynamicsRearDistance <= 0)
			Log("config: [%s] axle distances must be positive", name);
		if (config.dynamicsHalfTrack < 0) Log("config: [%s] half-track cannot be negative", name);
		bool anySuspensionTrack = config.suspensionHalfTrackF >= 0
			|| config.suspensionHalfTrackR >= 0;
		if (anySuspensionTrack && (config.suspensionHalfTrackF <= 0
			|| config.suspensionHalfTrackR <= 0))
			Log("config: [%s] suspension half-tracks must be paired and positive", name);
		if (config.dynamicsCGHeight <= 0) Log("config: [%s] CG height must be positive", name);
		if (config.gears < 1 || config.gears > DrivingDynamics::kMaxGears)
			Log("config: [%s] gear count %u is outside the solver contract", name, config.gears);
		if (config.directDrive > 1)
			Log("config: [%s] direct-drive flag must be 0 or 1", name);
		if (config.directDrive && config.gears != 1)
			Log("config: [%s] direct drive must author exactly one ratio", name);
		if (config.finalDrive <= 0 || config.reverseRatio <= 0)
			Log("config: [%s] final drive and reverse ratio must be positive", name);
		UInt32 gearCount = config.directDrive ? 1 : config.gears;
		for (UInt32 gear = 0; gear < gearCount; gear++) {
			if (config.gearRatio[gear] <= 0)
				Log("config: [%s] gear %u ratio must be positive", name, gear + 1);
			if (gear > 0 && config.gearRatio[gear] >= config.gearRatio[gear - 1])
				Log("config: [%s] gear ratios must decrease as road speed increases", name);
		}
		if (config.engineIdleRPM < 0 || config.engineRedlineRPM <= config.engineIdleRPM)
			Log("config: [%s] engine RPM range is invalid", name);
		if (!config.directDrive && (config.shiftDownRPM <= config.engineIdleRPM
			|| config.shiftUpLightRPM <= config.shiftDownRPM
			|| config.shiftUpFullRPM < config.shiftUpLightRPM
			|| config.shiftUpFullRPM >= config.engineRedlineRPM))
			Log("config: [%s] shift RPM ordering is invalid", name);
		if (config.shiftUpTime < 0.02f || config.shiftDownTime < 0.02f
			|| config.shiftCooldown < 0 || config.limiterShiftDwell < 0)
			Log("config: [%s] shift timing is invalid", name);
		if (config.recoveryCooldown < 0)
			Log("config: [%s] recovery cooldown cannot be negative", name);
		if (config.hornNpcReactionRadius < 0 || config.hornNpcReactionRadius > 10000)
			Log("config: [%s] horn npc reaction radius must be between 0 and 10000", name);
		if (config.repulsorRadius < 0 || config.repulsorRadius > 3000)
			Log("config: [%s] repulsor radius must be between 0 and 3000", name);
		if (config.repulsorForce < 0 || config.repulsorForce > 100)
			Log("config: [%s] repulsor force must be between 0 and 100", name);
		if (config.repulsorCooldown < 0 || config.repulsorCooldown > 60)
			Log("config: [%s] repulsor cooldown must be between 0 and 60", name);
		if (config.hornNpcReactionCooldown < 0 || config.hornNpcReactionCooldown > 120)
			Log("config: [%s] horn npc reaction cooldown must be between 0 and 120", name);
		if (config.sndDoorEnterGain < 0 || config.sndDoorEnterGain > 1)
			Log("config: [%s] door entry gain must be between 0 and 1", name);
		if (config.ignitionOverridesProfile > 1)
			Log("config: [%s] ignition override flag must be 0 or 1", name);
		if (config.numCompanions > kPassengerCapacity)
			Log("config: [%s] companion count exceeds %u", name, kPassengerCapacity);
		for (UInt32 i = 0; i < config.numCompanions && i < kPassengerCapacity; i++) {
			const PassengerSeatConfig& seat = config.passengerSeats[i];
			if (i && !seat.positionSet)
				Log("config: [%s] passenger %u has no authored position", name, i + 1);
			if (seat.skeleton[0] && !seat.idleLow)
				Log("config: [%s] creature passenger %u needs its own idle", name, i + 1);
			const PassengerSeatConfig& creature = config.passengerCreatureSeats[i];
			if ((creature.skeleton[0] || creature.idleLow || creature.positionSet)
				&& (!creature.skeleton[0] || !creature.idleLow || !creature.positionSet))
				Log("config: [%s] passenger %u creature alternative needs skeleton, idle and position", name, i + 1);
		}
		if ((config.doorLeftLow || config.doorRightLow) && !config.animatedDoors)
			Log("config: [%s] detachable doors require authored door nodes", name);
		if ((config.doorLeftLow || config.doorRightLow) && config.doorHealth <= 0)
			Log("config: [%s] door health must be positive", name);
		if (config.reverseGovernorGain <= 0)
			Log("config: [%s] reverse governor gain must be positive", name);
		if (config.topSpeed <= config.reverseMax)
			Log("config: [%s] top speed must exceed reverse speed", name);
		if (IsMotorized(config) && config.wheelRadR > 0
			&& config.topSpeed > 0 && config.engineRedlineRPM > 0) {
			float targetSpeed = config.topSpeed / 70.0f;
			float targetRatio = config.gearRatio[gearCount - 1] * config.finalDrive;
			float targetRPM = DrivingDynamics::RoadCoupledRPM(
				targetSpeed, config.wheelRadR / 70.0f, targetRatio);
			if (targetRPM >= config.engineRedlineRPM * 0.90f)
				Log("config: [%s] target-speed RPM %.0f leaves insufficient redline headroom", name, targetRPM);
			float reverseRPM = DrivingDynamics::RoadCoupledRPM(config.reverseMax / 70.0f,
				config.wheelRadR / 70.0f, config.reverseRatio * config.finalDrive);
			if (reverseRPM >= config.engineRedlineRPM)
				Log("config: [%s] reverse target RPM %.0f exceeds redline", name, reverseRPM);
		}
		if (config.engineTorque < 1 || config.engineTorque > GetVehicleTorqueLimits(config).maximum)
			Log("config: [%s] engine torque %.1f is outside the authoring range", name, config.engineTorque);
		if (config.coastBrakeSpeed < 0 || config.coastBrakeGain < 0)
			Log("config: [%s] coast brake values cannot be negative", name);
		if (config.steerBlendEnd <= config.steerBlendStart)
			Log("config: [%s] steering blend range is inverted", name);
		if (config.steerMin > config.steerMax)
			Log("config: [%s] steering limits are inverted", name);
		if (config.riderBalanceLimitG < 0 || config.riderBalanceLimitG > 2.0f
			|| config.riderBalanceHoldTime < 0.05f || config.riderBalanceHoldTime > 2.0f
			|| config.riderBalanceMinSpeed < 0 || config.riderBalanceMinSpeed > 20.0f)
			Log("config: [%s] rider balance values are outside the authoring range", name);
		if (config.riderBalanceLimitG > 0 && !HasExposedRider(config))
			Log("config: [%s] rider balance requires an exposed rider", name);
		if (config.differentialSteering > 1)
			Log("config: [%s] differential steering must be 0 or 1", name);
		if (config.mountRiderAnim > 1)
			Log("config: [%s] mount rider animation flag must be 0 or 1", name);
		if (config.mountSlopeAlignment > 1)
			Log("config: [%s] mount slope alignment flag must be 0 or 1", name);
		if (config.hopper > 1)
			Log("config: [%s] hopper flag must be 0 or 1", name);
		if (config.hopper && (!config.humanPowered || !config.rigidDeck
			|| config.bicycle || config.motorcycle
			|| (config.havokDrive && !config.oneBody)))
			Log("config: [%s] hopper carrier contract is invalid", name);
		if (config.hopper && (config.hopVelocity < 2.0f || config.hopVelocity > 8.0f
			|| config.hopCooldown < 0 || config.hopCooldown > 2.0f))
			Log("config: [%s] hopper bounce values are outside the authoring range", name);
		if (config.hopper && (config.hopYawRate < 0.3f || config.hopYawRate > 4.0f || config.hopYawAccel < 1.0f || config.hopYawAccel > 20.0f))
			Log("config: [%s] hopper yaw values are outside the authoring range", name);
		if (config.hopper && (config.hopGravityScale < 0.25f || config.hopGravityScale > 1.0f))
			Log("config: [%s] hopper gravity scale is outside 0.25..1", name);
		if (!(config.airGravity >= 0.25f && config.airGravity <= 4.0f))
			Log("config: [%s] air gravity is outside 0.25..4", name);
		if (config.hoverBike > 1)
			Log("config: [%s] hoverbike flag must be 0 or 1", name);
		if (config.rotorcraftPresentation > 1)
			Log("config: [%s] rotorcraft presentation flag must be 0 or 1", name);
		if (config.rotorcraftPresentation && (!config.hoverBike || !config.hoverRigidFlight))
			Log("config: [%s] rotorcraft presentation requires rigid hover flight", name);
		if (config.vtol > 1)
			Log("config: [%s] vtol flag must be 0 or 1", name);
		if (config.hoverBankScale < 0.2f || config.hoverBankScale > 3.0f || config.hoverBankCap < 5.0f
			|| config.hoverBankCap > 80.0f || config.hoverPitchScale < 0.2f || config.hoverPitchScale > 3.0f
			|| config.hoverWobble < 0 || config.hoverWobble > 0.15f)
			Log("config: [%s] hover lean values are outside the authoring range", name);
		if (config.vtol && (!config.hoverBike || !config.hoverRigidFlight))
			Log("config: [%s] a vtol aircraft requires rigid hover flight", name);
		if (config.balloon > 1 || (config.balloon && (!IsVtolAircraft(config) || !BalloonDynamics::Valid(config.balloonParams))))
			Log("config: [%s] a balloon needs the vtol class and balloon values inside the authoring range", name);
		if (config.hangGlider > 1 || (config.hangGlider && (!IsVtolAircraft(config) || !GliderDynamics::Valid(config.gliderParams))))
			Log("config: [%s] a hang glider needs the vtol class and glider values inside the authoring range", name);
		if (config.weaponLow && (config.gunInterval < (config.fixedWing ? 0.02f : 0.05f) || config.gunInterval > 5.0f))
			Log("config: [%s] mounted gun interval is outside the authoring range", name);
		if (config.tractorBeam && (!config.vtol || config.tractorBeamRadius < 50.0f || config.tractorBeamRadius > 1000.0f
			|| config.tractorBeamReach < 200.0f || config.tractorBeamReach > 4000.0f
			|| config.tractorBeamHang < 0.5f || config.tractorBeamHang > 30.0f
			|| config.tractorBeamMaxSpeed < 1.0f || config.tractorBeamMaxSpeed > 30.0f
			|| config.tractorBeamHoldAuthority < 0 || config.tractorBeamHoldAuthority > 1.0f
			|| config.tractorBeamViewBack < 100.0f || config.tractorBeamViewBack > 1500.0f
			|| config.tractorBeamViewHeight < 100.0f || config.tractorBeamViewHeight > 1500.0f
			|| config.tractorBeamViewDrop < 0 || config.tractorBeamViewDrop > 800.0f
			|| config.tractorBeamViewPitchGain < 0 || config.tractorBeamViewPitchGain > 1.0f))
			Log("config: [%s] tractor beam needs a vtol hull and values inside the authoring range", name);
		if (config.hoverBike && (config.humanPowered || !config.rigidDeck
			|| config.hopper || (config.havokDrive && !config.oneBody)
			|| config.bicycle || !config.motorcycle))
			Log("config: [%s] hoverbike requires a motorized rigid deck with motorcycle steering", name);
		if (config.hoverBike && (config.hoverHeight < 8.0f
			|| (!IsVtolAircraft(config) && config.hoverHeight > 80.0f)
			|| config.hoverSpring < 5.0f || config.hoverSpring > 120.0f
			|| config.hoverDamping < 2.0f || config.hoverDamping > 30.0f
			|| config.hoverBobAmplitude < 0 || config.hoverBobAmplitude > 8.0f
			|| config.hoverBobFrequency < 0 || config.hoverBobFrequency > 4.0f
			|| config.hoverLateralDamping < 0.1f || config.hoverLateralDamping > 8.0f
			|| config.hoverYawRateHigh < 5.0f
			|| config.hoverYawRateLow < config.hoverYawRateHigh
			|| config.hoverYawRateLow > 120.0f
			|| config.hoverYawFadeSpeed < 1.0f || config.hoverYawFadeSpeed > 50.0f
			|| config.hoverYawResponse < 0.5f || config.hoverYawResponse > 15.0f))
			Log("config: [%s] hoverbike dynamics are outside the authoring range", name);
		if (config.balanceSteering > 1)
			Log("config: [%s] balance steering must be 0 or 1", name);
		if (config.balanceSteering && !config.bicycle)
			Log("config: [%s] balance steering requires a single-track profile", name);
		if (config.tractionControl && config.motorcycle)
			Log("config: [%s] bTractionControl is ignored on motorcycles, the preset rider assist governs", name);
		if (config.differentialSteering && (config.bicycle || config.motorcycle))
			Log("config: [%s] differential steering cannot use a single-track profile", name);
		if ((config.tireLongitudinalStiffness != 0 && config.tireLongitudinalStiffness < 1000.0f)
			|| (config.tireLowSpeedStiffness != 0 && config.tireLowSpeedStiffness < 100.0f))
			Log("config: [%s] tyre longitudinal stiffness values are below the authoring range", name);
		if (config.differentialRearCasterSpeed < 0 || config.differentialRearCasterSpeed > 10.0f)
			Log("config: [%s] differential rear caster speed is outside 0..10 m/s", name);
		if (config.tracked && !config.differentialSteering)
			Log("config: [%s] a tracked profile steers by differential yaw", name);
		if (config.turret && (config.turretYawRate < 1.0f || config.turretYawRate > 180.0f
			|| !std::isfinite(config.turretYawMax) || config.turretYawMax < 0 || config.turretYawMax > 180.0f
			|| config.gunPitchRate < 1.0f || config.gunPitchRate > 90.0f
			|| config.gunElevationMax < 0 || config.gunElevationMax > 60.0f
			|| config.gunDepressionMax < 0 || config.gunDepressionMax > 30.0f
			|| config.turretReloadTime < 0.2f || config.turretReloadTime > 30.0f))
			Log("config: [%s] turret values are outside the authoring range", name);
		if (config.differentialSteering && (config.differentialYawRateLow <= 0
			|| config.differentialYawRateHigh <= 0 || config.differentialYawFadeSpeed <= 0
			|| config.differentialYawResponse <= 0 || config.differentialYawAcceleration <= 0))
			Log("config: [%s] differential steering values must be positive", name);
		if (config.differentialSteering && (config.differentialYawRateHigh > config.differentialYawRateLow
			|| config.differentialYawRateLow > 90.0f || config.differentialYawRateHigh < 5.0f
			|| config.differentialYawFadeSpeed < 0.5f || config.differentialYawFadeSpeed > 20.0f
			|| config.differentialYawResponse < 0.5f || config.differentialYawResponse > 12.0f
			|| config.differentialYawAcceleration < 5.0f
			|| config.differentialYawAcceleration > 180.0f))
			Log("config: [%s] differential steering values are outside the authoring range", name);
		if (config.camYawFollowRate < 1.0f || config.camYawFollowRate > 20.0f)
			Log("config: [%s] camera yaw follow rate is outside 1..20", name);
		if (!(config.camRecentreDelay >= 0) || !(config.camRecentreRate > 0) || !(config.camRecentreMaxRate > 0)
			|| !(config.camRecentreSpeedMin >= 0) || !(config.camRecentreSpeedFull >= config.camRecentreSpeedMin))
			Log("config: [%s] camera recentre values are out of range, defaults apply", name);
		if (!(config.padLookDeadzone >= 0 && config.padLookDeadzone < 1.0f)
			|| !(config.padLookRelease >= 0 && config.padLookRelease <= config.padLookDeadzone))
			Log("config: [%s] pad look release must sit between 0 and the dead zone below 1", name);
		const float grip[4] = { config.gripSoft, config.gripHard, config.gripMetal, config.gripWood };
		for (int i = 0; i < 4; i++)
			if (grip[i] < 0.2f || grip[i] > 2.0f) {
				Log("config: [%s] surface grip %d is outside 0.2..2.0", name, i);
				break;
			}
		if (config.wheelRadF <= 0 || config.wheelRadR <= 0
			|| config.restLenF <= 0 || config.restLenR <= 0)
			Log("config: [%s] wheel radius and spring rest lengths must be positive", name);
		if (config.wheelHalfWidthF < 0 || config.wheelHalfWidthR < 0
			|| config.wheelHalfWidthF > config.wheelRadF
			|| config.wheelHalfWidthR > config.wheelRadR)
			Log("config: [%s] wheel half widths must be between zero and their radius", name);
		if ((config.wheelHalfWidthF > 0 || config.wheelHalfWidthR > 0)
			&& !UsesWheelWidthGuard(config))
			Log("config: [%s] wheel half widths require paired measured car tyre geometry", name);
		if (config.wheelPresentationCap < 0 || config.wheelPresentationCap > 45.0f)
			Log("config: [%s] wheel presentation cap must be between zero and 45", name);
		if (config.nativeTyreCollision && (!config.oneBody || !config.havokDrive
			|| !config.nodeWheels || config.supportRide || config.suspensionContactAuthority
			|| config.wheelTravelUpF != 0 || config.wheelTravelUpR != 0
			|| config.wheelTravelDownF != 0 || config.wheelTravelDownR != 0
			|| config.wheelPresentationCap != 0 || config.hkHeaveGain > 1))
			Log("config: [%s] native tyre collision requires a onebody road rig with fixed wheel presentation and no ray suspension", name);
		if (config.suspensionRenderShadow > 1)
			Log("config: [%s] suspension render shadow must be 0 or 1", name);
		if (config.suspensionContactAuthority > 1)
			Log("config: [%s] suspension contact authority must be 0 or 1", name);
		if (config.conservePartialTireLoad > 1)
			Log("config: [%s] partial tyre load conservation must be 0 or 1", name);
		if (config.partialSupportRecovery > 1)
			Log("config: [%s] partial support recovery must be 0 or 1", name);
		if (config.suspensionBumpStop > 1)
			Log("config: [%s] suspension bump stop must be 0 or 1", name);
		if (config.suspensionCoupledBody > 1)
			Log("config: [%s] coupled suspension body must be 0 or 1", name);
		if (config.suspensionWrenchLimit > 1)
			Log("config: [%s] suspension wrench limit must be 0 or 1", name);
		if (config.suspensionContactAuthority
			&& (!config.suspensionRenderShadow || !config.havokDrive || !config.oneBody
				|| !config.nodeWheels || !UsesWheelWidthGuard(config)
				|| !config.suspensionWrenchLimit || config.hkSuspAngularAccel <= 0
				|| config.hkSuspAngularSpeed <= 0))
			Log("config: [%s] suspension contact authority requires shadowed one-body Havok wheel geometry", name);
		if (config.suspensionContactAuthority
			&& (config.springCompressionF < 0 || config.springCompressionR < 0
				|| config.springDroopF < 0 || config.springDroopR < 0
				|| config.wheelTravelDownF < 0 || config.wheelTravelDownR < 0))
			Log("config: [%s] suspension contact authority requires explicit physical and visual travel", name);
		if (config.conservePartialTireLoad && !UsesPartialTireLoadConservation(config))
			Log("config: [%s] partial tyre load conservation requires suspension contact authority", name);
		if (config.partialSupportRecovery && !UsesPartialSupportRecovery(config))
			Log("config: [%s] partial support recovery requires coupled partial tyre load", name);
		if (config.suspensionBumpStop && !UsesSuspensionBumpStop(config))
			Log("config: [%s] suspension bump stop requires a soft start inside hard render and physical travel", name);
		if (config.suspensionCoupledBody && !UsesSuspensionCoupledBody(config))
			Log("config: [%s] coupled suspension body requires the bounded bump-stop authority", name);
		bool anyBumpStart = config.wheelBumpStartF >= 0 || config.wheelBumpStartR >= 0;
		if (anyBumpStart && (config.wheelBumpStartF < 0 || config.wheelBumpStartR < 0
			|| config.wheelBumpStartF > 45.0f || config.wheelBumpStartR > 45.0f))
			Log("config: [%s] wheel bump starts must be paired and between zero and 45", name);
		if (config.suspensionWrenchLimit && (config.hkSuspAngularAccel < 10.0f
			|| config.hkSuspAngularAccel > 720.0f || config.hkSuspAngularSpeed < 10.0f
			|| config.hkSuspAngularSpeed > 360.0f))
			Log("config: [%s] suspension angular limits are outside the authoring range", name);
		bool anyVisualDroop = config.wheelTravelDownF >= 0 || config.wheelTravelDownR >= 0;
		if (anyVisualDroop && (config.wheelTravelDownF < 0 || config.wheelTravelDownR < 0
			|| config.wheelTravelDownF > 45.0f || config.wheelTravelDownR > 45.0f))
			Log("config: [%s] visual wheel droop must be paired and between zero and 45", name);
		if (config.stiffF <= 0 || config.stiffR <= 0 || config.dampF <= 0 || config.dampR <= 0)
			Log("config: [%s] spring and damper rates must be positive", name);
		if (config.tireCornerStiffnessF <= 0 || config.tireCornerStiffnessR <= 0)
			Log("config: [%s] tyre stiffness must be positive", name);
		if (config.rackInputRate <= 0 || config.rackCenterRate <= 0)
			Log("config: [%s] rack rates must be positive degrees per second", name);
		if ((config.fuelOn && config.fuelCap <= 0) || config.fuelBase < 0 || config.fuelCells > 1
			|| config.reactorCoolant > 1 || (config.reactorCoolant && (!config.fuelOn || config.fuelCells))
			|| config.flamerFuel > 1 || (config.flamerFuel && (!config.fuelOn || config.fuelCells || config.reactorCoolant)))
			Log("config: [%s] fuel capacity/consumption is invalid", name);
		if (config.boostOn > 1)
			Log("config: [%s] boost capability must be 0 or 1", name);
		if (config.boostRatioCap < 1.0f || config.boostRatioCap > 3.0f || config.boostDrain <= 0
			|| config.boostRecharge <= 0 || config.boostResume < 0 || config.boostResume > 100.0f
			|| config.boostFov < 0 || config.boostFov > 30.0f || config.boostShake < 0 || config.boostShake > 2.0f
			|| config.boostBlur < 0 || config.boostBlur > 1.0f)
			Log("config: [%s] boost values are outside the authoring range", name);
		if (config.flightHud > 1)
			Log("config: [%s] flight hud flag must be 0 or 1", name);
		if (config.sndRollCap > 1 || config.sndPitchCap > 1 || config.sndIdleCap > 1)
			Log("config: [%s] audio capabilities must be 0 or 1", name);
		if (config.hkGroundKickMaxDelta < 0 || config.hkGroundKickMaxUpSpeed < 0)
			Log("config: [%s] ground-kick limits cannot be negative", name);
		if (!config.promptText[0]) Log("config: [%s] prompt is empty", name);
	}
}
